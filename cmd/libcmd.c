/* libcmd.c : small shared helpers for the cmd/ utilities */

#include "libcmd.h"
#include "port.h"

#ifdef CMD_REDIRECTABLE_FDS
/* The standard descriptors the applet build retargets; see libcmd.h. They
 * start at the usual 0/1/2 and the shell repoints them around each call. */
int cmd_fd_in = 0, cmd_fd_out = 1, cmd_fd_err = 2;
#endif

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

void
cmd_fmt_mode(int type, unsigned perm, char *out)
{
    /* Indexed by PORTX_T_*: other, reg, dir, lnk, chr, blk, fifo, sock. */
    static const char typechar[] = { '?', '-', 'd', 'l', 'c', 'b', 'p', 's' };
    static const char bit[] = "rwx";
    int i;

    out[0] = (type >= 0 && type < (int)sizeof typechar) ? typechar[type] : '?';
    for (i = 0; i < 9; i++)
        out[1 + i] = (perm & (1u << (8 - i))) ? bit[i % 3] : '-';
    out[10] = '\0';
}

int
cmd_fmt_time(long epoch, char *buf, int cap)
{
    long days = epoch / 86400, secs = epoch % 86400;
    long z, era, y;
    unsigned doe, yoe, doy, mp, d, m;
    int hh, mm;

    if (secs < 0) {
        secs += 86400;
        days -= 1;
    }
    hh = (int)(secs / 3600);
    mm = (int)((secs % 3600) / 60);

    /* Civil date from days since the epoch (Howard Hinnant's algorithm), in
     * UTC, so no timezone or locale is needed on any platform. */
    z = days + 719468;
    era = (z >= 0 ? z : z - 146096) / 146097;
    doe = (unsigned)(z - era * 146097);
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = (long)yoe + era * 400;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y += (m <= 2);

    return snprintf(buf, cap, "%04ld-%02u-%02u %02u:%02u",
                    y, m, d, (unsigned)hh, (unsigned)mm);
}
