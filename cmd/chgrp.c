/* chgrp.c : set the group of each file to a numeric group id. Names are not
 * resolved; pass a number. Built only where the platform has ownership
 * (POSIX). */

#include "libcmd.h"
#include "portx.h"
#include "port.h"

#include <stdlib.h>     /* strtol */

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    long gid;
    char *end;
    int i, rc = 0;

    port_init();
    if (argc < 3) {
        cmd_warn(prog, "usage: chgrp gid file...", NULL);
        return 2;
    }
    gid = strtol(argv[1], &end, 10);
    if (end == argv[1] || *end != '\0' || gid < 0) {
        cmd_warn(prog, "bad gid", argv[1]);
        return 2;
    }
    for (i = 2; i < argc; i++)
        if (portx_chown(argv[i], -1, gid) < 0) {
            cmd_warn(prog, "cannot change group", argv[i]);
            rc = 1;
        }
    return rc;
}
