/* rm.c : remove each named file. -f suppresses the error on a file that does
 * not exist. */

#include "libcmd.h"
#include "xgetopt.h"
#include "port.h"

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    int c, force = 0, rc = 0;

    port_init();
    while ((c = xgetopt(argc, argv, "f")) != -1) {
        switch (c) {
        case 'f':
            force = 1;
            break;
        default:
            cmd_warn(prog, "usage: rm [-f] file...", NULL);
            return 2;
        }
    }
    for (; xoptind < argc; xoptind++)
        if (port_remove(argv[xoptind]) < 0 && !force) {
            cmd_warn(prog, "cannot remove", argv[xoptind]);
            rc = 1;
        }
    return rc;
}
