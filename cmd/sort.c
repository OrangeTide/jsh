/* sort.c : sort all input lines together and write them out. -r reverses the
 * result, -n compares as leading integers, -u drops adjacent equal lines after
 * sorting, -f folds case for the comparison. With no file, read standard input.
 * A line longer than the fixed read buffer is truncated, as in cut; the lines
 * themselves are held in memory, so this is the one utility with unbounded
 * (heap) use rather than a fixed working set. */

#include "libcmd.h"
#include "xgetopt.h"
#include "port.h"

#include <stdlib.h>     /* malloc, realloc, free, qsort, strtol */

#define SORT_LINE 8192

static int opt_r, opt_n, opt_u, opt_f;

static char **lines;
static long nlines, caplines;

static int
fold(int c)
{
    return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;
}

static int
foldcmp(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        int ca = fold((unsigned char)*a), cb = fold((unsigned char)*b);

        if (ca != cb)
            return ca - cb;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static int
cmp(const void *pa, const void *pb)
{
    const char *a = *(const char *const *)pa;
    const char *b = *(const char *const *)pb;
    int r;

    if (opt_n) {
        long la = strtol(a, NULL, 10), lb = strtol(b, NULL, 10);

        r = la < lb ? -1 : (la > lb ? 1 : 0);
        if (r == 0)
            r = strcmp(a, b);
    } else if (opt_f) {
        r = foldcmp(a, b);
    } else {
        r = strcmp(a, b);
    }
    return opt_r ? -r : r;
}

static int
addline(const char *s, int len)
{
    char *dup;

    if (nlines == caplines) {
        long cap = caplines ? caplines * 2 : 64;
        char **p = realloc(lines, (size_t)cap * sizeof *lines);

        if (p == NULL)
            return -1;
        lines = p;
        caplines = cap;
    }
    dup = malloc((size_t)len + 1);
    if (dup == NULL)
        return -1;
    memcpy(dup, s, (size_t)len);
    dup[len] = '\0';
    lines[nlines++] = dup;
    return 0;
}

static int
slurp(struct cmd_in *in)
{
    char line[SORT_LINE];
    int len;

    while ((len = cmd_getline(in, line, SORT_LINE)) >= 0)
        if (addline(line, len) < 0)
            return -1;
    return len == -2 ? -1 : 0;
}

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    struct cmd_in in;
    int c, rc = 0;
    long j;

    port_init();
    opt_r = opt_n = opt_u = opt_f = 0;	/* reset for an in-process re-run */
    while ((c = xgetopt(argc, argv, "rnuf")) != -1) {
        switch (c) {
        case 'r': opt_r = 1; break;
        case 'n': opt_n = 1; break;
        case 'u': opt_u = 1; break;
        case 'f': opt_f = 1; break;
        default:
            cmd_warn(prog, "usage: sort [-rnuf] [file...]", NULL);
            return 2;
        }
    }
    if (xoptind >= argc) {
        cmd_in_init(&in, STDIN_FILENO);
        if (slurp(&in) < 0)
            rc = 1;
    } else {
        for (; xoptind < argc; xoptind++) {
            int fd = port_open_read(argv[xoptind]);

            if (fd < 0) {
                cmd_warn(prog, "cannot open", argv[xoptind]);
                rc = 1;
                continue;
            }
            cmd_in_init(&in, fd);
            if (slurp(&in) < 0)
                rc = 1;
            port_close(fd);
        }
    }

    qsort(lines, (size_t)nlines, sizeof *lines, cmp);
    for (j = 0; j < nlines; j++) {
        if (opt_u && j > 0 && cmp(&lines[j], &lines[j - 1]) == 0)
            continue;
        cmd_writeall(STDOUT_FILENO, lines[j], (long)strlen(lines[j]));
        cmd_writeall(STDOUT_FILENO, "\n", 1);
    }
    for (j = 0; j < nlines; j++)
        free(lines[j]);
    free(lines);
    lines = NULL; nlines = caplines = 0;	/* leave no state for a re-run */
    return rc;
}
