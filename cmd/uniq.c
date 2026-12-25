/* uniq.c : drop adjacent repeated lines, reading a file or standard input. -c
 * prefixes each line with its repeat count, -d prints only lines that repeated,
 * -u prints only lines that did not. A line longer than the fixed buffer is
 * truncated, as in cut. */

#include "libcmd.h"
#include "xgetopt.h"
#include "port.h"

#define UNIQ_LINE 8192

static int opt_c, opt_d, opt_u;

static void
emit(const char *line, long count)
{
    char num[16];
    int n;

    if (opt_d && count < 2)
        return;
    if (opt_u && count > 1)
        return;
    if (opt_c) {
        n = snprintf(num, sizeof num, "%7ld ", count);
        cmd_writeall(STDOUT_FILENO, num, n);
    }
    cmd_writeall(STDOUT_FILENO, line, (long)strlen(line));
    cmd_writeall(STDOUT_FILENO, "\n", 1);
}

static int
run(struct cmd_in *in)
{
    char prev[UNIQ_LINE], cur[UNIQ_LINE];
    long count = 0;
    int have = 0, len;

    while ((len = cmd_getline(in, cur, UNIQ_LINE)) >= 0) {
        if (have && strcmp(cur, prev) == 0) {
            count++;
        } else {
            if (have)
                emit(prev, count);
            strcpy(prev, cur);
            count = 1;
            have = 1;
        }
    }
    if (have)
        emit(prev, count);
    return len == -2 ? -1 : 0;
}

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    struct cmd_in in;
    int c, rc = 0;

    port_init();
    opt_c = opt_d = opt_u = 0;	/* reset for an in-process re-run */
    while ((c = xgetopt(argc, argv, "cdu")) != -1) {
        switch (c) {
        case 'c': opt_c = 1; break;
        case 'd': opt_d = 1; break;
        case 'u': opt_u = 1; break;
        default:
            cmd_warn(prog, "usage: uniq [-cdu] [file]", NULL);
            return 2;
        }
    }
    if (xoptind >= argc) {
        cmd_in_init(&in, STDIN_FILENO);
        return run(&in) < 0 ? 1 : 0;
    }
    {
        int fd = port_open_read(argv[xoptind]);

        if (fd < 0) {
            cmd_warn(prog, "cannot open", argv[xoptind]);
            return 1;
        }
        cmd_in_init(&in, fd);
        if (run(&in) < 0)
            rc = 1;
        port_close(fd);
    }
    return rc;
}
