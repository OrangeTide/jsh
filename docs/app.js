// An interactive jsh session in the browser, from the WASI build of jsh.
//
// WASI cannot block a page for input without SharedArrayBuffer, which needs
// COOP/COEP headers GitHub Pages does not send. So the session is kept by
// replay: every command the user runs is appended to the session script, the
// whole script is fed to a fresh jsh.wasm, and only the output beyond the
// previous run is shown. jsh's builtins are deterministic (even $$ is a fixed
// 42 here), so replaying the earlier commands rebuilds the same variables,
// functions and state, and the session feels live without any special headers.
//
// The WASI shim is @bjorn3/browser_wasi_shim 0.4.2, vendored under vendor/ (MIT
// / Apache-2.0; see its license files there).

import {
    WASI, WASIProcExit, OpenFile, File, PreopenDirectory,
} from "./vendor/browser_wasi_shim/index.js";

// Each entry is loaded into the prompt when its chip is clicked; the user then
// presses Enter to run it. They lean on state left by earlier commands.
const EXAMPLES = {
    "tour": `echo "hello from jsh, compiled to WebAssembly"
x=6; y=7
printf 'x * y = %d\\n' $((x * y))
greet() { echo "hi, $1"; }
greet world`,
    "a loop": `for word in one two three
do
    echo "word: $word"
done`,
    "if/case": `n=$(echo 7)
if [ $n -gt 5 ]; then echo "$n is big"; else echo "$n is small"; fi
case $n in
    [0-9]) echo "one digit" ;;
    *)     echo "more" ;;
esac`,
    "eval": `eval 'count=0; count=$((count + 1)); count=$((count + 1))'
echo "count is now $count"`,
    "source (.)": `echo 'hello() { echo "hello, $1"; }' > lib.sh
. lib.sh
hello world`,
    "variables": `greeting="well met"
echo "[$greeting]"
echo "pid is $$, args $#"`,
    "no externals": `echo "builtins work"
ls          # not a builtin, so: reported on stderr
echo "the shell keeps going"`,
};

const $ = (id) => document.getElementById(id);
const transcript = $("transcript");
const input = $("input");
const term = $("term");
const chipRow = $("chips");
const resetBtn = $("reset");

let wasmModule = null;
let wasmError = null;

// The live session: the commands run so far, and the output the last replay
// produced (so a new command's output is the part beyond it).
let sessionScript = "";
let prevOut = "";
let prevErr = "";
let ended = false;

// Command recall with the arrow keys.
const history = [];
let histPos = 0;

// Compile jsh.wasm once, up front.
(async () => {
    try {
        wasmModule = await WebAssembly.compileStreaming(fetch("jsh.wasm"));
    } catch (e) {
        try {
            const bytes = await (await fetch("jsh.wasm")).arrayBuffer();
            wasmModule = await WebAssembly.compile(bytes);
        } catch (e2) {
            wasmError = e2;
        }
    }
    if (wasmError) {
        input.disabled = true;
        println("sys", "Could not load jsh.wasm: " + wasmError.message);
        println("hint",
            "This demo needs a recent browser with WebAssembly exception " +
            "handling (current Chrome, Firefox, or Safari).");
        return;
    }
    println("sys", "jsh \u2014 a live shell session. Type a command and press Enter.");
    input.focus();

    // ?example=NAME loads an example; add &autorun to run it at once.
    const q = new URLSearchParams(location.search);
    const name = q.get("example");
    if (name && EXAMPLES[name]) {
        input.value = EXAMPLES[name];
        fitInput();
        if (q.has("autorun"))
            submit();
    }
})();

// Run the whole session script in a fresh jsh.wasm, returning its captured
// output, error and exit status.
function runSession(script) {
    const enc = new TextEncoder();
    const dec = new TextDecoder();
    const stdin = new OpenFile(new File(enc.encode(script)));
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
        if (e instanceof WASIProcExit)
            code = e.code;
        else
            return { out: "", err: "jsh crashed: " + e.message + "\n", code: 1 };
    }
    return {
        out: dec.decode(stdout.file.data),
        err: dec.decode(stderr.file.data),
        code,
    };
}

// The part of b beyond the common prefix it shares with a. With deterministic
// replay a is a prefix of b, so this is just the new command's output.
function suffix(a, b) {
    if (b.startsWith(a))
        return b.slice(a.length);
    let i = 0;
    while (i < a.length && i < b.length && a[i] === b[i]) i++;
    return b.slice(i);
}

// Append one transcript block of class cls. Each block is its own element, so
// they stack without a trailing newline leaving a blank row; pre-wrap on the
// transcript keeps the newlines inside multi-line output.
function println(cls, text) {
    const div = document.createElement("div");
    div.className = cls;
    div.textContent = text;
    transcript.appendChild(div);
    term.scrollTop = term.scrollHeight;
}

// Echo a command into the transcript, a "$ " before the first line and a "> "
// before any continuation lines, the way the shell's PS1/PS2 prompts read.
function echoCommand(cmd) {
    const div = document.createElement("div");
    div.className = "entry";
    cmd.split("\n").forEach((line, i) => {
        if (i > 0)
            div.appendChild(document.createTextNode("\n"));
        const ps = document.createElement("span");
        ps.className = "ps";
        ps.textContent = i === 0 ? "$ " : "> ";
        div.appendChild(ps);
        div.appendChild(document.createTextNode(line));
    });
    transcript.appendChild(div);
    term.scrollTop = term.scrollHeight;
}

function firstWord(cmd) {
    return cmd.trim().split(/\s+/)[0] || "";
}

function submit() {
    if (ended || !wasmModule)
        return;
    const cmd = input.value.replace(/\n+$/, "");
    if (cmd.trim() === "") {
        input.value = "";
        fitInput();
        return;
    }

    history.push(cmd);
    histPos = history.length;

    echoCommand(cmd);
    sessionScript += cmd + "\n";

    const { out, err, code } = runSession(sessionScript);
    const newOut = suffix(prevOut, out);
    const newErr = suffix(prevErr, err);
    prevOut = out;
    prevErr = err;
    if (newOut) println("ok", newOut.replace(/\n$/, ""));
    if (newErr) println("err", newErr.replace(/\n$/, ""));

    if (firstWord(cmd) === "exit") {
        ended = true;
        println("sys", "[session ended with status " + code +
            " \u2014 press Reset to start a new one]");
        input.disabled = true;
    }

    input.value = "";
    fitInput();
    input.focus();
}

function reset() {
    sessionScript = "";
    prevOut = "";
    prevErr = "";
    ended = false;
    history.length = 0;
    histPos = 0;
    transcript.textContent = "";
    input.disabled = false;
    input.value = "";
    fitInput();
    println("sys", "jsh \u2014 a fresh session.");
    input.focus();
}

// Grow the prompt box to fit a multi-line command, back to one row otherwise.
function fitInput() {
    input.style.height = "auto";
    input.style.height = input.scrollHeight + "px";
}

// Wire up the example chips: a click loads the example into the prompt.
for (const name of Object.keys(EXAMPLES)) {
    const b = document.createElement("button");
    b.className = "chip";
    b.textContent = name;
    b.addEventListener("click", () => {
        input.value = EXAMPLES[name];
        fitInput();
        input.focus();
    });
    chipRow.appendChild(b);
}

resetBtn.addEventListener("click", reset);
term.addEventListener("click", (e) => {
    if (window.getSelection().isCollapsed && e.target.tagName !== "TEXTAREA")
        input.focus();
});

input.addEventListener("input", fitInput);
input.addEventListener("keydown", (e) => {
    if (e.key === "Enter" && !e.shiftKey) {
        e.preventDefault();
        submit();
        return;
    }
    // Arrow-key history, only when not editing a multi-line command.
    if ((e.key === "ArrowUp" || e.key === "ArrowDown") &&
        input.value.indexOf("\n") === -1 && history.length) {
        if (e.key === "ArrowUp" && histPos > 0) {
            histPos--;
        } else if (e.key === "ArrowDown" && histPos < history.length) {
            histPos++;
        } else {
            return;
        }
        e.preventDefault();
        input.value = histPos < history.length ? history[histPos] : "";
        fitInput();
    }
});
