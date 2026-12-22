/* libcmd.c : small shared helpers for the cmd/ utilities */

#include "libcmd.h"
#include "port.h"

const char *
cmd_basename(const char *argv0)
{
    const char *p;

    if (argv0 == NULL)
        return "";
    p = strrchr(argv0, '/');
    return p ? p + 1 : argv0;
}

int
cmd_writeall(int fd, const void *buf, long n)
{
    const char *p = buf;

    while (n > 0) {
        long w = port_write(fd, p, n);
        if (w <= 0)
            return -1;
        p += w;
        n -= w;
    }
    return 0;
}

void
cmd_warn(const char *prog, const char *msg, const char *arg)
{
    cmd_writeall(STDERR_FILENO, prog, (long)strlen(prog));
    cmd_writeall(STDERR_FILENO, ": ", 2);
    cmd_writeall(STDERR_FILENO, msg, (long)strlen(msg));
    if (arg != NULL) {
        cmd_writeall(STDERR_FILENO, " ", 1);
        cmd_writeall(STDERR_FILENO, arg, (long)strlen(arg));
    }
    cmd_writeall(STDERR_FILENO, "\n", 1);
}

int
cmd_copy(int in, int out)
{
    char buf[4096];
    long n;

    while ((n = port_read(in, buf, (long)sizeof buf)) > 0)
        if (cmd_writeall(out, buf, n) < 0)
            return -1;
    return n < 0 ? -1 : 0;
}
