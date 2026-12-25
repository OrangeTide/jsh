/* hexdump.c : a canonical hex dump. Each line is an 8-digit offset, then up to
 * sixteen bytes in hex, then those bytes as text with a non-printing byte shown
 * as '.'. Reads each named file in turn, or standard input with none. This is
 * the "hexdump -C" layout; there are no options. */

#include "libcmd.h"
#include "port.h"

static int
dump(struct cmd_in *in, unsigned long *offp)
{
    unsigned char line[16];
    char buf[96];
    int c = 0, n, i, bi;

    for (;;) {
        n = 0;
        while (n < 16 && (c = cmd_getc(in)) >= 0)
            line[n++] = (unsigned char)c;
        if (n == 0)
            break;
        bi = snprintf(buf, sizeof buf, "%08lx  ", *offp);
        for (i = 0; i < 16; i++) {
            if (i < n)
                bi += snprintf(buf + bi, sizeof buf - bi, "%02x ", line[i]);
            else
                bi += snprintf(buf + bi, sizeof buf - bi, "   ");
            if (i == 7)
                buf[bi++] = ' ';
        }
        buf[bi++] = ' ';
        buf[bi++] = '|';
        for (i = 0; i < n; i++)
            buf[bi++] = (line[i] >= 0x20 && line[i] < 0x7f)
                ? (char)line[i] : '.';
        buf[bi++] = '|';
        buf[bi++] = '\n';
        cmd_writeall(STDOUT_FILENO, buf, bi);
        *offp += (unsigned long)n;
        if (c < 0)
            break;
    }
    return c == -2 ? -1 : 0;
}

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    unsigned long off = 0;
    char tail[16];
    int i, n, rc = 0;
    struct cmd_in in;

    port_init();
    if (argc < 2) {
        cmd_in_init(&in, STDIN_FILENO);
        rc = dump(&in, &off) < 0 ? 1 : 0;
    } else {
        for (i = 1; i < argc; i++) {
            int fd = port_open_read(argv[i]);

            if (fd < 0) {
                cmd_warn(prog, "cannot open", argv[i]);
                rc = 1;
                continue;
            }
            cmd_in_init(&in, fd);
            if (dump(&in, &off) < 0)
                rc = 1;
            port_close(fd);
        }
    }
    n = snprintf(tail, sizeof tail, "%08lx\n", off);
    cmd_writeall(STDOUT_FILENO, tail, n);
    return rc;
}
