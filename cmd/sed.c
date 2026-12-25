/* sed.c : a minimal stream editor. It supports one substitution command,
 *   s<d>find<d>replace<d>[g]
 * where <d> is any delimiter (usually '/'), find is a fixed string (not a
 * regular expression), and a trailing 'g' replaces every match on a line rather
 * than only the first. With no file, read standard input. A line longer than
 * the fixed buffer is truncated, as in cut.
 *
 * Example: sed s/foo/bar/g   ls | sed s:/::g */

#include "libcmd.h"
#include "port.h"

#define SED_LINE 8192

static char *find, *repl;
static int global;

/* Write line with each (or the first) occurrence of find replaced by repl. */
static void
subst(const char *line)
{
    long flen = (long)strlen(find);
    const char *p = line;

    if (flen == 0) {                /* empty pattern: pass through unchanged */
        cmd_writeall(STDOUT_FILENO, line, (long)strlen(line));
        cmd_writeall(STDOUT_FILENO, "\n", 1);
        return;
    }
    for (;;) {
        const char *hit = strstr(p, find);

        if (!hit) {
            cmd_writeall(STDOUT_FILENO, p, (long)strlen(p));
            break;
        }
        cmd_writeall(STDOUT_FILENO, p, (long)(hit - p));
        cmd_writeall(STDOUT_FILENO, repl, (long)strlen(repl));
        p = hit + flen;
        if (!global) {
            cmd_writeall(STDOUT_FILENO, p, (long)strlen(p));
            break;
        }
    }
    cmd_writeall(STDOUT_FILENO, "\n", 1);
}

static int
run(struct cmd_in *in)
{
    char line[SED_LINE];
    int len;

    while ((len = cmd_getline(in, line, SED_LINE)) >= 0)
        subst(line);
    return len == -2 ? -1 : 0;
}

/* Parse "s<d>find<d>replace<d>[g]" in place, pointing find and repl into it. */
static int
parse(const char *prog, char *script)
{
    char d, *p;

    if (script[0] != 's') {
        cmd_warn(prog, "only the s/// command is supported", NULL);
        return -1;
    }
    d = script[1];
    if (d == '\0') {
        cmd_warn(prog, "malformed s command", NULL);
        return -1;
    }
    find = script + 2;
    p = strchr(find, d);
    if (!p) {
        cmd_warn(prog, "unterminated s command", NULL);
        return -1;
    }
    *p = '\0';
    repl = p + 1;
    p = strchr(repl, d);
    if (!p) {
        cmd_warn(prog, "unterminated s command", NULL);
        return -1;
    }
    *p = '\0';
    for (p++; *p; p++)
        if (*p == 'g')
            global = 1;
    return 0;
}

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    int i = 1, nfiles, rc = 0;
    struct cmd_in in;

    port_init();
    find = repl = NULL; global = 0;	/* reset for an in-process re-run */
    if (i >= argc) {
        cmd_warn(prog, "usage: sed s/find/replace/[g] [file...]", NULL);
        return 2;
    }
    if (parse(prog, argv[i++]) < 0)
        return 2;

    nfiles = argc - i;
    if (nfiles == 0) {
        cmd_in_init(&in, STDIN_FILENO);
        return run(&in) < 0 ? 1 : 0;
    }
    for (; i < argc; i++) {
        int fd = port_open_read(argv[i]);

        if (fd < 0) {
            cmd_warn(prog, "cannot open", argv[i]);
            rc = 1;
            continue;
        }
        cmd_in_init(&in, fd);
        if (run(&in) < 0)
            rc = 1;
        port_close(fd);
    }
    return rc;
}
