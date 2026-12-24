/* sleep.c : pause for the given whole number of seconds. */

#include "libcmd.h"
#include "portx.h"
#include "port.h"

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    char *end;
    long secs;

    port_init();
    if (argc != 2) {
        cmd_warn(prog, "usage: sleep seconds", NULL);
        return 2;
    }
    secs = strtol(argv[1], &end, 10);
    if (end == argv[1] || *end != '\0' || secs < 0) {
        cmd_warn(prog, "bad number", argv[1]);
        return 2;
    }
    portx_sleep((unsigned)secs);
    return 0;
}
