/* chmod.c : set the permission bits of each file to an octal mode. Built only
 * where the platform has a permission model (POSIX). */

#include "libcmd.h"
#include "portx.h"
#include "port.h"

#include <stdlib.h>     /* strtol */

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    unsigned mode;
    char *end;
    int i, rc = 0;

    port_init();
    if (argc < 3) {
        cmd_warn(prog, "usage: chmod octal-mode file...", NULL);
        return 2;
    }
    mode = (unsigned)strtol(argv[1], &end, 8);
    if (end == argv[1] || *end != '\0') {
        cmd_warn(prog, "bad mode", argv[1]);
        return 2;
    }
    for (i = 2; i < argc; i++)
        if (portx_chmod(argv[i], mode) < 0) {
            cmd_warn(prog, "cannot change mode", argv[i]);
            rc = 1;
        }
    return rc;
}
