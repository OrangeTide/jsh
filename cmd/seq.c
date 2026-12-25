/* seq.c : print a sequence of integers, one per line. "seq last" counts from 1;
 * "seq first last" counts from first; "seq first step last" steps by step, which
 * may be negative to count down. Integers only. */

#include "libcmd.h"
#include "port.h"

#include <stdlib.h>     /* strtol */

static int
number(const char *prog, const char *s, long *out)
{
    char *end;

    *out = strtol(s, &end, 10);
    if (end == s || *end != '\0') {
        cmd_warn(prog, "bad number", s);
        return -1;
    }
    return 0;
}

int
main(int argc, char **argv)
{
    const char *prog = cmd_basename(argv[0]);
    long first = 1, step = 1, last, i;
    char buf[32];
    int n;

    port_init();
    if (argc == 2) {
        if (number(prog, argv[1], &last) < 0)
            return 2;
    } else if (argc == 3) {
        if (number(prog, argv[1], &first) < 0 ||
            number(prog, argv[2], &last) < 0)
            return 2;
    } else if (argc == 4) {
        if (number(prog, argv[1], &first) < 0 ||
            number(prog, argv[2], &step) < 0 ||
            number(prog, argv[3], &last) < 0)
            return 2;
    } else {
        cmd_warn(prog, "usage: seq [first [step]] last", NULL);
        return 2;
    }
    if (step == 0) {
        cmd_warn(prog, "step is zero", NULL);
        return 2;
    }
    for (i = first; step > 0 ? i <= last : i >= last; i += step) {
        n = snprintf(buf, sizeof buf, "%ld\n", i);
        cmd_writeall(STDOUT_FILENO, buf, n);
    }
    return 0;
}
