/* grep.c : print lines that contain a fixed pattern. This is a fixed-string
 * match (like fgrep), not a regular expression. -n numbers each matching line,
 * -v inverts the sense, -i ignores case, -c prints only a count. With several
 * files each matching line is prefixed with its file name. With no file, read
 * standard input. A line longer than the fixed buffer is truncated, as in cut. */

#include "libcmd.h"
#include "xgetopt.h"
#include "port.h"

#define GREP_LINE 8192

static int opt_n, opt_v, opt_i, opt_c;
static const char *pat;

static int
lower(int c)
{
    return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;
}

/* Case-insensitive substring search when opt_i, else a plain strstr. */
static int
matches(const char *line)
{
    if (!opt_i)
        return strstr(line, pat) != NULL;
    for (; *line; line++) {
        const char *a = line, *b = pat;

        while (*a && *b && lower((unsigned char)*a) == lower((unsigned char)*b)) {
            a++;
            b++;
        }
        if (!*b)
            return 1;
    }
    return 0;
}

static int
grep_stream(struct cmd_in *in, const char *name)
{
    char line[GREP_LINE], num[32];
    long lineno = 0, nmatch = 0;
    int len, k;

    while ((len = cmd_getline(in, line, GREP_LINE)) >= 0) {
        int hit = matches(line);

        lineno++;
        if (hit != !opt_v)
            continue;
        nmatch++;
        if (!opt_c) {
            if (name) {
                cmd_writeall(STDOUT_FILENO, name, (long)strlen(name));
                cmd_writeall(STDOUT_FILENO, ":", 1);
            }
            if (opt_n) {
                k = snprintf(num, sizeof num, "%ld:", lineno);
                cmd_writeall(STDOUT_FILENO, num, k);
            }
            cmd_writeall(STDOUT_FILENO, line, (long)strlen(line));
            cmd_writeall(STDOUT_FILENO, "\n", 1);
        }
    }
    if (len == -2)
        return -1;
    if (opt_c) {
        if (name) {
            cmd_writeall(STDOUT_FILENO, name, (long)strlen(name));
            cmd_writeall(STDOUT_FILENO, ":", 1);
        }
        k = snprintf(num, sizeof num, "%ld\n", nmatch);
        cmd_writeall(STDOUT_FILENO, num, k);
    }
    return nmatch ? 0 : 1;
}

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    int c, nfiles, rc = 1, anyerr = 0;
    struct cmd_in in;

    port_init();
    opt_n = opt_v = opt_i = opt_c = 0;	/* reset for an in-process re-run */
    while ((c = xgetopt(argc, argv, "nvic")) != -1) {
        switch (c) {
        case 'n': opt_n = 1; break;
        case 'v': opt_v = 1; break;
        case 'i': opt_i = 1; break;
        case 'c': opt_c = 1; break;
        default:
            cmd_warn(prog, "usage: grep [-nvic] pattern [file...]", NULL);
            return 2;
        }
    }
    if (xoptind >= argc) {
        cmd_warn(prog, "usage: grep [-nvic] pattern [file...]", NULL);
        return 2;
    }
    pat = argv[xoptind++];

    nfiles = argc - xoptind;
    if (nfiles == 0) {
        cmd_in_init(&in, STDIN_FILENO);
        c = grep_stream(&in, NULL);
        return c < 0 ? 2 : c;
    }
    for (; xoptind < argc; xoptind++) {
        int fd = port_open_read(argv[xoptind]);
        int r;

        if (fd < 0) {
            cmd_warn(prog, "cannot open", argv[xoptind]);
            anyerr = 1;
            continue;
        }
        cmd_in_init(&in, fd);
        r = grep_stream(&in, nfiles > 1 ? argv[xoptind] : NULL);
        port_close(fd);
        if (r < 0)
            anyerr = 1;
        else if (r == 0)
            rc = 0;
    }
    return anyerr ? 2 : rc;
}
