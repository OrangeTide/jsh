/* pwd.c : print the current working directory. */

#include "libcmd.h"
#include "port.h"

int
main(int argc, char **argv)
{
    char buf[1024];

    port_init();
    (void)argc;
    if (port_getcwd(buf, (int)sizeof buf) == NULL) {
        cmd_warn(cmd_basename(argv[0]), "cannot determine directory", NULL);
        return 1;
    }
    cmd_writeall(STDOUT_FILENO, buf, (long)strlen(buf));
    cmd_writeall(STDOUT_FILENO, "\n", 1);
    return 0;
}
