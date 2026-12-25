/* hello.c : a sample external program for the browser demo. It is not part of
 * jsh and not a utility; it stands in for a program someone compiles to WASI and
 * drops into the demo's sandbox filesystem. "make demo" builds it to
 * docs/hello.wasm, and the page seeds it into the filesystem as "hello", so the
 * shell can run it the way it runs the real /bin: jsh's port_spawn asks the host
 * to run the command, and for a name that is a wasm file in the sandbox the host
 * instantiates that file and wires it to the shell's terminal and directory.
 *
 * It only prints a line and echoes its arguments, enough to show that a real
 * program, built outside jsh and carried in as a file, runs under the demo. */

#include <stdio.h>

int
main(int argc, char **argv)
{
    int i;

    printf("hello from a WASI program carried into the sandbox\n");
    for (i = 1; i < argc; i++)
        printf("  arg %d: %s\n", i, argv[i]);
    return 0;
}
