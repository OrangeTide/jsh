# cmd -- an optional utility suite for jsh

A small coreutils-like set of programs, one C file per utility, meant to give a
jsh system something to run. They are optional: jsh builds and runs without
them, and they are not part of the shell.

## Why they live here

These utilities exist in several of Jon's projects, copied from one to the next
and re-ported by hand to each operating system's own syscall interface. jsh
already carries a platform seam for exactly this problem: `jsh.c` names no
operating system and reaches the system only through the `port_*` functions in
`../port.h`, which one `plat-<name>.c` implements per platform.

The suite reuses that seam, in two parts. Most of what a utility needs is
already in `../port.h`, the shell's seam, so the utility calls those `port_*`
functions directly: byte and descriptor I/O, opening files, reading
directories, the environment, the working directory, removing a file. The small
remainder the shell itself never needs lives in a separate extension seam,
`portx.h` (creating a directory, renaming a file, and more as the suite grows).
Keeping the two apart means a new utility never disturbs the shell: a new
primitive is added to `portx.h` and the `platx-*.c` files, not to `port.h` and
the shell's plat files.

Bringing the suite to a platform is therefore the one `plat-<plat>.c` the shell
already needs, plus a small `platx-<plat>.c` for the extension seam. The
utilities and the shared library themselves never get edited per platform. On a
hosted system both seams are thin wrappers over libc, so nothing is lost there
either.

## Layout

- `xgetopt.c`, `xgetopt.h` -- Jon's portable option parser, lifted unchanged
  from tinyserver. It keeps its own notice.
- `libcmd.c`, `libcmd.h` -- the handful of helpers every utility was otherwise
  reinventing: a basename for diagnostics, a write-all that resumes a short
  write, a one-line error reporter, a read-to-write copy loop, and a buffered
  reader (`cmd_in` with `cmd_getc` / `cmd_getline`) so a utility reads bytes or
  lines through the seam without assuming stdio. All built on the seam.
- `portx.h` -- the extension seam the shell does not have: the `portx_*`
  functions the utilities need beyond `port.h`.
- `platx-posix.c`, `platx-win32.c`, `platx-dos.c` -- the per-platform
  implementations of `portx.h`, each built alongside the shell's
  `plat-<plat>.c`.
- One `.c` per utility: `echo`, `cat`, `pwd`, `env`, `true`, `false`, `ls`,
  `rm`, `mkdir`, `mv`, `cp`, `rmdir`, `wc`, `head`, `tail`, `cut`, `stat`,
  `sleep`, `tr`, `grep`, `sed`, `hexdump`, `tee`, `cmp`, `uniq`, `seq`,
  `sort`, `mktemp`, `touch`, `ln`, `chmod`, `chown`, `chgrp`, `mknod`.

## Building

From the repository root:

```
make cmd         # builds each utility into cmd/<name> for the host
```

Each utility is `cmd/<name>.c` plus `cmd/libcmd.c` and `cmd/xgetopt.c`, linked
with `plat-posix.c`, `cmd/platx-posix.c`, and the host's `FLAGS_posix`. To run
them from jsh, put this directory on PATH:

```
PATH=.../jsh/cmd
ls -a | cat
```

Cross-build the suite for another platform with `make cmd-<plat>`, which puts
the binaries in `cmd/<plat>/`:

```
make cmd-win32     # mingw-w64, runs under wine
make cmd-dos       # Open Watcom (needs WATCOM set), runs under dosbox
make cmd-wasi      # wasi-sdk clang (needs WASI_SDK), runs under wasmtime
```

A cross build links `plat-<plat>.c` (the shell's own plat file) with
`cmd/platx-<plat>.c` and the shared library. `ls` needs the directory reader,
`port_opendir`/`port_readdir`, which the shell enables only where it globs
(`PORT_HAVE_GLOB`); the Win32 and DOS shells do not, so each plat file carries
the reader in a `#ifdef PORT_HAVE_GLOB` block that is inert for the shell, and
the cmd build turns the flag on. The WASI shell already globs, so there the flag
is simply redundant. The directory reader is the one place the utilities reach
back into the shell's seam for something its default build left out; everything
else they need beyond `port.h` is in `portx.h`.

The WASI build makes each utility a standalone `.wasm`, so a WASI image or a
hobby OS can stage the suite as its `/bin` (point `CMDDIR` there with
`make install-cmd`). The browser demo in `docs/` does not use these; it keeps
its own small JavaScript `/bin`, because its builtins-only shell cannot spawn an
external program. On WASI, which exposes no permission bits, `stat` and `ls -l`
report a mode of zero, as `portx.h` allows for a platform without permissions.

## Testing

Each build has its own smoke test that runs the utilities themselves rather than
the shell (the shell's own `make test` does not reach them):

```
make test-cmd-posix     # the host build, run directly
make test-cmd-win32     # builds cmd-win32, runs it under wine
make test-cmd-dos       # builds cmd-dos, runs it under dosbox
make test-cmd-wasi      # builds cmd-wasi, runs it under wasmtime
```

The cross tests drive the whole suite against fixed inputs and check the output
and the filesystem effects: the byte and line counts, cut and head and tail,
grep and sed and tr and sort, the directory reader (`ls`), `stat`, and the
extension-seam mutators (`mkdir`, `mv`, `cp`, `rm`, `rmdir`, `sleep`, `touch`,
and `ln` where built). The host test, `test-cmd-posix`, covers the utilities no
cross target builds: `chmod`, `chown`, `chgrp`, `mknod`, and the links. All skip
cleanly when the toolchain or the emulator is missing. The DOS test works around
two dosbox COMMAND.COM quirks:
it runs the utilities by bare name because a typed `name.exe` is mis-tokenized,
and it copies `echo`, `mkdir` and `rmdir` under non-clashing names because those
are COMMAND.COM builtins that would otherwise shadow the externals.

Installing them is opt-in and separate from the shell, so `make install` never
puts a second `ls` or `cat` on a hosted system:

```
make install-cmd        # into $(CMDDIR), default $(PREFIX)/libexec/jsh
make uninstall-cmd
```

`CMDDIR` is a directory of their own, off the default PATH, so they do not
shadow the system's tools; put it on PATH (or jsh's PATH) to use them, or point
`CMDDIR` at a hobby OS or WASI image's own `/bin`.

## Which seam each utility uses

From `port.h` (the shell seam): `echo`, `cat`, `pwd`, `env`, `true`, `false`
use the byte, file and environment primitives; `ls` adds the directory reader;
`rm` adds `port_remove`; `cp`, `wc`, `head`, `tail`, `cut`, `tr`, `grep`, `sed`,
`hexdump`, `tee`, `cmp`, `uniq`, `seq` and `sort` add nothing beyond the file
and byte primitives (they read through `libcmd`'s buffered reader); `mktemp`
uses the temp-name primitive `port_tmpname`. `grep` and `sed` match a fixed
string, not a regular expression.

From `portx.h` (the extension seam): `mkdir` uses `portx_mkdir`, `mv` uses
`portx_rename`, `rmdir` uses `portx_rmdir`, `stat` and `ls -l` use `portx_stat`
(a richer file-stat than the shell's `port_filestat`, which returns only a
predicate bitmask for the test builtin), `sleep` uses `portx_sleep`, `touch`
uses `portx_touch`, `ln` uses `portx_link`/`portx_symlink`, `chmod` uses
`portx_chmod`, `chown` and `chgrp` use `portx_chown`, and `mknod` uses
`portx_mknod`. The shell's `port_remove` unlinks a file and will not remove a
directory, so directory removal is the utilities' own. `libcmd` renders a mode
string ("drwxr-xr-x") and a UTC "YYYY-MM-DD HH:MM" time from a `portx_stat`, so
both utilities format the same way with no locale or timezone.

Not every platform can offer every utility, so the suite builds only the ones a
platform supports (the Makefile's per-platform `CMDS` lists). `touch` builds
everywhere; `ln` needs links, so it builds on POSIX and WASI; `chmod`, `chown`,
`chgrp` and `mknod` need a POSIX permission, ownership and node model, so they
build on POSIX only. `chown` and `chgrp` take a numeric id (no name lookup), and
device nodes from `mknod` need privilege even there.

## Startup

Each utility calls `port_init()` first thing in `main`, exactly as the shell
does. On a host where the standard descriptors start in text mode (Win32, DOS),
this puts them in binary mode, so a utility's output is byte-clean (plain `\n`,
no `\r`) and matches a Unix build. It is a no-op where the libc is already byte
clean. The two pure-status utilities, `true` and `false`, do no I/O and skip it.

## Adding more

A new utility that needs a primitive neither seam has adds it to `portx.h` and
each `platx-*.c`, and the shell and its plat files stay untouched. That is the
point of the split: the suite grows without ever touching jsh. A new utility
calls `port_init()` first, like the rest.

## Limits

These are small utilities, not GNU coreutils. `cut`, `grep` and `sed` read a
line into a fixed buffer (8 KB) and truncate a longer one. `tail` reads the
input through a fixed window (64 KB), so with more input than that it prints the
last N lines that fall within the final window. `cp` and `mv` take one source
and one destination; they do not operate on directories or preserve mode and
times. `grep` and `sed` match a fixed string, not a regular expression; `sed`
does only the `s///` substitution. `tr` reads standard input only. `sort` holds
every line in memory (heap), so it is the one utility without a fixed working
set; `seq` works in whole integers. `mktemp` creates the file so the name is
reserved, but relies on the platform's temp directory being writable.
