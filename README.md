# jsh, Jon's Shell

A small Bourne-style command interpreter for tiny systems. jsh implements a
subset of the POSIX shell. Compared with the original V7 Bourne shell it adds
shell functions with `local` variables, arithmetic expansion `$((...))`, and
the `$(...)` command-substitution syntax, while keeping the V7 control
structures (`if`, `case`, `for`, `while`, `until`), `&&`/`||` lists, pipelines,
and here-documents; it leaves out backtick substitution, `[[ ]]`, arrays, and
job control. It does command-line globbing (`*`, `?`, `[...]`) where the
platform supports reading a directory. The shell is one hand-written file, `jsh.c`,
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

Set `PREFIX` or `DESTDIR` to install elsewhere. `make install` installs only
the shell.

The optional utility suite in `cmd/` (a small `ls`, `cat`, and so on) is a
separate, opt-in install, so a hosted system is never blanketed with a second
set of core tools:

```
make install-cmd        # into $(CMDDIR), default $(PREFIX)/libexec/jsh
```

They go in a directory of their own, off the default PATH, so they do not shadow
the system's own tools; add that directory to PATH (or to jsh's PATH) to use
them. A hobby OS or the WASI image that wants them as its `/bin` overrides
`CMDDIR`. See `cmd/README.md`.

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

With no operands jsh reads commands from standard input. At an interactive
terminal it prints `$PS1` before each line (default `$ `, and `$PS2`, default
`> `, while a compound command is still open) and echoes what you type; when
standard input is a pipe or a file it stays quiet and just runs the script. The
prompts go to standard error, so a redirected standard output stays clean, and
`-i` forces them on when standard input is not a terminal (for a front end that
drives jsh over a pipe). Run it one of these ways:

```
jsh script.sh arg1 arg2      # run a script file
jsh -c 'echo "$1"' sh hello  # run a command string
jsh < script.sh              # read the script from standard input
echo 'for i in a b c; do echo $i; done' | jsh
```

A `file` operand runs that file as a script; `$0` is the file name and the
following arguments become `$1`, `$2`, and so on. With `-c`, the shell runs the
command string, the first operand after it sets `$0`, and the rest set `$1`
onward. With no operand, or with `-s`, the shell reads standard input and any
arguments become the positional parameters. In every form a command inside the
script inherits the shell's own standard input, not the script text. The shell
exits with the status of the last command it ran.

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
- Pathname globbing: `*`, `?`, and `[...]` in a word's last path component are
  expanded against the filesystem (where the platform can read a directory). A
  pattern that matches nothing is left unchanged.
- Background commands with a trailing `&`.

## Built-in commands

`cd`, `pwd`, `exit`, `break [n]`, `continue [n]`, `return [n]`, `local`,
`export`, `unset`, `set`, `shift`, `read`, `printf`, `echo`, `test` (and its
`[` spelling), `which`, `type`, `hash`, `command`, `getopts`, `alias`,
`unalias`, `path`, `eval`, `.` (dot), `exec`, `true`, `false`, and `:`. Everything else
is an external program, found through `PATH`. The man page describes each one.

`set [--] [arg ...]` replaces the positional parameters; option flags (such as
`set -e`) are not supported, and a bare `set` leaves the parameters unchanged.
`true`, `false`, and `:` only set the exit status.

`path` edits `PATH` by whole entries (`path add`, `prepend`, `rm`, `set`, and a
bare `path` to list), keeping `PATH` in the platform's native format. The entry
separator is `;` on DOS and Windows and `:` elsewhere, so a script edits the
list portably instead of writing `PATH=$PATH:dir`, which bakes in the POSIX
separator.

A platform that can signal a child the shell started, and has no external kill
to use instead, adds a `kill` built-in by setting `PORT_HAVE_KILL`. The POSIX
build leaves it unset, so `kill` there runs the system `/bin/kill`.

## Not yet implemented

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

The tree ships seven plat files: `plat-posix.c` (the host, fork model),
`plat-win32.c` (spawn model, cross-built with mingw-w64 and tested under wine),
`plat-dos.c` (serial spawn model, built with Open Watcom and tested under
dosbox), `plat-dos16.c` (the same model in 16-bit real mode, built with
ia16-elf-gcc and tested under dosbox), `plat-wasi.c` (WebAssembly/WASI, built
with the wasi-sdk clang and run under wasmtime), `plat-jos.c` (the JOS kernel),
and `plat-skjegg.c` (a guest under the skjegg sandbox runner). The last two need
headers from their own source trees and do not build here. The default `make`
builds the host POSIX binary; `make test-win32`, `make test-dos`,
`make test-dos16`, and `make test-wasi` build and test the other binaries.

WASI has no process creation, so the WASI build runs builtins only: an external
command reports `not found`. It still runs the parser, expansion, control flow,
functions, arithmetic, command substitution and output redirection, which makes
it a self-contained shell for a WebAssembly sandbox or a browser.

`PORTING.md` is the full porting guide: the seam, the capability model, the
required C library subset, how to add a platform, and notes from each one.

## License

The license is stated at the top of `jsh.c`.
