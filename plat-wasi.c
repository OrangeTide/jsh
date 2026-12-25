/* plat-wasi.c : the WASI port of jsh */

/*
 * Build with the wasi-sdk clang for wasm32-wasi (runs under wasmtime, or in a
 * browser through a WASI shim):
 *   $(WASI_SDK)/bin/clang -std=c99 -Os \
 *       -DPORT_SERIAL jsh.c plat-wasi.c -o jsh.wasm
 *
 * WASI preview1 has no process creation: there is no fork, and no spawn or
 * exec. So by default this is the spawn model with port_spawn failing; an
 * external command reports "not found", and jsh runs as a builtins-only shell,
 * the same graceful degrade the JOS and skjegg ports show when their spawn
 * cannot carry what a command needs. The browser demo build adds one option,
 * PORT_WASI_HOST_SPAWN, which routes port_spawn to a host import that runs a
 * command outside the module (the demo's /bin); the shell itself is unchanged.
 * There are no pipes either, so PORT_SERIAL.
 *
 * WASI also has no fd-copy primitive: dup and dup2 are not implemented in
 * wasi-libc (its only fd call is a move, fd_renumber), so the shell cannot
 * rebind fd 1. This is therefore the fd-map model (PORT_INHERIT_FDS is left
 * unset, so PORT_SELF_FD_REBIND is not set): a redirect reaches a spawned child
 * through the fd map port_spawn is given, and an in-shell command's output is
 * captured by the port_cap_* seam below, which points the shell's output stream
 * (jout) at a file and routes a command the body spawns to the same file. So
 * this port never needs port_dup or port_dup2; they are defined only to satisfy
 * the seam and always fail.
 *
 * The C library is wasi-libc, reached through the usual <stdio.h> family, so no
 * PORT_LIBC_FREESTANDING. It is byte clean (no CR/LF translation), so port_init
 * is empty. Files, chdir and getcwd work within the directories the runtime
 * grants as preopens (wasmtime's --dir, or the browser shim's filesystem).
 */

#include "port.h"

#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

extern char **environ;

/*************************************************************************
 * Console
 *************************************************************************/

void port_init(void)         { }   /* wasi-libc is byte clean; nothing to set */
int  port_isatty(void)       { return isatty(0); }
void port_term_raw(void)     { }
void port_term_restore(void) { }

/*************************************************************************
 * Process identity, environment, working directory
 *************************************************************************/

int   port_getpid(void)               { return (int)getpid(); }

/* WASI cannot run an external program, so nothing is executable: which, type
 * and command -v report every name as not found rather than guess. */
int   port_can_exec(const char *path)  { (void)path; return 0; }

int
port_filestat(const char *path)
{
    struct stat st;
    int f;

    if (stat(path, &st) != 0)
        return 0;
    f = PORT_F_EXIST;
    if (S_ISREG(st.st_mode))
        f |= PORT_F_REG;
    if (S_ISDIR(st.st_mode))
        f |= PORT_F_DIR;
    if (access(path, R_OK) == 0)
        f |= PORT_F_READ;
    if (access(path, W_OK) == 0)
        f |= PORT_F_WRITE;
    /* No execute on WASI, so PORT_F_EXEC stays clear: test -x is always false. */
    return f;
}

char **port_environ(void)             { return environ; }
int   port_chdir(const char *path)    { return chdir(path); }
char *port_getcwd(char *buf, int cap) { return getcwd(buf, (size_t)cap); }

/*************************************************************************
 * Byte and descriptor primitives
 *************************************************************************/

long port_read(int fd, void *buf, long n)        { return read(fd, buf, (size_t)n); }
long port_write(int fd, const void *buf, long n) { return write(fd, buf, (size_t)n); }
int  port_close(int fd)                           { return close(fd); }
int  port_pipe(int fd[2])                         { (void)fd; return -1; } /* no pipes */

long
port_lseek(int fd, long off, int whence)
{
    return (long)lseek(fd, off,
                       whence == PORT_SEEK_CUR ? SEEK_CUR : SEEK_SET);
}

int  port_open_read(const char *path)  { return open(path, O_RDONLY); }

int
port_open_write(const char *path, int append)
{
    int flags = O_WRONLY | O_CREAT | (append ? 0 : O_TRUNC);
    int fd = open(path, flags, S_IRUSR | S_IWUSR);

    if (fd >= 0 && append)
        lseek(fd, 0L, SEEK_END);
    return fd;
}

#ifdef PORT_HAVE_GLOB
#include <dirent.h>

struct port_dir { DIR *d; };

port_dir *
port_opendir(const char *path)
{
    static struct port_dir h;	/* jsh lists one directory at a time */
    DIR *d = opendir(path && path[0] ? path : ".");

    if (d == NULL)
        return NULL;
    h.d = d;
    return &h;
}

const char *
port_readdir(port_dir *h)
{
    struct dirent *e = readdir(h->d);

    return e ? e->d_name : NULL;
}

void
port_closedir(port_dir *h)
{
    closedir(h->d);
}
#endif

/* WASI has no fd-copy primitive. The fd-map model keeps jsh.c from calling
 * these on this port; they are here only to complete the seam, and fail. */
int  port_dup(int fd)                  { (void)fd; errno = ENOSYS; return -1; }
int  port_dup2(int oldfd, int newfd)   { (void)oldfd; (void)newfd; errno = ENOSYS; return -1; }

/*************************************************************************
 * Wait-status decoding (no child ever runs, so these are nominal)
 *************************************************************************/

int port_ws_exited(int ws)   { (void)ws; return 1; }
int port_ws_code(int ws)     { return ws; }
int port_ws_signaled(int ws) { (void)ws; return 0; }
int port_ws_termsig(int ws)  { (void)ws; return 0; }

/* When >= 0, a spawned command's stdout (slot 1, if not otherwise placed) is
 * sent here. The output-capture seam (port_cap_begin) sets it to the capture
 * file's descriptor while it runs a $(...) body, so a command the body spawns
 * through the host reaches the same file and is captured too. */
static int cmdsub_out_fd = -1;

/*************************************************************************
 * Running a command (spawn model, but WASI cannot spawn)
 *************************************************************************/

#ifdef PORT_WASI_HOST_SPAWN
/*
 * The browser demo supplies a small /bin. port_spawn hands argv, the three
 * descriptor numbers, and the shell's current directory to a host function the
 * page imports (module "jsh", name "run"), which runs a file command such as ls
 * or cat against the sandbox filesystem and returns its exit status, or a
 * negative value for a command it does not implement. The cwd is passed because
 * the host /bin resolves relative paths itself, outside wasi-libc, so without it
 * a command such as ls would always act on the preopen root and ignore cd. This
 * import exists only in the demo build; the wasmtime smoke test builds
 * plat-wasi.c without PORT_WASI_HOST_SPAWN and keeps the builtins-only behavior
 * below, so it needs no such host.
 */
__attribute__((import_module("jsh"), import_name("run")))
extern int jsh_host_run(const char *const *argv, int argc,
                        int fd0, int fd1, int fd2, const char *cwd);

static int host_status;		/* status of the last host-run command */

port_handle
port_spawn(char **argv, const int fds[3], char **env)
{
    char cwd[1024];
    int argc = 0, st, out;

    (void)env;
    while (argv[argc] != NULL)
        argc++;
    if (port_getcwd(cwd, (int)sizeof cwd) == NULL)
        cwd[0] = '\0';
    /* A redirect placed slot 1; else, while a $(...) is captured, the capture
     * file; else the shell's own fd 1 (the host reads -1 as the console). */
    out = fds[1] >= 0 ? fds[1] : cmdsub_out_fd;
    st = jsh_host_run((const char *const *)argv, argc,
                      fds[0], out, fds[2], cwd);
    if (st < 0) {		/* the host has no such command */
        write(STDERR_FILENO, argv[0], (size_t)strlen(argv[0]));
        write(STDERR_FILENO, ": not found\n", 12);
        return 0;
    }
    host_status = st;
    return 1;			/* a positive handle; port_wait yields the status */
}

int
port_wait(port_handle h, int *ws)
{
    (void)h;
    *ws = host_status;
    return 1;
}
#else
/* WASI preview1 has no process creation, so no external command can run. Report
 * it the way the seam asks and return failure; jsh falls back to builtins. */
port_handle
port_spawn(char **argv, const int fds[3], char **env)
{
    (void)fds;
    (void)env;
    write(STDERR_FILENO, argv[0], (size_t)strlen(argv[0]));
    write(STDERR_FILENO, ": not found\n", 12);
    return 0;
}

int
port_wait(port_handle h, int *ws)
{
    (void)h;
    *ws = 0;
    return 1;
}
#endif

int
port_reap_nohang(int *ws, port_handle *who)
{
    (void)ws;
    (void)who;
    return 0;
}

/*************************************************************************
 * Temporary files for the serial pipeline and the output capture. They land in
 * the current directory (the only writable place a WASI preopen grants) with a
 * leading dot, so a command run inside a $(...) that lists the directory (ls
 * without -a) does not show the capture file in its own captured output.
 *************************************************************************/

char *
port_tmpname(char *buf, int cap)
{
    static unsigned seq;
    int n;

    n = snprintf(buf, (size_t)cap, ".jsht%03u.tmp", seq++ % 1000u);
    if (n <= 0 || n >= cap)
        return NULL;
    return buf;
}

int port_remove(const char *path)     { return remove(path); }

/*************************************************************************
 * Output capture (see port.h). WASI has no dup2 to rebind fd 1, so a capture
 * goes to a file the shell points jout at, and cmdsub_out_fd is set to that
 * file's descriptor so a command the body spawns through the host (the demo's
 * /bin) writes to the same file and is captured too. The shell flushes jout
 * before each spawn, so the two interleave in order. For a $(...) body the file
 * is a temporary read back into a buffer; for a redirect it is the target file.
 * Calls nest LIFO. This needs a writable directory (the runtime's preopen);
 * jsh runs where one is granted.
 *************************************************************************/
#define PORT_CAP_MAX 16
static struct {
    FILE *fp;
    int prev_out;
    int readback;
    char path[JSH_TMPMAX];
} port_cap_stk[PORT_CAP_MAX];
static int port_cap_sp;

FILE *
port_cap_begin(const char *path, int append)
{
    char tmp[JSH_TMPMAX];
    FILE *fp;
    int i = port_cap_sp, readback = (path == NULL);

    if (i >= PORT_CAP_MAX)
        return NULL;
    if (readback) {
        if (!port_tmpname(tmp, sizeof tmp))
            return NULL;
        path = tmp;
        append = 0;
    }
    fp = fopen(path, append ? "ab" : "wb");
    if (fp == NULL)
        return NULL;
    port_cap_stk[i].fp = fp;
    port_cap_stk[i].readback = readback;
    port_cap_stk[i].prev_out = cmdsub_out_fd;
    port_cap_stk[i].path[0] = '\0';
    if (readback)
        snprintf(port_cap_stk[i].path, JSH_TMPMAX, "%s", path);
    cmdsub_out_fd = fileno(fp);	/* a spawned child's stdout joins this file */
    port_cap_sp++;
    return fp;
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
    fflush(port_cap_stk[i].fp);
    fclose(port_cap_stk[i].fp);
    cmdsub_out_fd = port_cap_stk[i].prev_out;
    if (port_cap_stk[i].readback) {
        if (buf != NULL) {
            int fd = port_open_read(port_cap_stk[i].path);

            if (fd >= 0) {
                char *b = NULL, chunk[512];
                long r;

                while ((r = port_read(fd, chunk, (long)sizeof chunk)) > 0) {
                    char *nb = realloc(b, (size_t)len + (size_t)r + 1);

                    if (nb == NULL) { free(b); b = NULL; len = 0; break; }
                    b = nb;
                    memcpy(b + len, chunk, (size_t)r);
                    len += (int)r;
                }
                if (b != NULL)
                    b[len] = '\0';
                *buf = b;
                port_close(fd);
            }
        }
        port_remove(port_cap_stk[i].path);
    }
    return len;
}
