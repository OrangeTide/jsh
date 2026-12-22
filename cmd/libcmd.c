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

void
cmd_in_init(struct cmd_in *in, int fd)
{
    in->fd = fd;
    in->pos = 0;
    in->len = 0;
}

int
cmd_getc(struct cmd_in *in)
{
    if (in->pos >= in->len) {
        long n = port_read(in->fd, in->buf, (long)sizeof in->buf);

        if (n < 0)
            return -2;
        if (n == 0)
            return -1;
        in->len = (int)n;
        in->pos = 0;
    }
    return (unsigned char)in->buf[in->pos++];
}

int
cmd_getline(struct cmd_in *in, char *buf, int cap)
{
    int i = 0, c = cmd_getc(in);

    if (c < 0)
        return c;
    while (c >= 0 && c != '\n') {
        if (i < cap - 1)
            buf[i++] = (char)c;
        c = cmd_getc(in);
    }
    buf[i] = '\0';
    return i;
}
