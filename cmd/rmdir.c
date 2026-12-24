/* rmdir.c : remove each named directory, which must be empty. */

#include "libcmd.h"
#include "portx.h"
#include "port.h"

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    int i, rc = 0;

    port_init();
    if (argc < 2) {
        cmd_warn(prog, "usage: rmdir dir...", NULL);
        return 2;
    }
    for (i = 1; i < argc; i++)
        if (portx_rmdir(argv[i]) < 0) {
            cmd_warn(prog, "cannot remove", argv[i]);
            rc = 1;
        }
    return rc;
}
