/* plat-posix.c : the POSIX port of jsh (the reference seam) */

/*
 * Build: cc -std=c99 -D_POSIX_C_SOURCE=200809L \
 *           -DPORT_HAVE_FORK -DPORT_HAS_RAW_TTY jsh.c plat-posix.c -o jsh
 *
 * The fork model: a command runs as a forked child that arranges its own
 * descriptors and exec's. The console has a raw mode, so jsh runs its own line
 * editor. PATH search and the non-exec /bin/sh fallback live in
 * port_child_exec.
 */

#include "port.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

extern char **environ;

#ifndef _PATH_BSHELL
#define _PATH_BSHELL "/bin/sh"
#endif

/*************************************************************************
 * Console
 *************************************************************************/

static int interactive;          /* standard input is a terminal */
static struct termios saved_term; /* the cooked settings to restore */
static struct termios raw_mode;   /* the raw settings for the editor */
static int raw_active;            /* raw mode is currently in effect */

void
port_init(void)
{
    interactive = isatty(STDIN_FILENO);
    if (!interactive)
        return;
    if (tcgetattr(STDIN_FILENO, &saved_term))
        return;
    raw_mode = saved_term;
    raw_mode.c_lflag &= ~(ICANON | ECHO);  /* no canonical input, no echo */
    raw_mode.c_cc[VMIN] = 1;
    raw_mode.c_cc[VTIME] = 0;
}

int
port_isatty(void)
{
    return interactive;
}

void
port_term_raw(void)
{
    if (!interactive)
        return;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &raw_mode) == 0)
        raw_active = 1;
}

void
port_term_restore(void)
{
    if (!raw_active)
        return;
    { static const char cr = '\r';
      ssize_t w = write(STDOUT_FILENO, &cr, 1); (void)w; }
    tcsetattr(STDIN_FILENO, TCSANOW, &saved_term);
    raw_active = 0;
}

/*************************************************************************
 * Process identity, environment, working directory
 *************************************************************************/

int   port_getpid(void)                             { return (int)getpid(); }
int
port_can_exec(const char *path)
{
    struct stat st;

    /* A directory passes access(X_OK) (it is searchable), so require a regular
     * file as well, the way an exec would. */
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode))
        return 0;
    return access(path, X_OK) == 0;
}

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
    if (access(path, X_OK) == 0)
        f |= PORT_F_EXEC;
    return f;
}
char **port_environ(void)                           { return environ; }
int   port_chdir(const char *path)                  { return chdir(path); }
char *port_getcwd(char *buf, int cap)               { return getcwd(buf, (size_t)cap); }

/*************************************************************************
 * Byte and descriptor primitives
 *************************************************************************/

long port_read(int fd, void *buf, long n)        { return read(fd, buf, (size_t)n); }
long port_write(int fd, const void *buf, long n) { return write(fd, buf, (size_t)n); }
int  port_close(int fd)                           { return close(fd); }
int  port_pipe(int fd[2])                         { return pipe(fd); }

long
port_lseek(int fd, long off, int whence)
{
    return (long)lseek(fd, (off_t)off,
                       whence == PORT_SEEK_CUR ? SEEK_CUR : SEEK_SET);
}

int  port_dup(int fd)                             { return dup(fd); }
int  port_dup2(int oldfd, int newfd)             { return dup2(oldfd, newfd); }

int
port_open_read(const char *path)
{
    return open(path, O_RDONLY, 0666);
}

int
port_open_write(const char *path, int append)
{
    int flags = O_CREAT | O_WRONLY | (append ? O_APPEND : O_TRUNC);

    return open(path, flags, 0666);
}

#ifdef PORT_HAVE_GLOB
#include <dirent.h>

struct port_dir { DIR *d; };

port_dir *
port_opendir(const char *path)
{
    static struct port_dir h;	/* one listing at a time is all jsh needs */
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

char *
port_tmpname(char *buf, int cap)
{
    static unsigned seq;
    const char *dir = getenv("TMPDIR");
    int n;

    if (dir == NULL || dir[0] == '\0')
        dir = "/tmp";
    n = snprintf(buf, (size_t)cap, "%s/jsh%d-%u.tmp", dir,
                 (int)getpid(), seq++);
    if (n <= 0 || n >= cap)
        return NULL;
    return buf;
}

int
port_remove(const char *path)
{
    return unlink(path);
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
 *************************************************************************/

int port_ws_exited(int ws)   { return WIFEXITED(ws); }
int port_ws_code(int ws)     { return WEXITSTATUS(ws); }
int port_ws_signaled(int ws) { return WIFSIGNALED(ws); }
int port_ws_termsig(int ws)  { return WTERMSIG(ws); }

/*************************************************************************
 * Running a command (fork model)
 *************************************************************************/

port_handle
port_fork(void)
{
    /* Empty the shared stdout buffer before the fork, so the child inherits
     * nothing to flush and the parent's pending output is not duplicated. */
    fflush(stdout);
    return (port_handle)fork();
}

void
port_child_exit(int code)
{
    /* A builtin that ran in this child (a pipeline stage, say) may hold output
     * in the stdio buffer; _exit would drop it, so flush first. */
    fflush(stdout);
    _exit(code);
}

int
port_waitpid(port_handle pid, int *ws)
{
    return (int)waitpid((pid_t)pid, ws, 0);
}

/*
 * padvance - write the next PATH entry joined to cmd into buf. Advances *pathp
 * past the entry. Returns the length, or -1 if it would overflow.
 */
static int
padvance(const char **pathp, const char *cmd, char *buf, int cap)
{
    int len, cmdlen;
    const char *start = *pathp, *cur;

    len = (int)strcspn(start, ":");
    cur = start + len;
    *pathp = *cur == ':' ? cur + 1 : NULL;

    cmdlen = (int)strlen(cmd);
    if (len + 1 + cmdlen >= cap) {
        errno = ENAMETOOLONG;
        return -1;
    }
    memcpy(buf, start, (size_t)len);
    if (len && buf[len - 1] != '/')
        buf[len++] = '/';
    memcpy(buf + len, cmd, (size_t)cmdlen + 1);
    return len + cmdlen;
}

/*
 * tryexec - exec file directly, then, if it is not an executable image, retry
 * it as a /bin/sh script. argv[-1] is the spare slot expand_args left for the
 * prepended shell name. env is the environment the shell built. Returns only on
 * failure.
 */
static void
tryexec(const char *file, char **argv, char **env)
{
    execve(file, argv, env);
    if (errno == ENOEXEC) {
        *argv-- = (char *)file;
        *argv = (char *)_PATH_BSHELL;
        execve(_PATH_BSHELL, argv, env);
    }
}

/* Find NAME in a NULL-terminated "NAME=VALUE" array, or NULL. */
static const char *
env_lookup(char **env, const char *name)
{
    size_t n = strlen(name);
    char **e;

    for (e = env; e && *e; e++)
        if (strncmp(*e, name, n) == 0 && (*e)[n] == '=')
            return *e + n + 1;
    return NULL;
}

void
port_child_exec(char **argv, char **env)
{
    char filename[PATH_MAX];
    const char *path;

    /* A name with a '/' is a path; do not search PATH for it. */
    if (strchr(argv[0], '/')) {
        tryexec(argv[0], argv, env);
        return;
    }
    path = env_lookup(env, "PATH");
    if (!path)
        path = "/bin:/usr/bin";
    while (path && padvance(&path, argv[0], filename, (int)sizeof filename) >= 0)
        tryexec(filename, argv, env);
    if (!errno)
        errno = ENOENT;
}

/*************************************************************************
 * Background reaping and kill
 *************************************************************************/

int
port_reap_nohang(int *ws, port_handle *who)
{
    pid_t p = waitpid(-1, ws, WNOHANG);

    if (p > 0) {
        *who = (port_handle)p;
        return 1;
    }
    return 0;
}
