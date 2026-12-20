# Porting jsh

jsh runs on operating systems that are far from POSIX. All of the shell lives
in `jsh.c`, which names no operating system; everything that touches the system
goes through a small seam declared in `port.h`. A port is one file,
`plat-<plat>.c`, that implements the seam, plus a short block of build
variables. The notes at the end record what each port taught us.

## How a build is put together

A build is `jsh.c` plus exactly one `plat-<plat>.c`, compiled with the `-D`
capability flags that match that plat file:

```
cc -DPORT_HAVE_FORK -DPORT_HAS_RAW_TTY jsh.c plat-posix.c -o jsh
```

The Makefile makes this parametric. Each platform is four variables:

```
CC_<plat>     the compiler (a cross-compiler for a foreign target)
FLAGS_<plat>  the -D capability flags
OUT_<plat>    the output binary name
TEST_<plat>   the test script, when the platform can run here
```

`make port-<plat>` builds a platform and `make test-<plat>` builds and tests
it. Adding a platform is adding a plat file and a block of these variables, not
a new rule.

## The two process models

The one irreducible fork in the code is whether the platform has `fork()`.
`jsh.c` has two executor paths, chosen at compile time, and every platform maps
onto one of them:

- **Fork model** (`PORT_HAVE_FORK`). A command runs as a forked child that
  arranges its own descriptors with `dup2` and exec's. Pipelines fork a child
  per side; a subshell forks for isolation. This is the Unix shape.

- **Spawn model** (no `PORT_HAVE_FORK`). There is no fork. A command is launched
  with one call, `port_spawn(argv, fds[3])`, which is told the three
  descriptors the child should see for slots 0, 1 and 2; the shell waits on the
  returned handle. Pipelines flatten into stages and spawn one child each; a
  subshell runs in the shell's own process (no isolation, the accepted degrade
  without fork). Every no-fork platform (JOS, skjegg, Win32, DOS) uses this one
  path and differs only inside its own `port_spawn`.

## Capability macros

Set these with `-D` to describe the platform. They are documented in full at
the top of `port.h`; in brief:

| Macro | Meaning |
| --- | --- |
| `PORT_HAVE_FORK` | the fork model (above); its absence selects the spawn model |
| `PORT_INHERIT_FDS` | a spawned child inherits the shell's fds 0-2, and the shell has `dup2`; `port_spawn` can rebind-and-inherit rather than build an fd map |
| `PORT_SERIAL` | the platform cannot run two processes at once, so a pipeline runs stage by stage through temporary files, and `&` runs synchronously (implies no fork) |
| `PORT_HAS_RAW_TTY` | the console can be put in raw mode; jsh runs its own line editor and echoes, rather than read cooked input |
| `PORT_LIBC_FREESTANDING` | the C library is not reached through the usual `<stdio.h>` family; `port.h` includes the platform's own headers instead |
| `PORT_NEED_JSHMAIN` | the loader calls `jshmain`, not `main` |
| `PORT_HAVE_KILL` | the platform has a working `port_kill`, so jsh builds a `kill` built-in; without it `kill` is not a built-in and resolves as an external command |

One derived macro, `PORT_SELF_FD_REBIND`, is set automatically when the shell
can rebind its own fd and have a child see it (fork, or `PORT_INHERIT_FDS`). It
selects the in-process redirection strategy: `dup2` the shell's own fd for a
redirected builtin and for a `$(compound list)` body, or, when it is unset,
route a spawned child's output through `port_cmdsub_out` and leave an
in-process builtin unredirected.

## The seam

`plat-<plat>.c` defines the `port_*` functions in `port.h`. By group:

- **Console**: `port_init`, `port_isatty`, `port_term_raw`, `port_term_restore`.
  `port_isatty` reports whether input is interactive, which is the only thing
  that decides whether a prompt is printed. A cooked-console platform that is
  still interactive should return 1.
- **Identity, environment, cwd**: `port_getpid`, `port_getenv`, `port_setenv`,
  `port_environ`, `port_chdir`.
- **Descriptors**: `port_read`, `port_write`, `port_close`, `port_open_read`,
  `port_open_write`, `port_pipe`, `port_dup`, `port_dup2`. `port_open_write`
  hides the open flags and any truncate/append quirk. `port_dup`/`port_dup2` are
  needed only where `PORT_SELF_FD_REBIND` is set.
- **Wait status**: `port_ws_exited`, `port_ws_code`, `port_ws_signaled`,
  `port_ws_termsig`. The wait calls fill an `int` whose encoding is the
  platform's own; jsh reads it only through these four.
- **Process (fork model)**: `port_fork`, `port_child_exec` (PATH search and the
  non-exec shell fallback live here), `port_child_exit`, `port_waitpid`.
- **Process (spawn model)**: `port_spawn`, `port_wait`, and, when
  `PORT_SELF_FD_REBIND` is unset, `port_cmdsub_out`.
- **Both**: `port_reap_nohang` (background reap, may be a no-op), and
  `port_kill` only when the platform sets `PORT_HAVE_KILL` (see below).

A plat file defines only the functions its model uses. The spawn-model files
need not define `port_fork`/`port_child_*`/`port_waitpid`, and a self-rebind
platform need not define `port_cmdsub_out`.

## Required C library subset

`jsh.c` uses only this much of the standard C library. A platform must provide
these names, either through the usual headers or, under
`PORT_LIBC_FREESTANDING`, through its own:

- string / memory: `strlen`, `strcmp`, `strchr`, `strcspn`, `memcmp`, `memcpy`,
  `memmove`
- memory allocation: `malloc`, `calloc`, `free`
- formatted output: `printf`, `snprintf`, `puts`, `perror`
- conversion: `atoi`, `atol`
- character classes: `isdigit`, `isalpha`, `isalnum`
- control: `exit`, `atexit`, `setjmp`, `longjmp` (and `jmp_buf`)

Everything else the shell needs from the system, including the whole process
model, the console, files, pipes and the environment, is reached through the
seam, not the C library, so a platform supplies it in its plat file.

The node arena is a fixed 16 KB static buffer, so a platform needs no heap for
parsing; `malloc`/`calloc`/`free` are used only for variables, function bodies
and the `set` parameter array.

## Adding a platform

1. Decide the model: fork or spawn, and for spawn whether children inherit the
   shell's fds (`PORT_INHERIT_FDS`) or take an explicit fd map, whether it is
   serial, and whether it has a raw tty.
2. Write `plat-<plat>.c` implementing the seam for that model. Start from the
   nearest existing plat file: `plat-posix.c` for fork, `plat-win32.c` or
   `plat-jos.c` for inherit-fds spawn, `plat-skjegg.c` for fd-map spawn.
3. Add a variable block to the Makefile (`CC_<plat>`, `FLAGS_<plat>`,
   `OUT_<plat>`, and `TEST_<plat>` if it can run here).
4. Check the shell logic compiles for the model even if the real platform's
   headers are absent: build `jsh.c` against a stub plat that returns from every
   `port_*`, once with the platform's flags. This catches the errors the host
   fork build never reaches, because it never compiles the spawn branches.

## Porting notes

Kept current as ports are built.

### POSIX (`plat-posix.c`) -- built and tested here

The reference port. Fork model, raw-tty line editor, PATH search and the
`/bin/sh` fallback in `port_child_exec`. `make` and `make test` build and run
it; it is the only target exercised by the main test suite. It leaves
`PORT_HAVE_KILL` unset, so `kill` runs the system `/bin/kill` rather than a
built-in.

### Win32 (`plat-win32.c`) -- cross-built and tested under wine

Spawn model with `PORT_INHERIT_FDS`, built with mingw-w64 and run under wine by
`make test-win32`. Lessons:

- The MSVCRT has the POSIX-shaped descriptor calls (`_open`, `_dup2`, `_pipe`,
  `_read`/`_write`) and `_spawnvp(_P_NOWAIT, ...)` launches a child that
  inherits the caller's descriptors 0-2. So Win32 is the same shape as JOS and
  DOS: `port_spawn` rebinds the shell's own fds to the wanted ones, spawns, and
  restores. `_cwait` collects the exit code.
- `_spawnvp` searches `PATH` but does not append an extension, so a bare
  `echo` does not find `echo.exe`. `port_spawn` retries an extensionless name
  with `.exe` appended.
- CR/LF translation will corrupt output and command substitution. `port_init`
  puts descriptors 0/1/2 in binary mode (`_setmode`), and every file and pipe
  is opened `_O_BINARY`, so jsh sees the same bytes a Unix build would.
- `port_isatty` is a real `_isatty`, so a piped script prints no prompt and its
  captured output is clean; an interactive console still prompts.
- The console is left cooked (no `PORT_HAS_RAW_TTY`) for now; a raw line editor
  would need `SetConsoleMode` and is not done yet.
- Testing needs external programs to spawn, which Windows does not supply here.
  `test-win32.sh` builds a tiny multi-call tool (`echo`, `cat`, `upper`,
  `penv`) with mingw and puts it on the path wine hands the shell.

### JOS (`plat-jos.c`) and skjegg (`plat-skjegg.c`) -- not built here

Faithful translations of the JOS and skjegg paths that predate the seam. Each
needs headers from its own source tree, so neither compiles in this repository
and neither has been run since the refactor. JOS is spawn + inherited fds +
freestanding libc; skjegg is spawn + explicit fd map. Both leave the console
cooked. Known soft spots to check when first built in their trees: the
`export` builtin now calls `port_getenv`/`port_setenv`/`port_environ`, which
those libraries may not provide and a porter may need to stub. skjegg sets
`PORT_HAVE_KILL` because `skj_kill` can signal a spawn handle and the guest has
no external kill; JOS leaves it unset and `kill` is not a built-in there.

### DOS (`plat-dos.c`) -- built with Open Watcom, tested under dosbox

Spawn model with `PORT_INHERIT_FDS` and `PORT_SERIAL`, built with Open Watcom
(`owcc -b dos4g`) and run under dosbox by `make test-dos`. DOS runs one program
at a time and has no pipes, so this is the port that exercises the serial path
in `jsh.c`: a pipeline runs stage by stage through temporary files, and a
`$(...)` is captured the same way. Lessons:

- `spawnvp(P_WAIT, ...)` runs the child to completion before returning, so
  `port_spawn` runs it synchronously and stashes the exit code for `port_wait`;
  a single status slot is enough because only one child exists at a time. Like
  Win32 it may not add an extension, so a bare name is retried with `.exe`.
- `O_APPEND` on DOS is a C-runtime fiction: the runtime seeks to end before
  each write, and that does not survive into a spawned child that inherits the
  raw file handle. `port_open_write` for append therefore does its own
  `lseek(fd, 0, SEEK_END)` so the shared handle is already at end, the way the
  JOS port does. Without it, `echo a > f; echo b >> f` keeps only `b`.
- Everything is opened binary (`O_BINARY`, and `setmode` on 0/1/2) so DOS does
  no CR/LF translation; the cooked reader still treats a stray CR as end of
  line, so a CRLF script redirected in with `jsh < script` reads correctly.
- `port_pipe` returns -1 (DOS has none); the serial pipeline and `$(...)`
  capture never call it, using `port_tmpname`/`port_remove` and temporary files
  instead.
- The build is self-contained: it needs `owcc` on PATH and `WATCOM` set, and it
  passes `-I$(WATCOM)/h` for the DOS headers and `-Wl,"op stub=.../wstub.exe"`
  so `wlink` binds the real-mode stub without `$(WATCOM)/binw` on PATH. Without
  that stub the program only prints "This is a DOS/4G executable" and exits.
- dosbox has no host-stdin pipe, but its shell supports file redirection, so
  the test drives jsh with `jsh.exe < in.txt > out.txt` and reads the output
  file back. `dos4gw.exe` must sit in the run directory; the SDL dummy
  video/audio drivers let dosbox run without an X display.
