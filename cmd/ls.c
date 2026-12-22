/* ls.c : list the entries of each named directory, or the current directory
 * when given none. One name per line. -a includes the entries that begin with
 * a dot, which are otherwise hidden. Needs the directory-reading seam, so it is
 * built only where the platform sets PORT_HAVE_GLOB. */

#include "libcmd.h"
#include "xgetopt.h"
#include "port.h"

static int
list(const char *prog, const char *path, int all)
{
    port_dir *d = port_opendir(path);
    const char *name;

    if (d == NULL) {
        cmd_warn(prog, "cannot open", path);
        return 1;
    }
    while ((name = port_readdir(d)) != NULL) {
        if (!all && name[0] == '.')
            continue;
        cmd_writeall(STDOUT_FILENO, name, (long)strlen(name));
        cmd_writeall(STDOUT_FILENO, "\n", 1);
    }
    port_closedir(d);
    return 0;
}

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    int c, all = 0, rc = 0;

    while ((c = xgetopt(argc, argv, "a")) != -1) {
        switch (c) {
        case 'a':
            all = 1;
            break;
        default:
            cmd_warn(prog, "usage: ls [-a] [dir...]", NULL);
            return 2;
        }
    }
    if (xoptind >= argc)
        return list(prog, ".", all);
    for (; xoptind < argc; xoptind++)
        rc |= list(prog, argv[xoptind], all);
    return rc;
}
