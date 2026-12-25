/* mknod.c : make a fifo or device node. "mknod name p" makes a fifo; "mknod
 * name c major minor" and "mknod name b major minor" make a character or block
 * device (which needs privilege). Built only on POSIX. */

#include "libcmd.h"
#include "portx.h"
#include "port.h"

#include <stdlib.h>     /* strtol */

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    int type, major = 0, minor = 0;

    port_init();
    if (argc < 3) {
        cmd_warn(prog, "usage: mknod name p | name {b|c} major minor", NULL);
        return 2;
    }
    switch (argv[2][0]) {
    case 'p': type = PORTX_T_FIFO; break;
    case 'c': type = PORTX_T_CHR;  break;
    case 'b': type = PORTX_T_BLK;  break;
    default:
        cmd_warn(prog, "type must be p, c or b", argv[2]);
        return 2;
    }
    if (argv[2][1] != '\0') {
        cmd_warn(prog, "type must be p, c or b", argv[2]);
        return 2;
    }
    if (type == PORTX_T_FIFO) {
        if (argc != 3) {
            cmd_warn(prog, "a fifo takes no major or minor", NULL);
            return 2;
        }
    } else {
        if (argc != 5) {
            cmd_warn(prog, "a device needs major and minor", NULL);
            return 2;
        }
        major = (int)strtol(argv[3], NULL, 10);
        minor = (int)strtol(argv[4], NULL, 10);
    }
    if (portx_mknod(argv[1], type, major, minor) < 0) {
        cmd_warn(prog, "cannot create node", argv[1]);
        return 1;
    }
    return 0;
}
