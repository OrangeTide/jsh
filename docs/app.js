// An interactive jsh session in the browser, from the WASI build of jsh.
//
// WASI cannot block a page for input without SharedArrayBuffer, which needs
// COOP/COEP headers GitHub Pages does not send. So the session is kept by
// replay: every command the user runs is appended to the session script, the
// whole script is fed to a fresh jsh.wasm (run with -i, so jsh prompts even
// though its input is not a terminal), and only the output beyond the previous
// run is shown. jsh's builtins are deterministic (even $$ is a fixed 42 here),
// so replaying the earlier commands rebuilds the same variables, functions and
// state, and the session feels live without any special headers.
//
// The terminal is one text buffer, written the way a cooked tty would be: jsh's
// standard output and standard error share one stream so they interleave in the
// order jsh wrote them (PS1 and PS2 among them, since -i sends the prompts to
// standard error), and the page splices in each typed command right after the
// prompt that invited it. So the real shell supplies the prompts: setting PS1
// or PS2 changes what the next line shows.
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
const psSpan = $("ps");

let wasmModule = null;
let wasmError = null;

// The live session: the commands run so far, the merged output the last replay
// produced (so a new command's output is the part beyond it), and the prompt
// jsh is currently showing. PS2_DEFAULT is the built-in continuation prompt; a
// custom PS2 is left to jsh and simply shown as part of the output.
const PS1_DEFAULT = "$ ";
const PS2_DEFAULT = "> ";
let sessionScript = "";
let prevMerged = "";
let curPS1 = PS1_DEFAULT;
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
        appendSys("Could not load jsh.wasm: " + wasmError.message);
        const hint = document.createElement("div");
        hint.className = "hint";
        hint.textContent =
            "This demo needs a recent browser with WebAssembly exception " +
            "handling (current Chrome, Firefox, or Safari).";
        transcript.appendChild(hint);
        return;
    }
    // Seed the live prompt from jsh itself (an empty session shows just PS1).
    prevMerged = runSession(sessionScript).merged;
    curPS1 = trailingPrompt(sessionScript, prevMerged) || PS1_DEFAULT;
    setPrompt(curPS1);
    appendSys("jsh - a live shell session. Type a command and press Enter.");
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

// Run the whole session script in a fresh jsh.wasm, returning jsh's output and
// exit status. Standard output and standard error share one OpenFile, so its
// two streams land in one buffer in write order, the way a terminal shows them.
// jsh runs with -i, so it writes PS1 and PS2 even though stdin is not a tty.
function runSession(script) {
    const enc = new TextEncoder();
    const dec = new TextDecoder();
    const stdin = new OpenFile(new File(enc.encode(script)));
    const console = new OpenFile(new File([]));  /* stdout and stderr both */
    const fds = [stdin, console, console, new PreopenDirectory(".", new Map())];
    const wasi = new WASI(["jsh", "-i"], [], fds, { debug: false });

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
            return { merged: "jsh crashed: " + e.message + "\n", code: 1 };
    }
    return { merged: dec.decode(console.file.data), code };
}

// The live prompt jsh shows at the end of a session: run it again with one more
// blank line, so jsh prints exactly one further PS1, and that added text is the
// current prompt. An empty string means jsh exited and shows no prompt.
function trailingPrompt(script, merged) {
    return runSession(script + "\n").merged.slice(merged.length);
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

// Append a system note (not shell output) to the transcript, as its own block.
function appendSys(text) {
    const div = document.createElement("div");
    div.className = "sys";
    div.textContent = text;
    transcript.appendChild(div);
    term.scrollTop = term.scrollHeight;
}

// A prompt span, so prompts read a little apart from what follows them. The ps
// class preserves the prompt's spaces (white-space: pre), so "$ " keeps its gap.
function makePrompt(text) {
    const ps = document.createElement("span");
    ps.className = "ps";
    ps.textContent = text;
    return ps;
}

// Set the live prompt shown on the input row.
function setPrompt(text) {
    psSpan.textContent = text;
}

// Commit one finished command to the transcript, the way a cooked tty shows it:
// the prompt that invited it, the command the user typed (continuation lines
// under a PS2 prompt), then jsh's output. jsh also wrote a PS2 to the shared
// stream before each continuation line it read; those sit at the front of chunk
// with no output between them, so drop one per continuation line we render.
function commitTurn(prompt1, cmd, chunk) {
    const div = document.createElement("div");
    div.className = "out";
    const lines = cmd.split("\n");
    div.appendChild(makePrompt(prompt1));
    div.appendChild(document.createTextNode(lines[0] + "\n"));
    let rest = chunk;
    for (let i = 1; i < lines.length; i++) {
        div.appendChild(makePrompt(PS2_DEFAULT));
        div.appendChild(document.createTextNode(lines[i] + "\n"));
        if (rest.startsWith(PS2_DEFAULT))
            rest = rest.slice(PS2_DEFAULT.length);
    }
    if (rest)
        div.appendChild(document.createTextNode(rest));
    transcript.appendChild(div);
    term.scrollTop = term.scrollHeight;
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

    const prompt1 = curPS1;
    sessionScript += cmd + "\n";
    const { merged, code } = runSession(sessionScript);
    const diff = suffix(prevMerged, merged);
    prevMerged = merged;

    // The diff is this command's output followed by the next prompt jsh wrote;
    // split that prompt off so it becomes the live one. An empty next prompt
    // means jsh exited (exit, or an error that ended the shell).
    const next = trailingPrompt(sessionScript, merged);
    const chunk = (next && diff.endsWith(next))
        ? diff.slice(0, diff.length - next.length)
        : diff;

    commitTurn(prompt1, cmd, chunk);

    if (next === "") {
        ended = true;
        curPS1 = "";
        setPrompt("");
        appendSys("[session ended with status " + code +
            " - press Reset to start a new one]");
        input.disabled = true;
    } else {
        curPS1 = next;
        setPrompt(next);
    }

    input.value = "";
    fitInput();
    input.focus();
}

function reset() {
    sessionScript = "";
    prevMerged = runSession(sessionScript).merged;
    curPS1 = PS1_DEFAULT;
    ended = false;
    history.length = 0;
    histPos = 0;
    transcript.textContent = "";
    input.disabled = false;
    input.value = "";
    setPrompt(curPS1);
    fitInput();
    appendSys("jsh - a fresh session.");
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
