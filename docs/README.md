# jsh browser demo

A static page that runs the WASI build of jsh (`jsh.wasm`) in the browser. You
type a jsh script, it runs in a fresh WebAssembly sandbox with the script on
standard input, and its output is shown. WASI itself cannot start another
program, so the demo gives jsh a `/bin`: the real jsh utility suite, compiled to
one WebAssembly module (`box.wasm`), so `ls`, `cat`, `grep`, `wc`, `sort`,
`sed`, `cut` and the rest actually run (see the design note below). A name the
`/bin` does not carry is looked up as a file: a WebAssembly program in the
sandbox runs too, so a program built elsewhere and carried in as a file runs the
same way. The demo seeds one such program, `hello`; try `./hello there`.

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
- `box.wasm` -- the `/bin`: the cmd suite (`cmd/box.c` dispatching on `argv[0]`)
  built to one module; also not committed, also written by `make demo`.
- `hello.c` -- a sample external program, not part of jsh. `make demo` builds it
  to `hello.wasm` (not committed), which the page seeds into the sandbox to show
  a carried-in wasm program running.

## Local preview

From the repository root:

```
make demo                 # builds docs/jsh.wasm, box.wasm, hello.wasm (wasi-sdk)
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
directory to that host function. `app.js` instantiates `box.wasm` with those
arguments, sharing the shell's own terminal streams and its filesystem (a
preopen set to the shell's current directory, so a command resolves relative
paths exactly as jsh does and its writes are visible back to the shell). A name
`box` does not carry is then looked up as a file in the sandbox: if it is a
`.wasm` program, the bridge instantiates it the same way, so a program compiled
elsewhere and carried into the filesystem runs under the shell. Only a name that
is neither makes the bridge return -1, so jsh reports `not found` as it would for
any missing program. The filesystem is rebuilt on each deterministic replay, so
nothing persists between runs.

A program's bytes must be compiled to a `WebAssembly.Module` before use, and the
browser allows synchronous compilation only of tiny modules, while the host call
is synchronous; so the page compiles the `.wasm` files it knows up front and
caches each by a signature of its bytes, and the bridge instantiates the cached
module. Keying on the bytes means a copied or renamed program still runs. The
demo compiles its seeded `hello` this way; a real upload path would compile on
the way in. The program must be a WASI `command` built for the same preview1 ABI,
and, like the shell, it cannot itself spawn a further module.

The `/bin` is one module rather than one `.wasm` per utility on purpose: each
standalone utility statically links its own copy of libc and the plat seam, so
thirty of them would be some eight megabytes, while `box.wasm` carries that
shared code once and is under a megabyte. It is the same C the other jsh targets
build, so the browser runs the real `grep`, `wc`, `sort` and friends, not
JavaScript look-alikes. `sleep` is left out of the browser build: it would block
the page's single thread. Instantiating a fresh `box` instance per command keeps
each command's static state clean; pipelines and redirects work because jsh's
serial path stages them through temporary files in the shared sandbox.

A fuller "browser OS" is possible and well understood: a JS kernel owning a
process table (pid, state, cwd, env, fd table), per-utility modules run as
long-lived processes, an OPFS-backed filesystem for persistence, and a worker
per process using `SharedArrayBuffer` and `Atomics.wait` for blocking reads,
`waitpid`, and out-of-band termination. The syscall ABI for that stays close to
WASI preview1 with `proc_spawn` and `proc_wait` added, the same shape as our one
`jsh.run` extension.

We do not pursue that here on purpose. GitHub Pages cannot send the COOP/COEP
headers a `SharedArrayBuffer` needs, which rules out the worker model and
blocking stdin, and OPFS plus a module cache would trade the deterministic,
synchronous replay for async I/O and a much larger harness. The simple
single-threaded, whole-script model is the right fit for a static page whose job
is to show jsh, not to be an operating system. None of that lives in `jsh.c`:
jsh stays the WASI shell it already is, and only this directory's harness and
`cmd/box.c` carry the demo's `/bin`.
