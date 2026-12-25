/* cmp.c : compare two files byte by byte. With no difference it is silent and
 * exits 0; at the first difference it reports the byte and line and exits 1; a
 * file that ends while the other continues is reported too. A "-" names
 * standard input. Trouble opening a file exits 2. */

#include "libcmd.h"
#include "port.h"

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    struct cmd_in a, b;
    int fda = -1, fdb = -1, ca, cb, rc = 2;
    long byte = 0, line = 1;

    port_init();
    if (argc != 3) {
        cmd_warn(prog, "usage: cmp file1 file2", NULL);
        return 2;
    }
    if (strcmp(argv[1], "-") == 0)
        cmd_in_init(&a, STDIN_FILENO);
    else if ((fda = port_open_read(argv[1])) >= 0)
        cmd_in_init(&a, fda);
    else {
        cmd_warn(prog, "cannot open", argv[1]);
        return 2;
    }
    if (strcmp(argv[2], "-") == 0)
        cmd_in_init(&b, STDIN_FILENO);
    else if ((fdb = port_open_read(argv[2])) >= 0)
        cmd_in_init(&b, fdb);
    else {
        cmd_warn(prog, "cannot open", argv[2]);
        if (fda >= 0)
            port_close(fda);
        return 2;
    }

    for (;;) {
        ca = cmd_getc(&a);
        cb = cmd_getc(&b);
        if (ca == -2 || cb == -2) {
            cmd_warn(prog, "read error", NULL);
            rc = 2;
            break;
        }
        if (ca < 0 && cb < 0) {         /* both ended together: identical */
            rc = 0;
            break;
        }
        if (ca < 0) {
            cmd_warn(prog, "EOF on", argv[1]);
            rc = 1;
            break;
        }
        if (cb < 0) {
            cmd_warn(prog, "EOF on", argv[2]);
            rc = 1;
            break;
        }
        byte++;
        if (ca != cb) {
            char msg[256];
            int n = snprintf(msg, sizeof msg,
                             "%s %s differ: byte %ld, line %ld\n",
                             argv[1], argv[2], byte, line);
            cmd_writeall(STDOUT_FILENO, msg, n);
            rc = 1;
            break;
        }
        if (ca == '\n')
            line++;
    }

    if (fda >= 0)
        port_close(fda);
    if (fdb >= 0)
        port_close(fdb);
    return rc;
}
