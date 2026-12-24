/* head.c : print the first lines of each file, or of standard input when given
 * none. -n N sets how many lines (10 by default). With more than one file each
 * is preceded by a "==> name <==" header. */

#include "libcmd.h"
#include "xgetopt.h"
#include "port.h"

static int
head_stream(struct cmd_in *in, long n)
{
    long lines = 0;
    int c;
    char ch;

    while (lines < n && (c = cmd_getc(in)) >= 0) {
        ch = (char)c;
        if (cmd_writeall(STDOUT_FILENO, &ch, 1) < 0)
            return -1;
        if (c == '\n')
            lines++;
    }
    return 0;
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
            cmd_warn(prog, "usage: head [-n lines] [file...]", NULL);
            return 2;
        }
    }

    files = argc - xoptind;
    if (files == 0) {
        cmd_in_init(&in, STDIN_FILENO);
        return head_stream(&in, n) < 0 ? 1 : 0;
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
        if (head_stream(&in, n) < 0)
            rc = 1;
        port_close(fd);
    }
    return rc;
}
