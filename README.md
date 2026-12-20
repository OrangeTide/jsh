# jsh, Jon's Shell

A small Bourne-style command interpreter for tiny systems. jsh implements a
subset of the POSIX shell. Compared with the original V7 Bourne shell it adds
shell functions with `local` variables, arithmetic expansion `$((...))`, and
the `$(...)` command-substitution syntax, while keeping the V7 control
structures (`if`, `case`, `for`, `while`, `until`), `&&`/`||` lists, pipelines,
and here-documents; it leaves out command-line globbing, backtick substitution,
`[[ ]]`, arrays, and job control. The shell is one hand-written file, `jsh.c`,
a recursive-descent parser with no dependencies beyond a C99 compiler and a
standard C library; a thin platform file (see Porting below) supplies the OS
specifics.

## Build

```
make
```

This produces the `jsh` binary. The build uses C99 and asks the C library
for POSIX 2008 names (`PATH_MAX` and the terminal interface), so it compiles
with `-std=c99 -D_POSIX_C_SOURCE=200809L`. Override `CC`, `CFLAGS`, or
`PREFIX` on the `make` command line as usual.

To install the binary and the man page under `/usr/local`:

```
make install
```

Set `PREFIX` or `DESTDIR` to install elsewhere.

To run the test suite, which feeds scripts to the built binary and checks
their output:

```
make test
```

The version string lives in one place, the `@version` line in `jsh.c`. The
build reads it from there: `make version` prints it, and `make dist` builds a
`jsh-<version>.tar.gz` source tarball. The shell reports it with
`jsh --version`.

## Use

jsh reads commands from standard input, one line at a time. At an interactive
terminal it prints a `$ ` prompt before each line and echoes what you type;
when standard input is a pipe or a file it stays quiet and just runs the
script. Run it interactively, or feed it a script:

```
jsh < script.sh
echo 'for i in a b c; do echo $i; done' | jsh
```

Any arguments after the program name become the positional parameters, so
`$0` is the shell's own name and `$1`, `$2`, and so on hold the rest. The
shell exits with the status of the last command it ran.

jsh does not yet accept a script-file operand or the `-c` option. To run a
script, redirect it on standard input as shown above.

## What it supports

- Variables: `$var`, `${var}`, and the specials `$?`, `$$`, `$#`, `$@`,
  `$*`, `$0` through `$9`, and `${NN}`.
- Assignments: `NAME=value`, including a leading `NAME=value` prefix on a
  command that sets the variable for that command.
- Control flow: `if`/`elif`/`else`/`fi`, `while`/`do`/`done`,
  `until`/`do`/`done`, `for NAME in words; do ... done`, and `case`/`esac`
  with glob patterns.
- Functions: `name() { list; }`, called like any command. A call swaps in
  its own positional parameters and a local-variable frame.
- Lists and pipelines: `;`, newline, `&&`, `||`, and `|`.
- Redirections: `<`, `>`, `>>`, and here-documents `<<WORD`.
- Grouping: subshells `( list )` and brace groups `{ list; }`.
- Substitution: command substitution `$(cmd)` and arithmetic `$((expr))`.
- Word handling: single quotes, double quotes, backslash escapes, and field
  splitting on whitespace for unquoted expansions.
- Background commands with a trailing `&`.

## Built-in commands

`cd`, `exit`, `break [n]`, `continue [n]`, `return [n]`, `local`, `export`,
`set`, `true`, `false`, and `:`. Everything else is an external program, found
through `PATH`.

`set [--] [arg ...]` replaces the positional parameters; option flags (such as
`set -e`) are not supported, and a bare `set` leaves the parameters unchanged.
`true`, `false`, and `:` only set the exit status.

A platform that can signal a child the shell started, and has no external kill
to use instead, adds a `kill` built-in by setting `PORT_HAVE_KILL`. The POSIX
build leaves it unset, so `kill` there runs the system `/bin/kill`.

## Not yet implemented

- A script-file operand and the `-c` option.
- Filename (pathname) globbing on the command line. The `*`, `?`, and `[...]`
  metacharacters are matched only in `case` patterns, not expanded against
  the filesystem.
- The built-ins `eval`, `exec`, `.` (dot), and `test`/`[`.
- Pipeline negation with a leading `!`. A `!` is an ordinary word character,
  so `[ a != b ]` works but `! cmd` runs a command named `!`.
- Backquote `` `cmd` `` substitution. Use `$(cmd)` instead.
- `[[ ]]` tests, arrays, `select`, process substitution `<(...)`, and tilde
  expansion.

## Porting

All shell logic is in `jsh.c`, which names no operating system; it reaches the
system only through the small seam in `port.h`. A port is one `plat-<name>.c`
file implementing that seam, built together with `jsh.c`:

```
cc -DPORT_HAVE_FORK -DPORT_HAS_RAW_TTY jsh.c plat-posix.c -o jsh
```

A handful of `-D` capability flags, documented at the top of `port.h`, tell
`jsh.c` which shape the platform has. The main choice is the process model:
with `PORT_HAVE_FORK` a command runs as a forked child that arranges its own
descriptors and exec's; without it a command is launched with a single
`port_spawn` call that is given the three descriptors the child should see, and
the shell waits on a handle. `PORT_INHERIT_FDS`, `PORT_SERIAL`, and
`PORT_HAS_RAW_TTY` refine the no-fork case.

The tree ships five ports: `plat-posix.c` (the host, fork model), `plat-win32.c`
(spawn model, cross-built with mingw-w64 and tested under wine), `plat-dos.c`
(serial spawn model, built with Open Watcom and tested under dosbox),
`plat-jos.c` (the JOS kernel), and `plat-skjegg.c` (a guest under the skjegg
sandbox runner). The last two need headers from their own source trees and do
not build here. The default `make` builds the host POSIX binary;
`make test-win32` and `make test-dos` build and test the Win32 and DOS binaries.

`PORTING.md` is the full porting guide: the seam, the capability model, the
required C library subset, how to add a platform, and notes from each port.

## License

The license is stated at the top of `jsh.c`.
