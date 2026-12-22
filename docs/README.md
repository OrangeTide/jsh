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
