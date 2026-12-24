/* tail.c : print the last lines of each file, or of standard input when given
 * none. -n N sets how many lines (10 by default). The input is read through a
 * fixed window, so with more input than the window holds, tail prints the last
 * N lines that fall within the final TAIL_WINDOW bytes. */

#include "libcmd.h"
#include "xgetopt.h"
#include "port.h"

#define TAIL_WINDOW 65536

static char win[TAIL_WINDOW];

static int
tail_stream(struct cmd_in *in, long n)
{
    int len = 0, dropped = 0, start = 0, c, i, found = 0;
    long seen = 0;

    while ((c = cmd_getc(in)) >= 0) {
        if (len == TAIL_WINDOW) {
            /* Drop the oldest half to keep a bounded suffix of the input. */
            memmove(win, win + TAIL_WINDOW / 2, TAIL_WINDOW / 2);
            len = TAIL_WINDOW / 2;
            dropped = 1;
        }
        win[len++] = (char)c;
    }
    if (c == -2)
        return -1;

    /* Walk back from the end to the start of the last n lines. A trailing
     * newline terminates the final line, so step over it before counting. */
    i = len - 1;
    if (i >= 0 && win[i] == '\n')
        i--;
    for (; i >= 0; i--)
        if (win[i] == '\n' && ++seen == n) {
            start = i + 1;
            found = 1;
            break;
        }
    /* Fewer than n lines survive in the window: if we had to drop input, the
     * first retained line may be a fragment, so skip to the next newline. */
    if (!found && dropped) {
        for (i = 0; i < len; i++)
            if (win[i] == '\n') {
                start = i + 1;
                break;
            }
    }
    return cmd_writeall(STDOUT_FILENO, win + start, len - start);
}

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    long n = 10;
    int c, rc = 0, files, first = 1;
    struct cmd_in in;

    port_init();
    while ((c = xgetopt(argc, argv, "n:")) != -1) {
        switch (c) {
        case 'n':
            n = strtol(xoptarg, NULL, 10);
            if (n < 0)
                n = 0;
            break;
        default:
            cmd_warn(prog, "usage: tail [-n lines] [file...]", NULL);
            return 2;
        }
    }

    files = argc - xoptind;
    if (files == 0) {
        cmd_in_init(&in, STDIN_FILENO);
        return tail_stream(&in, n) < 0 ? 1 : 0;
    }
    for (; xoptind < argc; xoptind++) {
        int fd = port_open_read(argv[xoptind]);

        if (fd < 0) {
            cmd_warn(prog, "cannot open", argv[xoptind]);
            rc = 1;
            continue;
        }
        if (files > 1) {
            if (!first)
                cmd_writeall(STDOUT_FILENO, "\n", 1);
            cmd_writeall(STDOUT_FILENO, "==> ", 4);
            cmd_writeall(STDOUT_FILENO, argv[xoptind],
                         (long)strlen(argv[xoptind]));
            cmd_writeall(STDOUT_FILENO, " <==\n", 5);
            first = 0;
        }
        cmd_in_init(&in, fd);
        if (tail_stream(&in, n) < 0)
            rc = 1;
        port_close(fd);
    }
    return rc;
}
