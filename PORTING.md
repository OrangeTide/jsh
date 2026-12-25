# Porting jsh

jsh runs on operating systems that are far from POSIX. All of the shell lives
in `jsh.c`, which names no operating system; everything that touches the system
goes through a small seam declared in `port.h`. A platform's implementation of
the seam is one file, `plat-<plat>.c`, plus a short block of build variables.
The notes at the end record what each platform taught us.

A note on terms. A *platform* is a target system: POSIX, Win32, DOS. Its
implementation of the seam is a *plat file*, `plat-<plat>.c`. The seam itself,
`port.h` with its `port_*` functions and `PORT_*` macros, is the *port layer*.
To *port* jsh is to write a new plat file against that layer. So the tree has
one port layer and several plat files, one per platform.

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
  without fork). Every no-fork platform (JOS, skjegg, Win32, DOS, WASI) uses
  this one path and differs only inside its own `port_spawn`. A platform that
  cannot create a process at all (WASI) still uses it: `port_spawn` just fails,
  so an external command reports "not found" and the shell runs builtins only.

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
| `PORT_PATH_SEP` | the PATH entry separator as a char constant; defaults to `':'`, a DOS or Windows port sets `';'` |
| `PORT_PATH_NOCASE` | the filesystem ignores case, so the `path` built-in compares PATH entries case-insensitively; set on DOS and Windows |
| `PORT_HAVE_GLOB` | the platform can list a directory, so jsh expands the pathname patterns `*`, `?` and `[...]`; it then needs the `port_opendir` / `port_readdir` / `port_closedir` seam. Left unset, globbing is compiled out and a pattern passes through literally |

One derived macro, `PORT_SELF_FD_REBIND`, is set automatically when the shell
can rebind its own fd and have a child see it (fork, or `PORT_INHERIT_FDS`). It
means the platform has a working `dup2`: jsh applies an external command's
redirect to its own fds around the command, and the child inherits it. When the
macro is unset (the fd-map model), a redirect reaches a spawned child only
through the fd map passed to `port_spawn`. Either way, the output of an in-shell
command (a `$(...)` body, or a builtin or function whose stdout a redirect sends
to a file) is captured through the one `port_cap_begin`/`port_cap_end` seam, so
jsh.c has a single path for it with no per-model branches.

## The seam

`plat-<plat>.c` defines the `port_*` functions in `port.h`. By group:

- **Console**: `port_init`, `port_isatty`, `port_term_raw`, `port_term_restore`.
  `port_isatty` reports whether input is interactive, which is the only thing
  that decides whether a prompt is printed. A cooked-console platform that is
  still interactive should return 1.
- **Identity, environment, cwd**: `port_getpid`, `port_environ`,
  `port_can_exec`, `port_filestat`, `port_chdir`, `port_getcwd`.
  `port_filestat` backs the `test` builtin's file predicates: it returns a
  bitmask of the `PORT_F_*` bits (exists, regular, directory, readable,
  writable, executable) true of a path, or 0 when it cannot examine the path, so
  a platform that cannot stat leaves every file test false. `port_environ` gives
  the
  inherited environment once at startup; the shell then owns its own
  environment (built from its exported variables) and hands it to each child
  through `port_spawn`/`port_child_exec`, so there is no `port_getenv`,
  `port_setenv` or `port_unsetenv`: the shell neither re-reads nor mutates the
  host environment.
- **Descriptors**: `port_read`, `port_write`, `port_close`, `port_lseek`,
  `port_open_read`, `port_open_write`, `port_pipe`, `port_dup`, `port_dup2`.
  `port_open_write` hides the open flags and any truncate/append quirk.
  `port_dup`/`port_dup2` are needed only where `PORT_SELF_FD_REBIND` is set.
  `port_lseek` mirrors POSIX `lseek` (whence `PORT_SEEK_SET` or `PORT_SEEK_CUR`)
  and is used only on standard input, so the reader can read a script from a
  regular file a block at a time (both the raw-tty and cooked readers do this
  for a redirected file; an interactive tty and a pipe are not seekable and stay
  byte at a time). Return -1 when the descriptor cannot seek; the reader then
  falls back to one byte at a time. A platform whose standard
  descriptors can carry a text/binary distinction must set standard input to
  binary (as the Win32 and DOS ports do in `port_init`) so the byte counts the
  reader tracks match the file offsets `port_lseek` reports.
- **Temporary files**: `port_tmpname` (fill a buffer with a fresh temp path,
  `JSH_TMPMAX` bytes) and `port_remove` (delete by path). Every plat needs them:
  a here-document body is staged through a temp file on every process model, and
  a `PORT_SERIAL` platform also runs a pipeline and `$(...)` through them. A name
  reused across the short run is fine; the caller opens the path with
  `port_open_write`/`port_open_read`. The here-document opens the file for
  reading and removes it at once, so where the system allows deleting an open
  file nothing is left behind.
- **Output capture** (every plat): `port_cap_begin` and `port_cap_end`, which
  capture the output of an in-shell command (a `$(...)` body, or a builtin or
  function whose stdout a redirect sends to a file) so jsh needs no per-platform
  code for it. `port_cap_begin` returns the stream to run the command against
  and `port_cap_end` hands back the captured bytes (for a `$(...)`) or discards
  them (for a redirect). A platform with `dup2` rebinds fd 1 onto the file (so a
  command the body spawns is captured too); an fd-map platform without `dup2`
  (WASI, skjegg) points the stream and a spawned child's stdout at one file
  instead. See the header for the exact contract.
- **Directory listing** (only where `PORT_HAVE_GLOB` is set): `port_opendir`,
  `port_readdir`, `port_closedir`. They back command-line globbing and wrap the
  platform's directory reader (`opendir`/`readdir` on POSIX and WASI).
  `port_readdir` returns each entry name, `.` and `..` included, and the matcher
  filters those; a plat may return them or not. Leave `PORT_HAVE_GLOB` unset and
  omit these three where the platform has no directory reader.
- **Wait status**: `port_ws_exited`, `port_ws_code`, `port_ws_signaled`,
  `port_ws_termsig`. The wait calls fill an `int` whose encoding is the
  platform's own; jsh reads it only through these four.
- **Process (fork model)**: `port_fork`, `port_child_exec` (PATH search and the
  non-exec shell fallback live here), `port_child_exit`, `port_waitpid`.
  `port_child_exec` takes the child's environment (the NULL-terminated
  "NAME=VALUE" array the shell built) and execs with it.
- **Process (spawn model)**: `port_spawn` and `port_wait`. `port_spawn` also
  takes the child's environment; a platform whose spawn cannot carry one may
  ignore it, and then `export` does not reach the child (as on JOS and skjegg).
  On the fd-map model a redirect reaches the child only through the `fds` map
  `port_spawn` is handed.
- **Both**: `port_reap_nohang` (background reap, may be a no-op), and
  `port_kill` only when the platform sets `PORT_HAVE_KILL` (see below).

A plat file defines only the functions its model uses. The spawn-model files
need not define `port_fork`/`port_child_*`/`port_waitpid`; every plat defines
`port_cap_begin`/`port_cap_end`.

## The extension seam for the cmd suite

The optional `cmd/` utilities (a small `ls`, `cat`, and so on) reach the system
the same way, mostly through this seam. The few primitives they need that the
shell never does (create a directory, rename a file, remove a directory, a
richer file stat, a sleep) live in a second small seam of their own,
`cmd/portx.h`, implemented per platform by one `cmd/platx-<plat>.c` built
alongside that platform's `plat-<plat>.c`. Keeping it separate means the shell's
`port.h` and plat files stay untouched as the suite grows: a platform that
already has a plat file gains the utilities by writing that one platx file. One
thing crosses back into this seam: `ls` needs the directory reader
(`port_opendir`/`port_readdir`), which the shell compiles only under
`PORT_HAVE_GLOB`, so the Win32 and DOS plat files carry the reader in a
`#ifdef PORT_HAVE_GLOB` block that is inert for the shell and the cmd build
turns on. `cmd/README.md` is the full account.

## Required C library subset

`jsh.c` uses only this much of the standard C library. A platform must provide
these names, either through the usual headers or, under
`PORT_LIBC_FREESTANDING`, through its own:

- string / memory: `strlen`, `strcmp`, `strncmp`, `strchr`, `strcspn`,
  `strcpy`, `memcmp`, `memcpy`, `memmove`
- memory allocation: `malloc`, `calloc`, `realloc`, `free`
- formatted output: `printf`, `fprintf`, `snprintf`, `puts`, `fputs`,
  `fputc`, `perror`
- conversion: `atoi`, `atol`
- character classes: `isdigit`, `isalpha`, `isalnum`
- control: `exit`, `atexit`, `abort`, `setjmp`, `longjmp` (and `jmp_buf`)

A platform without `dup2` captures output through a stream rather than
descriptors, so it needs a little more of `<stdio.h>`: `fopen`/`fileno` for the
`port_cap_begin` capture file and `fclose` to end it.

Everything else the shell needs from the system, including the whole process
model, the console, files, pipes and the environment, is reached through the
seam, not the C library, so a platform supplies it in its plat file.

The node arena is a fixed 16 KB static buffer, so a platform needs no heap for
parsing; `malloc`/`calloc`/`realloc`/`free` are used only for variables,
function bodies, the `set` parameter array, and the buffer the `.` (dot)
built-in reads a sourced file into.

When you add static data to `jsh.c` (a table, a fixed buffer, a larger cache),
watch the total bss. A freestanding loader may map the image into a fixed page
window and turn the tail of those pages into zeroed bss; a static array that
pushes the image past that window faults the whole shell at startup, with no
obvious link back to the change that caused it. Prefer a modest fixed array or a
small arena over a large static. The hash cache caps a stored path at `HASHPATH`
(256) bytes for this reason, and the alias table is a small fixed array.

The caps that set these statics (`ARENA_SIZE`, `MAXLINE`, `MAXALIAS`,
`ALIAS_NAME_MAX`, `ALIAS_VAL_MAX`, `NHASH`, `HASHPATH`, `MAXVARNAME`, `MAXARGS`,
`READ_BLOCK`) can each be overridden from the build with `-D`. Building with
`-DJSH_SMALL` selects a compact profile in one flag, which cuts the bss from
about 42 KB to about 13 KB (the arena, the alias table and the hash cache are
most of it); a `-D` on any single cap still wins over the profile. Shrinking a
cap only narrows a limit (the longest line, the alias count, the longest cached
path); within those limits the shell behaves the same. The 16-bit DOS target
builds with `-DJSH_SMALL` for this reason.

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

Kept current as platforms are built.

### POSIX (`plat-posix.c`) -- built and tested here

The reference platform. Fork model, raw-tty line editor, PATH search and the
`/bin/sh` fallback in `port_child_exec`. `make` and `make test` build and run
it; it is the only target exercised by the main test suite. It leaves
`PORT_HAVE_KILL` unset, so `kill` runs the system `/bin/kill` rather than a
built-in.

The same plat file serves macOS, whose default volumes are case-insensitive. On
a Darwin host the Makefile adds `PORT_PATH_NOCASE` to the POSIX flags, so the
`path` built-in dedups the way the filesystem does; a Linux host stays
case-sensitive. This is a per-host choice, not per-filesystem: a case-sensitive
volume on macOS would still fold, and a case-insensitive volume on Linux would
not. That is deliberate, since the only consumer of the rule is the `path`
dedup; a per-filesystem seam would be a lot of machinery for one cosmetic
compare. Revisit it only if that assumption starts to bite.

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

### skjegg (`plat-skjegg.c`) -- built and tested in the skjegg tree

jsh runs as a guest under skj-run, one sandbox per process, with no fork. It
needs the skjegg headers (`fs.h` and the per-arch syscall seam), so it does not
compile in this repository; it is built and tested in the skjegg tree, whose
`run-jsh.sh` pairs this file with `jsh.c` against the fs-interpose libc and runs
the demo under skj-run. Spawn model with an explicit fd map: a child inherits no
descriptors, so its 0/1/2 come from an `{gfd, dst}` map the shell fills from its
own fds, a pipe, or a redirect, and `PORT_SELF_FD_REBIND` is unset, so an
in-shell command's output is captured through `port_cap_begin`/`port_cap_end`
(a temporary file whose descriptor a spawned child's stdout also joins) rather
than a dup2 the model lacks. Lessons:

- The console is cooked and the guest has no `isatty`: skj-run binds fd 0 to a
  file, a pipe or the host console, and the sandbox cannot tell which.
  `port_isatty` returns 0 so no prompt is printed, which keeps a piped script's
  captured output clean. A genuinely interactive session gets no prompt either,
  the accepted degrade. The pre-seam build did the same.
- The `export` soft spot is real here. The guest reads the inherited
  environment through `port_environ` at startup, but the spawn request carries
  no environment, so `port_spawn` cannot hand a child the shell's exported
  variables. `export` therefore does not reach a spawned child. The shell still
  keeps exported names in its own variable table, so `$VAR` expansion in the
  shell is unaffected.
- `port_can_exec` returns 0 and `port_getcwd` returns NULL: the guest resolves a
  command through its fs mounts at spawn time and reports no working directory,
  so `which`/`type`/`command -v` report a name as not found and `pwd`/`$PWD`
  have nothing to show. Wire either to a real fs query if skjegg gains one.
- `PORT_HAVE_KILL` is set, because `skj_kill` signals a spawn handle and the
  guest has no external kill program to fall back on.
- The spawn request is a row of pointer-width words, so it holds on an ILP32
  guest (rv32, ColdFire, MIPS) and an LP64 guest (arm64, x86-64) alike. It runs
  on the rv32, ColdFire and MIPS guests here and build-verifies on the LP64 HV
  guests (x86-64 runs where /dev/kvm works, else it build-verifies).

### JOS (`plat-jos.c`) -- not built here

A faithful translation of the JOS path that predates the seam. It needs the JOS
kernel headers (`u.h`, `clib.h`), so it does not compile in this repository and
has not been run against the real kernel since the refactor. Spawn model with
inherited fds and a freestanding libc; the console is cooked. It leaves
`PORT_HAVE_KILL` unset, so `kill` is not a built-in and resolves as an external
command. Soft spot to check when first built: JOS has no process environment,
so `port_environ` lists empty and the shell starts with no imported names, and
`port_spawn` carries only argv, so `export` cannot reach a spawned child, as on
skjegg. `port_can_exec` returns 0 and `port_getcwd` returns NULL as well, so
`which`/`type` report not found and `pwd`/`$PWD` are blank until a JOS file test
and getcwd are wired in.

### DOS (`plat-dos.c`) -- built with Open Watcom, tested under dosbox

Spawn model with `PORT_INHERIT_FDS` and `PORT_SERIAL`, built with Open Watcom
(`owcc -b dos4g`) and run under dosbox by `make test-dos`. DOS runs one program
at a time and has no pipes, so this is the platform that exercises the serial path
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
  JOS plat file does. Without it, `echo a > f; echo b >> f` keeps only `b`.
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

### DOS 16-bit (`plat-dos16.c`) -- built with ia16-elf-gcc, run under dosbox

The same spawn model as `plat-dos.c` (`PORT_INHERIT_FDS` and `PORT_SERIAL`), but
real-mode 16-bit, built with `ia16-elf-gcc` against its newlib plus libi86.
`make port-dos16` links an MZ `.exe`, and `make test-dos16` runs the smoke test
under dosbox (`test-dos16.sh`, the real-mode counterpart of `test-dos.sh`). The
seam body is almost identical to the 32-bit plat file; the differences are all in the
toolchain:

- Build small model (`-mcmodel=small`): separate 64 KB code and data segments.
  The code must fit the code segment, which it does only at `-Os`; at `-O2` the
  linker reports `relocation truncated to fit`. The Makefile puts `-Os` in
  `FLAGS_dos16`, and the `port-%` rule places `$(FLAGS_$*)` after `$(CFLAGS)` so
  a plat's own optimization level wins over the default `-O2`. The static data
  (arena, alias table, hash cache) would otherwise be most of the 64 KB data
  segment, so `FLAGS_dos16` carries `-DJSH_SMALL` to shrink those statics: it
  brings the bss from about 42 KB down to about 13 KB, leaving comfortable room
  for the heap and stack.
- `$(( ))` arithmetic is `int`, so it is 16-bit here: values are limited to the
  -32768..32767 range. Widen the arith type to `long` if that matters.
- The child spawn is libi86's `spawnvpe(P_WAIT, ...)`, linked with `-li86`,
  used exactly as the Open Watcom plat file uses its own. The `.exe` retry and the
  append `lseek` are the same.
- No binary/text mode is set. ia16 newlib does no CR/LF translation on DOS
  (`O_BINARY` is `0x10000`, which does not fit a 16-bit `int`, and there is no
  `setmode`), so `port_init` is empty and `open` passes no `O_BINARY`. The
  cooked reader's stray-CR handling covers a CRLF script either way.
- Run under dosbox by `make test-dos16`, which drives the shell with a script
  fed in by DOS redirection and a tiny ia16-built applet tool (echo, cat, upper,
  penv). The same smoke suite as the 32-bit DOS test passes.

### WASI (`plat-wasi.c`) -- built with the wasi-sdk, run under wasmtime

jsh compiled for `wasm32-wasi` runs under a WASI runtime such as wasmtime, or in
a browser through a WASI shim. `make port-wasi` builds `jsh.wasm` with the
wasi-sdk clang (set `WASI_SDK` if it is not at `$(HOME)/wasi-sdk`), and
`make test-wasi` runs the smoke suite under wasmtime. This is the port that
exercises the no-process-creation degrade and the no-`dup2` output capture.
Lessons:

- WASI preview1 has no fork and no spawn or exec. `port_spawn` therefore cannot
  succeed: it reports "cmd: not found" and returns failure, and jsh runs as a
  builtins-only shell. `port_can_exec` returns 0 for the same reason, so
  `which`/`type`/`command -v` report every name as not found. This is the same
  graceful degrade the JOS and skjegg ports show, taken to its limit.
- WASI has no fd-copy primitive. `dup` and `dup2` are not in wasi-libc (the only
  fd call, `fd_renumber`, is a move whose destination must already be open), so
  the shell cannot rebind fd 1. So this is the fd-map model (no
  `PORT_INHERIT_FDS`, so `PORT_SELF_FD_REBIND` is unset): `port_cap_begin`
  captures output to a file the shell points `jout` at, and sets the capture fd
  so a command the body spawns through the host (the demo's `/bin`) writes to
  the same file. In the wasmtime smoke build nothing can spawn, so a builtin's
  output is all there is to capture; in the demo build a `$(ls)` captures the
  spawned command's output too. The capture file is a dot-prefixed temporary in
  the cwd (the only writable place a preopen grants), so an `ls` without `-a`
  inside the `$(...)` does not list it. Input redirects and targets other than
  stdout are still not supported for an in-shell command without `dup2`.
  `port_dup`/`port_dup2` are defined only to complete the seam and always fail.
- There are no pipes, so this is a `PORT_SERIAL` port like DOS; a pipeline of
  external commands cannot run (the stages fail to spawn), but a builtins-only
  script needs none.
- `setjmp`/`longjmp` need the compiler's SjLj lowering onto the standard
  exception-handling proposal: build with `-mllvm -wasm-enable-sjlj -mllvm
  -wasm-use-legacy-eh=false` and link `-lsetjmp`, and run wasmtime with
  `-W exceptions=y`. The standard EH (not the legacy opcodes) is what current
  wasmtime and browsers accept. `getpid` needs `-D_WASI_EMULATED_GETPID` and
  `-lwasi-emulated-getpid`, since WASI has no process id. The Makefile's
  `FLAGS_wasi` and `LIBS_wasi` carry all of this.
- Files, `chdir` and `getcwd` work only within the directories the runtime
  grants as preopens: wasmtime's `--dir`, or the browser shim's filesystem. The
  smoke test passes `--dir=.` so the `> file` redirect has somewhere to write.

### Drive letters and path separators (DOS, Windows)

`jsh.c` names no operating system and does not parse paths. `cd` hands its
argument straight to `port_chdir`, and the spawn ports hand `argv` to the libc,
whose own PATH search understands drive letters. So a drive-qualified path is
just an ordinary word to the shell: `cd C:/work`, `foo > D:/out.txt` and
`C:/bin/tool` all flow through untouched, and the libc resolves the drive. The
shell needs no drive-letter concept, and no platform should grow one in the shared
code.

Two details are worth knowing when driving one of these platforms:

- Use `/` as the path separator, not `\`. Backslash is the shell's escape
  character, so `cd C:\work` reaches `chdir` as `C:work`, and inside double
  quotes a backslash is also stripped. DOS and Windows accept `/` in the system
  calls jsh uses (`open`, `chdir`, spawn), so forward slashes are the simple fix
  and need no quoting. A literal backslash still works inside single quotes
  (`'C:\work'`), where jsh keeps it verbatim. This is the one place the Bourne
  grammar rubs against DOS paths, and the answer is a convention for the user,
  not a per-platform change to the lexer.
- `PATH` is split on `PORT_PATH_SEP`, not a hardcoded `:`. On these platforms
  `PATH` entries are separated by `;` and each entry carries a drive colon, so
  a `:`-split would shred them. A DOS or Windows platform sets
  `-DPORT_PATH_SEP="';'"` (see the Makefile), and `jsh.c` uses that character
  wherever it walks `PATH`: the `which`/`type`/`hash` lookup and the `path`
  built-in. The actual spawn search is the libc's, which already uses the
  native separator, so the two agree. Keep `PATH` in the native format; do not
  rewrite it into POSIX form behind the user's back.

The `path` built-in is the portable way to edit `PATH` on a platform whose
separator is not `:`. A script that writes `PATH=$PATH:dir` bakes in the POSIX
separator and breaks on DOS; `path add dir` does not. `path` keeps `PATH` in the
native format and compares `\` equal to `/`, so it is the recommended idiom in a
script meant to run on more than one of these platforms. See jsh.1 for the verbs.

A bare drive letter as a `cd` target (`cd C:`, meaning switch the current
drive) is a DOS-ism with no POSIX `cd` equivalent. `cd` is just `chdir` here, so
whether it switches drive is up to the libc. If a platform wants that behavior,
it belongs in that platform's `port_chdir`, not in the shared `cd`.
