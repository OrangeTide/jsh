/* box.c : a multi-call front end that bundles the utilities into one program,
 * dispatching on the name it is invoked as (argv[0]), the way busybox does. It
 * exists for the WASI web demo, where thirty separate .wasm modules (each with
 * its own copy of libc and the plat seam) would be some eight megabytes, while
 * one module that carries the shared code once is under a megabyte. The page's
 * /bin runs this with argv[0] set to the command name.
 *
 * Each utility keeps its own main in its own file; the build compiles each with
 * -Dmain=<name>_main so the names do not collide, and this file calls them. The
 * sources are not edited. sleep is left out on purpose: it would block the
 * demo's single thread and freeze the page. */

#include "libcmd.h"

#include <string.h>

int echo_main(int, char **);
int cat_main(int, char **);
int pwd_main(int, char **);
int env_main(int, char **);
int true_main(void);
int false_main(void);
int ls_main(int, char **);
int rm_main(int, char **);
int mkdir_main(int, char **);
int mv_main(int, char **);
int cp_main(int, char **);
int rmdir_main(int, char **);
int wc_main(int, char **);
int head_main(int, char **);
int tail_main(int, char **);
int cut_main(int, char **);
int stat_main(int, char **);
int touch_main(int, char **);
int ln_main(int, char **);
int tr_main(int, char **);
int grep_main(int, char **);
int sed_main(int, char **);
int hexdump_main(int, char **);
int tee_main(int, char **);
int cmp_main(int, char **);
int uniq_main(int, char **);
int seq_main(int, char **);
int sort_main(int, char **);
int mktemp_main(int, char **);

/* true and false take no arguments, so they get a thin wrapper to share the
 * one function-pointer type the table uses. */
static int
true_w(int argc, char **argv)
{
    (void)argc; (void)argv;
    return true_main();
}

static int
false_w(int argc, char **argv)
{
    (void)argc; (void)argv;
    return false_main();
}

static const struct {
    const char *name;
    int (*fn)(int, char **);
} applets[] = {
    { "echo", echo_main }, { "cat", cat_main }, { "pwd", pwd_main },
    { "env", env_main }, { "true", true_w }, { "false", false_w },
    { "ls", ls_main }, { "rm", rm_main }, { "mkdir", mkdir_main },
    { "mv", mv_main }, { "cp", cp_main }, { "rmdir", rmdir_main },
    { "wc", wc_main }, { "head", head_main }, { "tail", tail_main },
    { "cut", cut_main }, { "stat", stat_main }, { "touch", touch_main },
    { "ln", ln_main }, { "tr", tr_main }, { "grep", grep_main },
    { "sed", sed_main }, { "hexdump", hexdump_main }, { "tee", tee_main },
    { "cmp", cmp_main }, { "uniq", uniq_main }, { "seq", seq_main },
    { "sort", sort_main }, { "mktemp", mktemp_main },
};

static int (*
lookup(const char *name))(int, char **)
{
    unsigned i;

    for (i = 0; i < sizeof applets / sizeof applets[0]; i++)
        if (strcmp(name, applets[i].name) == 0)
            return applets[i].fn;
    return NULL;
}

int
main(int argc, char **argv)
{
    int (*fn)(int, char **) = lookup(cmd_basename(argv[0]));

    /* Invoked under its own name ("box ls ..."), the command is argv[1]: drop
     * argv[0] so the applet sees its own name first, as busybox does. */
    if (fn == NULL && argc > 1) {
        argv++;
        argc--;
        fn = lookup(cmd_basename(argv[0]));
    }
    if (fn == NULL) {
        cmd_warn("box", "unknown command", cmd_basename(argv[0]));
        return 127;
    }
    return fn(argc, argv);
}
