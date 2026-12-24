/* cat.c : copy each named file to standard output, or standard input when
 * given no file. A "-" operand names standard input. */

#include "libcmd.h"
#include "port.h"

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    int i, rc = 0;

    port_init();
    if (argc < 2)
        return cmd_copy(STDIN_FILENO, STDOUT_FILENO) < 0 ? 1 : 0;
    for (i = 1; i < argc; i++) {
        int fd;

        if (strcmp(argv[i], "-") == 0) {
            if (cmd_copy(STDIN_FILENO, STDOUT_FILENO) < 0)
                rc = 1;
            continue;
        }
        fd = port_open_read(argv[i]);
        if (fd < 0) {
            cmd_warn(prog, "cannot open", argv[i]);
            rc = 1;
            continue;
        }
        if (cmd_copy(fd, STDOUT_FILENO) < 0)
            rc = 1;
        port_close(fd);
    }
    return rc;
}
