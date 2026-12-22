/* plat-win32.c : the Win32 port of jsh */

/*
 * Build with mingw-w64 (runs on Windows, and under wine for testing):
 *   x86_64-w64-mingw32-gcc -std=c99 -DPORT_INHERIT_FDS \
 *       -O2 -Wall -Wextra jsh.c plat-win32.c -o jsh.exe
 *
 * Win32 has no fork, so this is the spawn model. The C runtime does have the
 * POSIX-shaped descriptor calls (_open, _dup2, _pipe, ...) and _spawnvp starts
 * a child that inherits the caller's descriptors 0-2, so it is the spawn model
 * with PORT_INHERIT_FDS: port_spawn rebinds the shell's own fds to the wanted
 * ones, spawns, and restores, exactly like the JOS and DOS platforms. The
 * console is left cooked (no raw line editor yet), so PORT_HAS_RAW_TTY is unset
 * and jsh uses the cooked reader; the console echoes and edits input itself.
 *
 * Descriptors 0/1/2 and every file and pipe are put in binary mode, so the CRT
 * does no CR/LF translation and jsh sees the same bytes a Unix build would.
 */

#include "port.h"

#include <windows.h>
#include <direct.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <sys/stat.h>

extern char **_environ;

/*************************************************************************
 * Console
 *************************************************************************/

void
port_init(void)
{
    /* Binary mode on the standard descriptors: no \n <-> \r\n translation, so
     * output matches a Unix build byte for byte. */
    _setmode(0, _O_BINARY);
    _setmode(1, _O_BINARY);
    _setmode(2, _O_BINARY);
}

int  port_isatty(void)       { return _isatty(0); }
void port_term_raw(void)     { }
void port_term_restore(void) { }

/*************************************************************************
 * Process identity, environment, working directory
 *************************************************************************/

int   port_getpid(void)                            { return _getpid(); }
int   port_can_exec(const char *path)              { return _access(path, 0) == 0; }

int
port_filestat(const char *path)
{
    struct _stat st;
    int f;

    if (_stat(path, &st) != 0)
        return 0;
    f = PORT_F_EXIST;
    /* Windows has no execute bit; a regular file is runnable, so mark it. */
    if (st.st_mode & _S_IFREG)
        f |= PORT_F_REG | PORT_F_EXEC;
    if (st.st_mode & _S_IFDIR)
        f |= PORT_F_DIR;
    if (_access(path, 4) == 0)
        f |= PORT_F_READ;
    if (_access(path, 2) == 0)
        f |= PORT_F_WRITE;
    return f;
}

char **port_environ(void)                          { return _environ; }
int   port_chdir(const char *path)                 { return _chdir(path); }
char *port_getcwd(char *buf, int cap)              { return _getcwd(buf, cap); }

/*************************************************************************
 * Byte and descriptor primitives
 *************************************************************************/

long port_read(int fd, void *buf, long n)        { return _read(fd, buf, (unsigned)n); }
long port_write(int fd, const void *buf, long n) { return _write(fd, buf, (unsigned)n); }
int  port_close(int fd)                           { return _close(fd); }

long
port_lseek(int fd, long off, int whence)
{
    return (long)_lseek(fd, off,
                        whence == PORT_SEEK_CUR ? SEEK_CUR : SEEK_SET);
}

int  port_dup(int fd)                             { return _dup(fd); }
int  port_dup2(int oldfd, int newfd)             { return _dup2(oldfd, newfd); }
int  port_pipe(int fd[2])                         { return _pipe(fd, 4096, _O_BINARY); }

int
port_open_read(const char *path)
{
    return _open(path, _O_RDONLY | _O_BINARY);
}

int
port_open_write(const char *path, int append)
{
    int flags = _O_WRONLY | _O_CREAT | _O_BINARY | (append ? _O_APPEND : _O_TRUNC);

    return _open(path, flags, _S_IREAD | _S_IWRITE);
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

/*
 * Directory listing, for command-line globbing. The shell does not enable it on
 * Win32 (PORT_HAVE_GLOB is unset in the shell build, so this is compiled out),
 * but the cmd/ utilities build the plat file with the flag so ls can read a
 * directory. The CRT's <dirent.h> supplies the usual opendir family.
 */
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

/*************************************************************************
 * Wait-status decoding
 *
 * _cwait fills the status with the child's exit code; there is no signal
 * notion, so a process always "exits".
 *************************************************************************/

int port_ws_exited(int ws)   { (void)ws; return 1; }
int port_ws_code(int ws)     { return ws; }
int port_ws_signaled(int ws) { (void)ws; return 0; }
int port_ws_termsig(int ws)  { (void)ws; return 0; }

/*************************************************************************
 * Running a command (spawn model, inherited fds)
 *************************************************************************/

/*
 * Launch argv as a child that inherits the shell's descriptors 0-2. Bind each
 * wanted fd onto the matching standard descriptor first, then spawn, then
 * restore. fds[k] < 0 leaves the shell's own fd k in place. _spawnvpe searches
 * PATH and hands the child env, but does not add an extension, so retry a bare,
 * extensionless name with ".exe" appended.
 */
port_handle
port_spawn(char **argv, const int fds[3], char **env)
{
    int save[3];
    int k;
    intptr_t h;

    for (k = 0; k < 3; k++)
        save[k] = -1;
    for (k = 0; k < 3; k++) {
        if (fds[k] >= 0 && fds[k] != k) {
            save[k] = _dup(k);
            _dup2(fds[k], k);
        }
    }

    h = _spawnvpe(_P_NOWAIT, argv[0], (const char *const *)argv,
                  (const char *const *)env);
    if (h == -1 && errno == ENOENT &&
        !strchr(argv[0], '.') && !strchr(argv[0], '\\') &&
        !strchr(argv[0], '/')) {
        char withext[260];
        char *saved0 = argv[0];
        size_t len = strlen(argv[0]);

        if (len + 4 < sizeof withext) {
            memcpy(withext, argv[0], len);
            memcpy(withext + len, ".exe", 5);
            argv[0] = withext;
            h = _spawnvpe(_P_NOWAIT, argv[0], (const char *const *)argv,
                          (const char *const *)env);
            argv[0] = saved0;
        }
    }
    if (h == -1) {
        _write(STDOUT_FILENO, argv[0], (unsigned)strlen(argv[0]));
        puts(": not found");
    }

    for (k = 2; k >= 0; k--) {
        if (save[k] >= 0) {
            _dup2(save[k], k);
            _close(save[k]);
        }
    }
    return (port_handle)h;
}

int
port_wait(port_handle h, int *ws)
{
    int termstat = 0;

    if (_cwait(&termstat, (intptr_t)h, 0) == -1) {
        *ws = 0;
        return 1;
    }
    *ws = termstat;
    return 1;
}

/* No non-blocking child reap on this platform; a backgrounded child is left to the
 * system when the shell exits. */
int
port_reap_nohang(int *ws, port_handle *who)
{
    (void)ws;
    (void)who;
    return 0;
}
