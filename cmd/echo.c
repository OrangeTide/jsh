/* echo.c : write the arguments to standard output, separated by spaces.
 * A leading -n drops the trailing newline. */

#include "libcmd.h"
#include "port.h"

int
main(int argc, char **argv)
{
    int i = 1, nflag = 0;

    port_init();
    if (i < argc && strcmp(argv[i], "-n") == 0) {
        nflag = 1;
        i++;
    }
    for (; i < argc; i++) {
        cmd_writeall(STDOUT_FILENO, argv[i], (long)strlen(argv[i]));
        if (i + 1 < argc)
            cmd_writeall(STDOUT_FILENO, " ", 1);
    }
    if (!nflag)
        cmd_writeall(STDOUT_FILENO, "\n", 1);
    return 0;
}
