/* plat-jos.c : the JOS port of jsh */

/*
 * Build (in the JOS tree, which has the headers this needs):
 *   cc -DPORT_INHERIT_FDS -DPORT_NEED_JSHMAIN -DPORT_LIBC_FREESTANDING \
 *      jsh.c plat-jos.c
 *
 * JOS is a small kernel with no POSIX layer and no fork. A command runs by
 * spawning a fresh program image (the kernel resolves a bare name against /bin,
 * else the built-in registry) and the shell waits with await. A spawned child
 * inherits the shell's descriptors 0-2, and the shell has dup/dup2, so this is
 * the spawn model with PORT_INHERIT_FDS: port_spawn rebinds the shell's own
 * fds to the requested ones, spawns, and restores. The kernel console is
 * cooked, so there is no raw tty; the cooked reader in jsh.c is used.
 *
 * This file began as a translation of the JOS paths that lived in jsh.c before
 * the seam existed. It is built only in the JOS tree, which has the u.h/clib.h
 * it needs. Three places where the blind translation assumed a POSIX libc have
 * been matched to the real JOS API: there is no dup2 (emulated below with the
 * close-then-dup trick), and there is no process environment (getenv, setenv
 * and environ are stubs; the shell keeps variables in its own frames).
 */

#include "port.h"

/* The JOS kernel/user API that the calls below rest on (u.h/clib.h):
 *   spawn(path, argv)   start a program image, return a pid (<0 on failure)
 *   await(buf, n)       reap any child; the exit string is empty on success
 *   reap()              reap a finished child without blocking, return its pid
 *   create/open/close/read/write/dup/seek/remove/pipe/chdir/getpid
 * OWRITE, OREAD and the SEEK_END whence (2) come from u.h as well.
 * JOS has dup but not dup2, and no getenv/setenv/environ.
 */

/*************************************************************************
 * Console (cooked: every terminal call is a no-op)
 *************************************************************************/

void port_init(void)         { }
int  port_isatty(void)       { return 1; } /* cooked console, but interactive */
void port_term_raw(void)     { }
void port_term_restore(void) { }

/*************************************************************************
 * Process identity, environment, working directory
 *************************************************************************/

int   port_getpid(void)            { return getpid(); }
int   port_chdir(const char *path) { return chdir(path); }
/* JOS exposes chdir but no getcwd, so the shell cannot report where it is; pwd
 * says so rather than guess. A getcwd kernel call would fill this in. */
char *port_getcwd(char *buf, int cap) { (void)buf; (void)cap; return nil; }

/*
 * JOS has no process environment: the kernel spawn passes only argv and
 * resolves a bare command name against /bin, so there is no PATH to read and
 * nothing for a child to inherit. The shell keeps its own variables in its
 * frames (set_var/get_var), but port_spawn cannot carry them, so export does
 * not reach a child here. port_environ lists as empty, so the shell starts with
 * no imported names.
 */
/* JOS has no execute-permission test, so which/type/command -v report a name
 * as not found rather than guess. Wire this to a real check if JOS gains one. */
int   port_can_exec(const char *path)                { (void)path; return 0; }
/* No stat either, so every file test (-e, -f, -d, ...) is false here. */
int   port_filestat(const char *path)                { (void)path; return 0; }
char **port_environ(void)                            { static char *empty[1] = { nil }; return empty; }

/*************************************************************************
 * Byte and descriptor primitives
 *************************************************************************/

long port_read(int fd, void *buf, long n)        { return read(fd, buf, n); }
long port_write(int fd, const void *buf, long n) { return write(fd, buf, n); }
int  port_close(int fd)                           { return close(fd); }
int  port_pipe(int fd[2])                         { return pipe(fd); }
int  port_dup(int fd)                             { return dup(fd); }

/* Return -1 so the reader keeps to one byte at a time: block buffering stays
 * off on JOS until its seek() has been checked against the real kernel. JOS
 * seek takes POSIX whence numbering (SEEK_SET 0, SEEK_CUR 1, SEEK_END 2), so
 * once verified this can become `return seek(fd, off, whence);`. */
long
port_lseek(int fd, long off, int whence)
{
    (void)fd;
    (void)off;
    (void)whence;
    return -1;
}


/*
 * JOS has dup but no dup2. Emulate it with the close-then-dup trick: dup
 * returns the lowest free descriptor, so closing newfd first makes newfd that
 * descriptor and the fresh dup lands on it. This holds because the shell keeps
 * 0, 1 and 2 open and only ever rebinds one of those standard slots, so after
 * closing the target no lower descriptor is free. oldfd stays open, as dup2
 * leaves it. Returns newfd on success, or <0 if the dup failed.
 */
int
port_dup2(int oldfd, int newfd)
{
    int r;

    if (oldfd == newfd)
        return newfd;
    close(newfd);
    r = dup(oldfd);
    if (r >= 0 && r != newfd) {
        /* A lower slot was unexpectedly free; keep the dup2 contract. */
        close(r);
        return -1;
    }
    return r;
}

int
port_open_read(const char *path)
{
    return open(path, OREAD);
}

int
port_open_write(const char *path, int append)
{
    int fd;

    if (append) {
        fd = create(path, OWRITE, 0644);   /* create if absent */
        if (fd < 0)
            fd = open(path, OWRITE);
        if (fd >= 0)
            seek(fd, 0, 2);                 /* position at end: SEEK_END */
        return fd;
    }
    /* '>' truncates. QEMU's Tcreate does not truncate an existing file, so
     * remove it first, then create fresh. */
    remove(path);
    return create(path, OWRITE, 0644);
}

char *
port_tmpname(char *buf, int cap)
{
    static unsigned seq;
    int n = snprintf(buf, (size_t)cap, "jsht%03u.tmp", seq++ % 1000u);

    if (n <= 0 || n >= cap)
        return NULL;
    return buf;
}

int
port_remove(const char *path)
{
    return remove(path);
}

/*************************************************************************
 * $(...) output capture (see port.h). This platform has dup2, so capture goes
 * to a temporary file with fd 1 rebound onto it, and a command the body spawns
 * inherits fd 1 and is captured too. Calls nest through a small LIFO stack.
 *************************************************************************/
#define PORT_CAP_MAX 16
static struct { int save; int readback; char path[JSH_TMPMAX]; } port_cap_stk[PORT_CAP_MAX];
static int port_cap_sp;

FILE *
port_cap_begin(const char *path, int append)
{
    char tmp[JSH_TMPMAX];
    int fd, save, readback = (path == NULL);

    if (port_cap_sp >= PORT_CAP_MAX)
        return NULL;
    if (readback) {
        if (!port_tmpname(tmp, sizeof tmp))
            return NULL;
        path = tmp;
        append = 0;
    }
    fd = port_open_write(path, append);
    if (fd < 0)
        return NULL;
    save = port_dup(STDOUT_FILENO);
    if (save < 0 || port_dup2(fd, STDOUT_FILENO) < 0) {
        port_close(fd);
        if (readback)
            port_remove(path);
        return NULL;
    }
    port_close(fd);
    port_cap_stk[port_cap_sp].save = save;
    port_cap_stk[port_cap_sp].readback = readback;
    port_cap_stk[port_cap_sp].path[0] = '\0';
    if (readback)
        snprintf(port_cap_stk[port_cap_sp].path, JSH_TMPMAX, "%s", path);
    port_cap_sp++;
    return stdout;		/* builtin output: stdout -> fd 1 -> the capture */
}

int
port_cap_end(FILE *stream, char **buf)
{
    int i, len = 0;

    (void)stream;
    if (buf != NULL)
        *buf = NULL;
    if (port_cap_sp <= 0)
        return -1;
    i = --port_cap_sp;
    fflush(stdout);
    port_dup2(port_cap_stk[i].save, STDOUT_FILENO);
    port_close(port_cap_stk[i].save);
    if (port_cap_stk[i].readback) {
        if (buf != NULL) {
            int rfd = port_open_read(port_cap_stk[i].path);

            if (rfd >= 0) {
                char *b = NULL, chunk[1024];
                long r;

                while ((r = port_read(rfd, chunk, (long)sizeof chunk)) > 0) {
                    char *nb = realloc(b, (size_t)len + (size_t)r + 1);

                    if (nb == NULL) { free(b); b = NULL; len = 0; break; }
                    b = nb;
                    memcpy(b + len, chunk, (size_t)r);
                    len += (int)r;
                }
                if (b != NULL)
                    b[len] = '\0';
                *buf = b;
                port_close(rfd);
            }
        }
        port_remove(port_cap_stk[i].path);
    }
    return len;
}

/*************************************************************************
 * Wait-status decoding
 *
 * await() reports success as an empty exit string, which port_wait encodes as
 * a wstatus of 0 and failure as (1 << 8), so the exit status lives in the high
 * byte.
 *************************************************************************/

int port_ws_exited(int ws)   { (void)ws; return 1; }
int port_ws_code(int ws)     { return ws >> 8; }
int port_ws_signaled(int ws) { (void)ws; return 0; }
int port_ws_termsig(int ws)  { (void)ws; return 0; }

/*************************************************************************
 * Running a command (spawn model, inherited fds)
 *************************************************************************/

/*
 * Spawn argv as a fresh program. The child inherits the shell's descriptors
 * 0-2, so bind each requested fd onto the matching shell descriptor first, then
 * spawn, then restore. fds[k] < 0 leaves the shell's own fd k in place. The JOS
 * kernel spawn carries no environment, so env is ignored and export does not
 * reach the child.
 */
port_handle
port_spawn(char **argv, const int fds[3], char **env)
{
    int save[3];
    int k, pid;

    (void)env;

    for (k = 0; k < 3; k++) {
        save[k] = -1;
        if (fds[k] >= 0 && fds[k] != k) {
            save[k] = dup(k);
            port_dup2(fds[k], k);
        }
    }

    pid = spawn(argv[0], argv);
    if (pid < 0) {
        write(STDOUT_FILENO, argv[0], (long)strlen(argv[0]));
        puts(": not found");
    }

    for (k = 2; k >= 0; k--) {
        if (save[k] >= 0) {
            port_dup2(save[k], k);
            close(save[k]);
        }
    }
    return (port_handle)pid;
}

/*
 * Wait for one specific child, reaping any background jobs that finish first.
 * await reaps whichever child is ready, so loop until the wanted pid comes back
 * and drop the others. Returns 1 and fills *ws with the synthetic wstatus.
 */
int
port_wait(port_handle h, int *ws)
{
    char status[128];
    int got;

    for (;;) {
        got = await(status, sizeof status);
        if (got < 0) {
            *ws = 0;			/* no children left, or a note woke us */
            return 1;
        }
        if (got == (int)h) {
            *ws = status[0] ? (1 << 8) : 0;   /* nonempty exit string = fail */
            return 1;
        }
    }
}

/* Reap one finished background child without blocking. */
int
port_reap_nohang(int *ws, port_handle *who)
{
    int pid = reap();

    if (pid > 0) {
        *ws = 0;
        *who = (port_handle)pid;
        return 1;
    }
    return 0;
}
