/* cut.c : select parts of each line. -f LIST with -d DELIM picks fields split
 * on the delimiter (a tab by default); -c LIST picks character positions. LIST
 * is a comma-separated set of numbers and ranges, counting from 1: "1,3",
 * "2-4", "3-" (to the end of the line). With no file, read standard input.
 *
 * The field and range logic is lifted from the expiscor cut; the I/O is redone
 * on the jsh seam, reading each line into a fixed buffer rather than stdio. */

#include "libcmd.h"
#include "xgetopt.h"
#include "port.h"

#define CUT_LINE 8192

enum { MODE_NONE, MODE_FIELD, MODE_CHAR };

static int mode;
static char delim = '\t';

/* A selected set of 1-based positions, as a list of [lo,hi] ranges. hi == 0
 * means "to the end". */
#define MAXRANGE 32
static struct { long lo, hi; } ranges[MAXRANGE];
static int nranges;

static int
selected(long pos)
{
    int i;

    for (i = 0; i < nranges; i++)
        if (pos >= ranges[i].lo && (ranges[i].hi == 0 || pos <= ranges[i].hi))
            return 1;
    return 0;
}

static int
parselist(const char *s)
{
    while (*s) {
        long lo, hi;
        char *end;

        if (nranges >= MAXRANGE)
            return -1;
        lo = strtol(s, &end, 10);
        if (end == s && *s != '-')
            return -1;
        if (end == s)
            lo = 1;                 /* "-N" means from the start */
        s = end;
        hi = lo;
        if (*s == '-') {
            s++;
            if (*s >= '0' && *s <= '9') {
                hi = strtol(s, &end, 10);
                s = end;
            } else {
                hi = 0;             /* "N-" means to the end */
            }
        }
        ranges[nranges].lo = lo;
        ranges[nranges].hi = hi;
        nranges++;
        if (*s == ',')
            s++;
        else if (*s)
            return -1;
    }
    return 0;
}

static void
cut_chars(const char *line)
{
    char out[CUT_LINE];
    long pos = 1;
    int oi = 0;

    for (; *line; line++, pos++)
        if (selected(pos) && oi < CUT_LINE - 1)
            out[oi++] = *line;
    out[oi++] = '\n';
    cmd_writeall(STDOUT_FILENO, out, oi);
}

static void
cut_fields(char *line)
{
    char out[CUT_LINE];
    char *p = line, *start = line;
    long field = 1;
    int oi = 0, first = 1;

    /* A line with no delimiter is passed through whole, as cut does. */
    if (strchr(line, delim) == NULL) {
        cmd_writeall(STDOUT_FILENO, line, (long)strlen(line));
        cmd_writeall(STDOUT_FILENO, "\n", 1);
        return;
    }
    for (;;) {
        if (*p == delim || *p == '\0') {
            int end = (*p == '\0');

            *p = '\0';
            if (selected(field)) {
                if (!first && oi < CUT_LINE - 1)
                    out[oi++] = delim;
                while (*start && oi < CUT_LINE - 1)
                    out[oi++] = *start++;
                first = 0;
            }
            field++;
            start = p + 1;
            if (end)
                break;
        }
        p++;
    }
    out[oi++] = '\n';
    cmd_writeall(STDOUT_FILENO, out, oi);
}

static int
cut_stream(struct cmd_in *in)
{
    char line[CUT_LINE];
    int len;

    while ((len = cmd_getline(in, line, CUT_LINE)) >= 0) {
        if (mode == MODE_CHAR)
            cut_chars(line);
        else
            cut_fields(line);
    }
    return len == -2 ? -1 : 0;
}

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    int c, rc = 0, files;
    struct cmd_in in;

    port_init();
    mode = 0; delim = '\t'; nranges = 0;	/* reset for an in-process re-run */
    while ((c = xgetopt(argc, argv, "c:d:f:")) != -1) {
        switch (c) {
        case 'd':
            delim = xoptarg[0];
            break;
        case 'f':
        case 'c':
            mode = c == 'f' ? MODE_FIELD : MODE_CHAR;
            if (parselist(xoptarg) < 0) {
                cmd_warn(prog, "bad list", xoptarg);
                return 2;
            }
            break;
        default:
            cmd_warn(prog, "usage: cut -f list [-d delim] | -c list [file...]",
                     NULL);
            return 2;
        }
    }
    if (mode == MODE_NONE) {
        cmd_warn(prog, "usage: cut -f list [-d delim] | -c list [file...]",
                 NULL);
        return 2;
    }

    files = argc - xoptind;
    if (files == 0) {
        cmd_in_init(&in, STDIN_FILENO);
        return cut_stream(&in) < 0 ? 1 : 0;
    }
    for (; xoptind < argc; xoptind++) {
        int fd = port_open_read(argv[xoptind]);

        if (fd < 0) {
            cmd_warn(prog, "cannot open", argv[xoptind]);
            rc = 1;
            continue;
        }
        cmd_in_init(&in, fd);
        if (cut_stream(&in) < 0)
            rc = 1;
        port_close(fd);
    }
    return rc;
}
