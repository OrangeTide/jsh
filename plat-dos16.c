/* plat-dos16.c : the 16-bit real-mode DOS port of jsh */

/*
 * Build with ia16-elf-gcc for 16-bit real-mode DOS (runs under dosbox):
 *   ia16-elf-gcc -mcmodel=small -std=c99 -Os \
 *       -DPORT_INHERIT_FDS -DPORT_SERIAL \
 *       jsh.c plat-dos16.c -li86 -o jsh.exe
 *
 * This is the same spawn model as the 32-bit Open Watcom plat file (plat-dos.c):
 * DOS runs one program at a time, so spawnvpe(P_WAIT, ...) starts a child and
 * does not return until it exits, and there are no pipes. PORT_INHERIT_FDS
 * (the child inherits the shell's descriptors 0-2; port_spawn rebinds them,
 * spawns, restores) and PORT_SERIAL (a pipeline and a $(...) go through
 * temporary files). The difference is the C library: this uses ia16's newlib
 * plus libi86 (the _spawn* family), not the Open Watcom runtime.
 *
 * The small memory model gives separate 64 KB code and data segments. jsh's
 * static data (the node arena, the alias table and the hash cache) dominates
 * the data segment, so a tight target should shrink those; see PORTING.md.
 *
 * No binary/text mode is set here. ia16 newlib does no CR/LF translation on
 * DOS (O_BINARY is 0x10000, which does not even fit a 16-bit int, and there is
 * no setmode), so the std handles and every open() are already byte clean. The
 * cooked reader treats a stray CR as end of line, so a CRLF script redirected
 * in with `jsh < script` is read correctly either way.
 *
 * Built with ia16-elf-gcc and run under dosbox by `make test-dos16`
 * (test-dos16.sh), the real-mode counterpart of the 32-bit DOS smoke test.
 */

#include "port.h"

#include <errno.h>
#include <fcntl.h>
#include <process.h>
#include <sys/stat.h>
#include <unistd.h>

extern char **environ;

/* The exit status of the one child spawnvpe last ran. There is never more than
 * one child at a time, so a single slot is enough. */
static int dos_status;

/*************************************************************************
 * Console
 *************************************************************************/

void port_init(void)         { }   /* newlib ia16 is byte clean; nothing to set */
int  port_isatty(void)       { return isatty(0); }
void port_term_raw(void)     { }
void port_term_restore(void) { }

/*************************************************************************
 * Process identity, environment, working directory
 *************************************************************************/

int
port_getpid(void)
{
    return (int)getpid();
}

int
port_can_exec(const char *path)
{
    char buf[140];
    size_t len = strlen(path);

    /* DOS executability is by extension, and spawnvpe retries a bare name with
     * .exe then .com, so which must look the same way, not just for the name
     * as given. */
    if (access(path, 0) == 0)
        return 1;
    if (len + 5 > sizeof buf)
        return 0;
    memcpy(buf, path, len);
    memcpy(buf + len, ".exe", 5);
    if (access(buf, 0) == 0)
        return 1;
    memcpy(buf + len, ".com", 5);
    return access(buf, 0) == 0;
}

int
port_filestat(const char *path)
{
    struct stat st;
    int f;

    if (stat(path, &st) != 0)
        return 0;
    f = PORT_F_EXIST;
    /* DOS has no execute bit; a regular file is runnable, so mark it. */
    if (st.st_mode & S_IFREG)
        f |= PORT_F_REG | PORT_F_EXEC;
    if (st.st_mode & S_IFDIR)
        f |= PORT_F_DIR;
    if (access(path, 4) == 0)
        f |= PORT_F_READ;
    if (access(path, 2) == 0)
        f |= PORT_F_WRITE;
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
int  port_dup(int fd)                             { return dup(fd); }
int  port_dup2(int oldfd, int newfd)             { return dup2(oldfd, newfd); }
int  port_pipe(int fd[2])                         { (void)fd; return -1; } /* no pipes */

long
port_lseek(int fd, long off, int whence)
{
    return (long)lseek(fd, off,
                       whence == PORT_SEEK_CUR ? SEEK_CUR : SEEK_SET);
}

int
port_open_read(const char *path)
{
    return open(path, O_RDONLY);
}

int
port_open_write(const char *path, int append)
{
    int flags = O_WRONLY | O_CREAT | (append ? 0 : O_TRUNC);
    int fd = open(path, flags, S_IRUSR | S_IWUSR);

    /* O_APPEND on DOS is a C-runtime fiction (seek-to-end before each write)
     * and does not survive into a spawned child that inherits the handle, so
     * position the shared handle at end of file here instead. */
    if (fd >= 0 && append)
        lseek(fd, 0L, SEEK_END);
    return fd;
}

/*************************************************************************
 * Wait-status decoding (spawnvpe returns the child's exit code directly)
 *************************************************************************/

int port_ws_exited(int ws)   { (void)ws; return 1; }
int port_ws_code(int ws)     { return ws; }
int port_ws_signaled(int ws) { (void)ws; return 0; }
int port_ws_termsig(int ws)  { (void)ws; return 0; }

/*************************************************************************
 * Running a command (spawn model, synchronous, inherited fds)
 *************************************************************************/

/*
 * Launch argv as a child that inherits the shell's descriptors 0-2. Bind each
 * wanted fd onto the matching standard descriptor first, then spawn (which runs
 * the child to completion, since DOS is single-tasking), then restore. spawnvpe
 * searches PATH and hands the child env, but may not add an extension, so retry
 * a bare name with ".exe".
 */
port_handle
port_spawn(char **argv, const int fds[3], char **env)
{
    int save[3];
    int k, rc;

    for (k = 0; k < 3; k++)
        save[k] = -1;
    for (k = 0; k < 3; k++) {
        if (fds[k] >= 0 && fds[k] != k) {
            save[k] = dup(k);
            dup2(fds[k], k);
        }
    }

    rc = spawnvpe(P_WAIT, argv[0], (const char * const *)argv,
                  (const char * const *)env);
    if (rc == -1 && errno == ENOENT &&
        !strchr(argv[0], '.') && !strchr(argv[0], '\\') &&
        !strchr(argv[0], '/')) {
        char withext[64];
        char *saved0 = argv[0];
        size_t len = strlen(argv[0]);

        if (len + 4 < sizeof withext) {
            memcpy(withext, argv[0], len);
            memcpy(withext + len, ".exe", 5);
            argv[0] = withext;
            rc = spawnvpe(P_WAIT, argv[0], (const char * const *)argv,
                          (const char * const *)env);
            argv[0] = saved0;
        }
    }

    for (k = 2; k >= 0; k--) {
        if (save[k] >= 0) {
            dup2(save[k], k);
            close(save[k]);
        }
    }

    if (rc == -1) {
        write(STDOUT_FILENO, argv[0], (size_t)strlen(argv[0]));
        puts(": not found");
        return 0;
    }
    dos_status = rc;
    return 1;			/* the child has already run; a dummy handle */
}

/* The child ran during port_spawn; hand back its stored status. */
int
port_wait(port_handle h, int *ws)
{
    (void)h;
    *ws = dos_status;
    return 1;
}

int
port_reap_nohang(int *ws, port_handle *who)
{
    (void)ws;
    (void)who;
    return 0;			/* no background on a serial platform */
}

/*************************************************************************
 * Temporary files for the serial pipeline and $(...) capture
 *************************************************************************/

/* A fresh 8.3 name in the current directory, which dosbox makes writable. */
char *
port_tmpname(char *buf, int cap)
{
    static unsigned seq;
    int n;

    n = sprintf(buf, "jsht%03u.tmp", seq++ % 1000u);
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
 * Output capture (see port.h). This platform has dup2, so capture goes to a
 * temporary file with fd 1 rebound onto it, and a command the body spawns
 * inherits fd 1 and is captured too. Calls nest through a small LIFO stack.
 *************************************************************************/
#define PORT_CAP_MAX 8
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
                char *b = NULL, chunk[256];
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
