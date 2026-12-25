/* applets.c : run a cmd/ utility in-process, for a build whose platform cannot
 * spawn a child. WASI preview1 has no fork, exec or posix_spawn, so an ordinary
 * jsh-wasi reports every external command as "not found". This dispatcher lets
 * the shell instead call a utility's main directly, the way busybox runs an
 * applet, so a plain jsh.wasm under wasmtime runs ls, cat, grep and the rest
 * with no host import and no second module.
 *
 * It shares box.c's model: each utility keeps its own main in its own file, the
 * build compiles each with -Dmain=<name>_main so the names do not collide, and
 * this file calls them. The sources are not edited. sleep is left out: it would
 * block the shell's one thread.
 *
 * Running in one long-lived process rather than a fresh one per command means a
 * utility's state does not start clean on its own: C initializes a static once
 * per process, not once per call. Two kinds of state need care. First, option
 * parsing: xgetopt keeps its cursor in globals, so applet_run resets them before
 * each call. Second, a utility's own file-scope state: a stale option flag would
 * give a wrong answer (a "grep pattern" after a "grep -c pattern" counting
 * rather than printing), and a stale malloc-backed buffer would be worse (a
 * second sort reading the freed line array from the first). The utilities with
 * such state (grep, uniq, sed, cut, sort) reset it at the top of their main, so
 * a re-run behaves as a fresh process would; the reset is a no-op for the
 * one-shot standalone and box.c builds. A utility added to the table must do the
 * same if it keeps mutable file-scope state. */

#include "libcmd.h"
#include "xgetopt.h"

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

/* true and false take no arguments; a thin wrapper gives them the table's one
 * function-pointer type, as in box.c. */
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

/* Nonzero if name is a utility this build carries. The shell asks before it
 * decides whether a command is runnable in-process. */
int
applet_exists(const char *name)
{
    return lookup(cmd_basename(name)) != NULL;
}

/* Run the applet named by argv[0], returning its exit status. The caller has
 * already pointed cmd_fd_in/out/err at the descriptors this command should use.
 * Resets xgetopt's cursor first, since the previous applet left it at the end
 * of its own arguments. */
int
applet_run(int argc, char **argv)
{
    int (*fn)(int, char **) = lookup(cmd_basename(argv[0]));

    if (fn == NULL)
        return 127;
    xoptind = 0;
    xoptarg = 0;
    xopterr = 1;
    xoptopt = 0;
    return fn(argc, argv);
}
