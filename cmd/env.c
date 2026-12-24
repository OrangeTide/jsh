/* env.c : print the environment, one NAME=VALUE entry per line. */

#include "libcmd.h"
#include "port.h"

int
main(int argc, char **argv)
{
    char **e;
    int i;

    port_init();
    (void)argc;
    (void)argv;
    e = port_environ();
    if (e == NULL)
        return 0;
    for (i = 0; e[i] != NULL; i++) {
        cmd_writeall(STDOUT_FILENO, e[i], (long)strlen(e[i]));
        cmd_writeall(STDOUT_FILENO, "\n", 1);
    }
    return 0;
}
