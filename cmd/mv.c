/* mv.c : rename a source to a destination. This simple form takes one source
 * and one destination and does not move into a directory or take many sources. */

#include "libcmd.h"
#include "portx.h"
#include "port.h"

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);

    port_init();
    if (argc != 3) {
        cmd_warn(prog, "usage: mv src dst", NULL);
        return 2;
    }
    if (portx_rename(argv[1], argv[2]) < 0) {
        cmd_warn(prog, "cannot rename", argv[1]);
        return 1;
    }
    return 0;
}
