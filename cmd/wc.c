/* wc.c : count lines, words and bytes of each file, or of standard input when
 * given none. -l, -w and -c select which counts to print; with none, all three
 * are printed. A word is a maximal run of non-whitespace. */

#include "libcmd.h"
#include "xgetopt.h"
#include "port.h"

static int
isspc(int c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r'
        || c == '\f' || c == '\v';
}

static void
count(struct cmd_in *in, unsigned long *lines, unsigned long *words,
      unsigned long *bytes)
{
    unsigned long l = 0, w = 0, b = 0;
    int c, inword = 0;

    while ((c = cmd_getc(in)) >= 0) {
        b++;
        if (c == '\n')
            l++;
        if (isspc(c)) {
            inword = 0;
        } else if (!inword) {
            inword = 1;
            w++;
        }
    }
    *lines = l;
    *words = w;
    *bytes = b;
}

static void
report(int wl, int ww, int wc, unsigned long l, unsigned long w,
       unsigned long b, const char *name)
{
    char buf[96];
    int n = 0;

    if (wl)
        n += snprintf(buf + n, sizeof buf - n, "%7lu", l);
    if (ww)
        n += snprintf(buf + n, sizeof buf - n, "%7lu", w);
    if (wc)
        n += snprintf(buf + n, sizeof buf - n, "%7lu", b);
    cmd_writeall(STDOUT_FILENO, buf, n);
    if (name != NULL) {
        cmd_writeall(STDOUT_FILENO, " ", 1);
        cmd_writeall(STDOUT_FILENO, name, (long)strlen(name));
    }
    cmd_writeall(STDOUT_FILENO, "\n", 1);
}

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    unsigned long l, w, b, tl = 0, tw = 0, tb = 0;
    int c, wl = 0, ww = 0, wc = 0, rc = 0, files;
    struct cmd_in in;

    port_init();
    while ((c = xgetopt(argc, argv, "lwc")) != -1) {
        switch (c) {
        case 'l': wl = 1; break;
        case 'w': ww = 1; break;
        case 'c': wc = 1; break;
        default:
            cmd_warn(prog, "usage: wc [-lwc] [file...]", NULL);
            return 2;
        }
    }
    if (!wl && !ww && !wc)
        wl = ww = wc = 1;

    files = argc - xoptind;
    if (files == 0) {
        cmd_in_init(&in, STDIN_FILENO);
        count(&in, &l, &w, &b);
        report(wl, ww, wc, l, w, b, NULL);
        return 0;
    }
    for (; xoptind < argc; xoptind++) {
        int fd = port_open_read(argv[xoptind]);

        if (fd < 0) {
            cmd_warn(prog, "cannot open", argv[xoptind]);
            rc = 1;
            continue;
        }
        cmd_in_init(&in, fd);
        count(&in, &l, &w, &b);
        port_close(fd);
        report(wl, ww, wc, l, w, b, argv[xoptind]);
        tl += l;
        tw += w;
        tb += b;
    }
    if (files > 1)
        report(wl, ww, wc, tl, tw, tb, "total");
    return rc;
}
