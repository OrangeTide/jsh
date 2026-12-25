/* ln.c : link a name to a target. By default a hard link; -s makes a symbolic
 * link. This simple form takes one target and one link name. Built only where
 * the platform has links (POSIX, WASI). */

#include "libcmd.h"
#include "xgetopt.h"
#include "portx.h"
#include "port.h"

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    int c, sflag = 0;

    port_init();
    while ((c = xgetopt(argc, argv, "s")) != -1) {
        switch (c) {
        case 's': sflag = 1; break;
        default:
            cmd_warn(prog, "usage: ln [-s] target linkname", NULL);
            return 2;
        }
    }
    if (argc - xoptind != 2) {
        cmd_warn(prog, "usage: ln [-s] target linkname", NULL);
        return 2;
    }
    if (sflag) {
        if (portx_symlink(argv[xoptind], argv[xoptind + 1]) < 0) {
            cmd_warn(prog, "cannot symlink", argv[xoptind + 1]);
            return 1;
        }
    } else if (portx_link(argv[xoptind], argv[xoptind + 1]) < 0) {
        cmd_warn(prog, "cannot link", argv[xoptind + 1]);
        return 1;
    }
    return 0;
}
