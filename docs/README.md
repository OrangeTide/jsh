# jsh browser demo

A static page that runs the WASI build of jsh (`jsh.wasm`) in the browser. You
type a jsh script, it runs in a fresh WebAssembly sandbox with the script on
standard input, and its output is shown. WASI cannot start another program, so
it is a builtins-only shell: external commands report `not found`.

Each run is a fresh shell, so variables and files do not carry between runs.
Because GitHub Pages cannot send the COOP/COEP headers a `SharedArrayBuffer`
needs, there is no live interactive prompt; the page runs a whole script at
once, the way piping a script into a shell does.

## Files

- `index.html`, `style.css`, `app.js` -- the page.
- `vendor/browser_wasi_shim/` -- the WASI-to-browser bridge
  (@bjorn3/browser_wasi_shim 0.4.2, MIT / Apache-2.0), vendored unchanged.
- `jsh.wasm` -- built from `jsh.c` + `plat-wasi.c`; not committed. CI builds it;
  for local preview, `make demo` writes it here.

## Local preview

From the repository root:

```
make demo                 # builds docs/jsh.wasm with the wasi-sdk
```

Then serve this directory with any static file server (the `.wasm` must be
served with `Content-Type: application/wasm`) and open `index.html`. The page
needs a recent browser, since the setjmp/longjmp lowering uses the WebAssembly
exception-handling proposal.

Deep links: `?example=<name>` loads an example, and `?autorun` runs it on load.

## Publishing

`.github/workflows/pages.yml` builds `jsh.wasm` and deploys this directory to
GitHub Pages on a push to `main`. Enable it once under the repository's
Settings -> Pages by selecting "GitHub Actions" as the source.

## Design notes: the /bin bridge, and how far to take it

The demo build adds one import, `jsh.run`. WASI cannot spawn, so `port_spawn`
hands a command's `argv`, its three descriptors, and the shell's current
directory to that host function, and `app.js` runs a small set of file commands
(`ls`, `cat`, `touch`, `rm`, `mkdir`, `cp`, `mv`) against the shim filesystem.
The "programs" are JavaScript, not separate `.wasm` files, and the filesystem is
rebuilt on each deterministic replay, so nothing persists between runs. The
current directory has to be passed on each call because there is no long-lived
kernel here to hold it; jsh resolves its own paths through wasi-libc, which
honors `cd`, but the host `/bin` resolves paths itself and would otherwise
ignore `cd`.

A fuller "browser OS" is possible and well understood: a JS kernel owning a
process table (pid, state, cwd, env, fd table), real `.wasm` programs loaded and
cached as `WebAssembly.Module`s and run as fresh instances, an OPFS-backed
filesystem for persistence, and a worker per process using `SharedArrayBuffer`
and `Atomics.wait` for blocking reads, `waitpid`, and out-of-band termination.
The syscall ABI for that stays close to WASI preview1 with `proc_spawn` and
`proc_wait` added, the same shape as our one `jsh.run` extension.

We do not pursue that here on purpose. GitHub Pages cannot send the COOP/COEP
headers a `SharedArrayBuffer` needs, which rules out the worker model and
blocking stdin, and OPFS plus a module cache would trade the deterministic,
synchronous replay for async I/O and a much larger harness. The simple
single-threaded, whole-script model is the right fit for a static page whose job
is to show jsh, not to be an operating system. None of that lives in `jsh.c`:
jsh stays the WASI shell it already is, and only this directory's harness would
grow if the scope ever changed.
