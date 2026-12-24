/* stat.c : report each file's type, permissions, size and modification time.
 * A final symbolic link is reported as itself, not followed. */

#include "libcmd.h"
#include "portx.h"
#include "port.h"

static const char *
typeword(int type)
{
    switch (type) {
    case PORTX_T_REG:  return "regular file";
    case PORTX_T_DIR:  return "directory";
    case PORTX_T_LNK:  return "symbolic link";
    case PORTX_T_CHR:  return "character device";
    case PORTX_T_BLK:  return "block device";
    case PORTX_T_FIFO: return "fifo";
    case PORTX_T_SOCK: return "socket";
    default:           return "unknown";
    }
}

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    int i, rc = 0;

    port_init();
    if (argc < 2) {
        cmd_warn(prog, "usage: stat file...", NULL);
        return 2;
    }
    for (i = 1; i < argc; i++) {
        struct portx_stat st;
        char mode[11], when[24], line[320];
        int n;

        if (portx_stat(argv[i], &st) < 0) {
            cmd_warn(prog, "cannot stat", argv[i]);
            rc = 1;
            continue;
        }
        cmd_fmt_mode(st.type, st.mode, mode);
        cmd_fmt_time(st.mtime, when, sizeof when);
        n = snprintf(line, sizeof line,
                     "%s: %s, %ld bytes, mode %s (%03o), modified %s\n",
                     argv[i], typeword(st.type), st.size, mode, st.mode, when);
        cmd_writeall(STDOUT_FILENO, line, n);
    }
    return rc;
}
