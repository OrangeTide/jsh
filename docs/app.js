// Drive the WASI build of jsh in the browser. Each run instantiates a fresh
// jsh.wasm with the editor's text as standard input, captures standard output
// and error, and prints them. There is no persistent process: WASI has no way
// to block for interactive input on a page without SharedArrayBuffer (which
// needs COOP/COEP headers GitHub Pages does not send), so the demo runs a whole
// script at once, the same as piping a script into a shell.
//
// The WASI shim is @bjorn3/browser_wasi_shim 0.4.2, vendored under vendor/ (MIT
// / Apache-2.0; see its license files there).

import {
    WASI, WASIProcExit, OpenFile, File, PreopenDirectory,
} from "./vendor/browser_wasi_shim/index.js";

const EXAMPLES = {
    "tour": `# jsh runs entirely in your browser, compiled to WebAssembly.
# Everything here is a shell builtin; there are no external programs.

echo "hello from jsh, running in your browser"

# variables, arithmetic, and command substitution
x=6; y=7
printf 'x * y = %d\\n' $((x * y))

greeting=$(echo "well met")
echo "[$greeting]"

# a function with a local variable
greet() { local msg="hi there"; echo "$msg, $1"; }
greet world
`,
    "control flow": `# a compound command (for, while, if, case) may span several
# lines, or sit on one line with ; separating its parts.

for word in one two three
do
    echo "word: $word"
done

n=1
while [ $n -le 3 ]
do
    printf 'count %d\\n' $n
    n=$((n + 1))
done

if [ "$(echo yes)" = yes ]; then echo "the test passed"; fi

case jsh in
    j*) echo "starts with j" ;;
    *)  echo "nope" ;;
esac
`,
    "eval": `# eval joins its arguments and runs them as shell input, in the
# current shell. Quote with single quotes to defer expansion until eval runs.

name=count
eval "$name=0"          # build and run an assignment: count=0
eval 'count=$((count + 1)); count=$((count + 1))'
echo "count is $count"

# eval is handy for running text you assembled at run time
cmd='echo built at run time'
eval "$cmd"
`,
    "source (.)": `# '.' (dot) reads a file and runs it in the CURRENT shell, so
# its variables and functions stay defined afterward. Here the file is created
# first with '>', then sourced -- a round trip entirely inside the sandbox.

echo 'GREETING=hello' > lib.sh
echo 'greet() { echo "$GREETING, $1"; }' >> lib.sh

. lib.sh                # run lib.sh in this shell

echo "GREETING is $GREETING"
greet world
`,
    "path builtin": `# the 'path' builtin edits PATH by whole entries, portably
path set /usr/bin
path add /usr/local/bin
path add /usr/bin        # already present: no duplicate
path prepend /opt/bin
echo "PATH is now:"
path
`,
    "redirection": `# '> file' redirects output away from the terminal, so the
# first line below is written to a file and does NOT appear in the output;
# only the second line prints. (Reading the file back would need an external
# program, which WASI cannot run.)
echo "this line goes to a file" > saved.txt
echo "this line prints normally"
`,
    "no externals": `# WASI cannot create a process, so external commands do not run.
echo "this builtin works"
ls            # not a builtin -> reported on stderr
cat file.txt  # likewise
echo "the shell keeps going"
`,
};

const $ = (id) => document.getElementById(id);
const editor = $("script");
const consoleEl = $("console");
const runBtn = $("run");
const chipRow = $("chips");

let wasmModule = null;
let wasmError = null;

// Compile jsh.wasm once, up front.
(async () => {
    try {
        wasmModule = await WebAssembly.compileStreaming(fetch("jsh.wasm"));
    } catch (e) {
        // compileStreaming can fail on a bad MIME type; fall back to a buffer.
        try {
            const bytes = await (await fetch("jsh.wasm")).arrayBuffer();
            wasmModule = await WebAssembly.compile(bytes);
        } catch (e2) {
            wasmError = e2;
        }
    }
    if (wasmError) {
        runBtn.disabled = true;
        print("sys", "Could not load jsh.wasm: " + wasmError.message + "\n");
        print("hint",
            "This demo needs a recent browser with WebAssembly exception " +
            "handling (current Chrome, Firefox, or Safari).\n");
        return;
    }
    if (new URLSearchParams(location.search).has("autorun"))
        run();
})();

function print(cls, text) {
    const span = document.createElement("span");
    span.className = cls;
    span.textContent = text;
    consoleEl.appendChild(span);
}

function run() {
    if (!wasmModule) return;
    consoleEl.textContent = "";

    let src = editor.value;
    if (src.length && !src.endsWith("\n")) src += "\n";
    const enc = new TextEncoder();
    const dec = new TextDecoder();

    const stdin = new OpenFile(new File(enc.encode(src)));
    const stdout = new OpenFile(new File([]));
    const stderr = new OpenFile(new File([]));
    const fds = [stdin, stdout, stderr, new PreopenDirectory(".", new Map())];
    const wasi = new WASI(["jsh"], [], fds, { debug: false });

    let code = 0;
    try {
        const inst = new WebAssembly.Instance(wasmModule, {
            wasi_snapshot_preview1: wasi.wasiImport,
        });
        code = wasi.start(inst);
    } catch (e) {
        if (e instanceof WASIProcExit) {
            code = e.code;
        } else {
            print("err", "jsh crashed: " + e.message + "\n");
        }
    }

    const out = dec.decode(stdout.file.data);
    const err = dec.decode(stderr.file.data);
    if (out) print("ok", out);
    if (err) print("err", err);
    if (!out && !err) print("hint", "(no output)\n");
    print("sys", "\n[jsh exited with status " + code + "]\n");
}

// Wire up the example chips.
for (const name of Object.keys(EXAMPLES)) {
    const b = document.createElement("button");
    b.className = "chip";
    b.textContent = name;
    b.addEventListener("click", () => {
        editor.value = EXAMPLES[name];
        editor.focus();
    });
    chipRow.appendChild(b);
}

runBtn.addEventListener("click", run);
editor.addEventListener("keydown", (e) => {
    if ((e.ctrlKey || e.metaKey) && e.key === "Enter") {
        e.preventDefault();
        run();
    }
});

// Start on the example named by ?example=, else the tour.
const wanted = new URLSearchParams(location.search).get("example");
editor.value = EXAMPLES[wanted] || EXAMPLES["tour"];
