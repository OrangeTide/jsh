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

The suite reuses that seam. Each utility and the shared library call `port_*`,
not libc, so bringing the whole suite to a platform is the same one file the
shell already needs: its `plat-<plat>.c`. Write that once and the shell and
every utility build against it. On a hosted system the seam is a thin wrapper
over libc, so nothing is lost there either.

## Layout

- `xgetopt.c`, `xgetopt.h` -- Jon's portable option parser, lifted unchanged
  from tinyserver. It keeps its own notice.
- `libcmd.c`, `libcmd.h` -- the handful of helpers every utility was otherwise
  reinventing: a basename for diagnostics, a write-all that resumes a short
  write, a one-line error reporter, and a read-to-write copy loop. All built on
  the seam.
- One `.c` per utility: `echo`, `cat`, `pwd`, `env`, `true`, `false`, `ls`,
  `rm`.

## Building

From the repository root:

```
make cmd         # builds each utility into cmd/<name> for the host
```

Each utility is `cmd/<name>.c` plus `cmd/libcmd.c` and `cmd/xgetopt.c`, linked
with `plat-posix.c` and the host's `FLAGS_posix`. To run them from jsh, put this
directory on PATH:

```
PATH=.../jsh/cmd
ls -a | cat
```

`ls` needs the directory-reading seam (`port_opendir`/`port_readdir`), so it
builds only where the platform sets `PORT_HAVE_GLOB`.

## What the seam already covers, and what it does not

The present utilities need only what the seam already exposes: `port_read`,
`port_write`, `port_open_read`, `port_close`, `port_getcwd`, `port_environ`,
`port_opendir`/`port_readdir`/`port_closedir`, and `port_remove`.

Utilities worth adding next split into two groups.

Need no seam change (just more C): `cp` (open read, open write, copy), `rmdir`
(remove with a directory check through `port_filestat`), `wc`, `head`, `tail`,
and `cut`.

Need a small seam addition, to be designed when we get there: `mv`
(`port_rename`), `mkdir` (`port_mkdir`), `sleep` (`port_sleep`), and a long
`ls -l` or a `stat` (a richer file-stat that reports size, mode and mtime,
where `port_filestat` reports only a predicate bitmask today). Each of these
grows `port.h` and every `plat-*.c`, so they are a deliberate step, not a
drive-by.
