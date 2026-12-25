/* tee.c : copy standard input to standard output and to each named file. -a
 * appends to the files rather than truncating them. */

#include "libcmd.h"
#include "xgetopt.h"
#include "port.h"

#define TEE_MAX 16

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    int fds[TEE_MAX], nf = 0, append = 0, c, i, rc = 0;
    char buf[4096];
    long n;

    port_init();
    while ((c = xgetopt(argc, argv, "a")) != -1) {
        switch (c) {
        case 'a': append = 1; break;
        default:
            cmd_warn(prog, "usage: tee [-a] [file...]", NULL);
            return 2;
        }
    }
    for (; xoptind < argc; xoptind++) {
        int fd;

        if (nf == TEE_MAX) {
            cmd_warn(prog, "too many files", argv[xoptind]);
            rc = 1;
            break;
        }
        fd = port_open_write(argv[xoptind], append);
        if (fd < 0) {
            cmd_warn(prog, "cannot open", argv[xoptind]);
            rc = 1;
            continue;
        }
        fds[nf++] = fd;
    }

    while ((n = port_read(STDIN_FILENO, buf, (long)sizeof buf)) > 0) {
        cmd_writeall(STDOUT_FILENO, buf, n);
        for (i = 0; i < nf; i++)
            cmd_writeall(fds[i], buf, n);
    }
    for (i = 0; i < nf; i++)
        port_close(fds[i]);
    return n < 0 ? 1 : rc;
}
