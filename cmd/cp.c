/* cp.c : copy a source file to a destination. This simple form takes one
 * source and one destination file; it does not copy into a directory or
 * preserve the source's mode and times. */

#include "libcmd.h"
#include "port.h"

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    int in, out, rc = 0;

    port_init();
    if (argc != 3) {
        cmd_warn(prog, "usage: cp src dst", NULL);
        return 2;
    }
    in = port_open_read(argv[1]);
    if (in < 0) {
        cmd_warn(prog, "cannot open", argv[1]);
        return 1;
    }
    out = port_open_write(argv[2], 0);
    if (out < 0) {
        cmd_warn(prog, "cannot create", argv[2]);
        port_close(in);
        return 1;
    }
    if (cmd_copy(in, out) < 0) {
        cmd_warn(prog, "copy failed", argv[1]);
        rc = 1;
    }
    port_close(in);
    port_close(out);
    return rc;
}
