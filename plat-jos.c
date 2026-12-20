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
 * This file is a translation of the JOS paths that lived in jsh.c before the
 * seam existed. It cannot be compiled in the host tree (it needs u.h/clib.h
 * from the JOS tree), so it has not been built here.
 */

#include "port.h"

/* The JOS kernel/user API that the lifecycle calls below rest on (u.h/clib.h):
 *   spawn(path, argv)   start a program image, return a pid (<0 on failure)
 *   await(buf, n)       reap any child; the exit string is empty on success
 *   reap()              reap a finished child without blocking, return its pid
 *   create/open/close/read/write/dup/dup2/seek/remove/pipe/chdir/getpid
 * OWRITE, OREAD and the SEEK_END whence (2) come from u.h as well.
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

int   port_getpid(void)                            { return getpid(); }
char *port_getenv(const char *name)                { return getenv(name); }
void  port_setenv(const char *name, const char *v) { setenv(name, v, 1); }
char **port_environ(void)                          { extern char **environ; return environ; }
int   port_chdir(const char *path)                 { return chdir(path); }

/*************************************************************************
 * Byte and descriptor primitives
 *************************************************************************/

long port_read(int fd, void *buf, long n)        { return read(fd, buf, (int)n); }
long port_write(int fd, const void *buf, long n) { return write(fd, buf, (int)n); }
int  port_close(int fd)                           { return close(fd); }
int  port_pipe(int fd[2])                         { return pipe(fd); }
int  port_dup(int fd)                             { return dup(fd); }
int  port_dup2(int oldfd, int newfd)             { return dup2(oldfd, newfd); }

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
 * spawn, then restore. fds[k] < 0 leaves the shell's own fd k in place.
 */
port_handle
port_spawn(char **argv, const int fds[3])
{
    int save[3];
    int k, pid;

    for (k = 0; k < 3; k++) {
        save[k] = -1;
        if (fds[k] >= 0 && fds[k] != k) {
            save[k] = dup(k);
            dup2(fds[k], k);
        }
    }

    pid = spawn(argv[0], argv);
    if (pid < 0) {
        write(STDOUT_FILENO, argv[0], (int)strlen(argv[0]));
        puts(": not found");
    }

    for (k = 2; k >= 0; k--) {
        if (save[k] >= 0) {
            dup2(save[k], k);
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

/* No kill on JOS. */
int
port_kill(port_handle h, int status)
{
    (void)h;
    (void)status;
    return -1;
}
