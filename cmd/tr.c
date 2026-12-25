/* tr.c : translate or delete characters on standard input. "tr set1 set2"
 * maps each character in set1 to the one at the same position in set2 (if set2
 * is shorter, its last character repeats). -d deletes the characters in set1;
 * -s squeezes a run of a mapped/matched character down to one. A set expands
 * ranges (a-z) and the escapes \n \t \r \\. Reads standard input only. */

#include "libcmd.h"
#include "xgetopt.h"
#include "port.h"

/* Expand a set string into an explicit byte array. Returns the length, or -1
 * on overflow. */
static int
expand(const char *s, unsigned char *out, int max)
{
    int n = 0;

    while (*s) {
        unsigned char c;

        if (*s == '\\' && s[1]) {
            s++;
            switch (*s) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case '\\': c = '\\'; break;
            default: c = (unsigned char)*s; break;
            }
            s++;
        } else {
            c = (unsigned char)*s++;
        }

        /* A range a-z: the char c, a '-', then an end char. */
        if (*s == '-' && s[1]) {
            unsigned char hi = (unsigned char)s[1];

            s += 2;
            for (; c <= hi; c++) {
                if (n >= max)
                    return -1;
                out[n++] = c;
                if (c == 0xff)
                    break;
            }
            continue;
        }
        if (n >= max)
            return -1;
        out[n++] = c;
    }
    return n;
}

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    unsigned char set1[256], set2[256];
    int c, opt_d = 0, opt_s = 0, n1, n2 = 0, last = -1;
    struct cmd_in in;

    port_init();
    while ((c = xgetopt(argc, argv, "ds")) != -1) {
        switch (c) {
        case 'd': opt_d = 1; break;
        case 's': opt_s = 1; break;
        default:
            cmd_warn(prog, "usage: tr [-ds] set1 [set2]", NULL);
            return 2;
        }
    }
    if (xoptind >= argc) {
        cmd_warn(prog, "usage: tr [-ds] set1 [set2]", NULL);
        return 2;
    }
    n1 = expand(argv[xoptind++], set1, sizeof set1);
    if (!opt_d && xoptind < argc)
        n2 = expand(argv[xoptind++], set2, sizeof set2);
    if (n1 < 0 || n2 < 0) {
        cmd_warn(prog, "set too large", NULL);
        return 2;
    }

    cmd_in_init(&in, STDIN_FILENO);
    while ((c = cmd_getc(&in)) >= 0) {
        unsigned char cc = (unsigned char)c;
        int j, inset = 0, mapped = cc;
        char out;

        for (j = 0; j < n1; j++)
            if (set1[j] == cc) {
                inset = 1;
                if (!opt_d && n2 > 0)
                    mapped = set2[j < n2 ? j : n2 - 1];
                break;
            }
        if (opt_d && inset)
            continue;
        if (opt_s && inset && mapped == last)
            continue;
        out = (char)mapped;
        cmd_writeall(STDOUT_FILENO, &out, 1);
        last = (opt_s && inset) ? mapped : -1;
    }
    return c == -2 ? 1 : 0;
}
