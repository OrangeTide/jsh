/* ls.c : list the entries of each named directory, or the current directory
 * when given none. One name per line. -a includes the entries that begin with
 * a dot, which are otherwise hidden. -l gives a long listing (mode, link count,
 * size, modification time, name). Needs the directory-reading seam, so it is
 * built only where the platform sets PORT_HAVE_GLOB. */

#include "libcmd.h"
#include "xgetopt.h"
#include "portx.h"
#include "port.h"

static void
longline(const char *dir, const char *name)
{
    struct portx_stat st;
    char path[1024], mode[11], when[24], line[1200];
    int n;

    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (portx_stat(path, &st) < 0) {
        /* Fall back to the bare name if the entry cannot be examined. */
        cmd_writeall(STDOUT_FILENO, name, (long)strlen(name));
        cmd_writeall(STDOUT_FILENO, "\n", 1);
        return;
    }
    cmd_fmt_mode(st.type, st.mode, mode);
    cmd_fmt_time(st.mtime, when, sizeof when);
    n = snprintf(line, sizeof line, "%s %2ld %8ld %s %s\n",
                 mode, st.nlink, st.size, when, name);
    cmd_writeall(STDOUT_FILENO, line, n);
}

static int
list(const char *prog, const char *path, int all, int longfmt)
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
        if (longfmt)
            longline(path, name);
        else {
            cmd_writeall(STDOUT_FILENO, name, (long)strlen(name));
            cmd_writeall(STDOUT_FILENO, "\n", 1);
        }
    }
    port_closedir(d);
    return 0;
}

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    int c, all = 0, longfmt = 0, rc = 0;

    port_init();
    while ((c = xgetopt(argc, argv, "al")) != -1) {
        switch (c) {
        case 'a':
            all = 1;
            break;
        case 'l':
            longfmt = 1;
            break;
        default:
            cmd_warn(prog, "usage: ls [-al] [dir...]", NULL);
            return 2;
        }
    }
    if (xoptind >= argc)
        return list(prog, ".", all, longfmt);
    for (; xoptind < argc; xoptind++)
        rc |= list(prog, argv[xoptind], all, longfmt);
    return rc;
}
