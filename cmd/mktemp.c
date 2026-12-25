/* mktemp.c : make a uniquely named file and print its path. It uses the shell's
 * own temp-name seam, so the name follows the platform's convention; the file is
 * created (empty) so the name is reserved, the way a script expects from
 * f=$(mktemp). There are no options. */

#include "libcmd.h"
#include "port.h"

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    char path[JSH_TMPMAX];
    int fd;

    (void)argc;
    port_init();
    if (port_tmpname(path, (int)sizeof path) == NULL) {
        cmd_warn(prog, "cannot make a name", NULL);
        return 1;
    }
    fd = port_open_write(path, 0);
    if (fd < 0) {
        cmd_warn(prog, "cannot create", path);
        return 1;
    }
    port_close(fd);
    cmd_writeall(STDOUT_FILENO, path, (long)strlen(path));
    cmd_writeall(STDOUT_FILENO, "\n", 1);
    return 0;
}
