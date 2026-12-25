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
    WASI, WASIProcExit, OpenFile, File, Directory, PreopenDirectory,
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
    "files": `mkdir notes
echo "first note"  > notes/one.txt
echo "second note" > notes/two.txt
ls notes
cat notes/*.txt`,
    "a .wasm program": `ls
./hello built outside jsh`,
};

const $ = (id) => document.getElementById(id);
const transcript = $("transcript");
const input = $("input");
const term = $("term");
const chipRow = $("chips");
const resetBtn = $("reset");
const psSpan = $("ps");

let wasmModule = null;
let boxModule = null;
let wasmError = null;

// Programs the sandbox can run beyond box's built-in /bin: any .wasm file in the
// filesystem. A WASI module must be compiled to a Module before it can be
// instantiated, and the browser forbids compiling all but tiny modules
// synchronously, while the host call that runs a command is synchronous. So a
// program's bytes are compiled up front and cached by a signature of those
// bytes; run() then instantiates the cached Module synchronously. sampleBytes
// holds the demo's seeded example program (docs/hello.wasm), kept so each replay
// can seed it into a fresh filesystem.
let sampleBytes = null;
const userModules = new Map();

// A cheap content signature: length plus the first and last few bytes. Enough to
// tell the demo's programs apart and to match a file to its compiled Module.
function sigOf(b) {
    const hex = (i) => (b[i] || 0).toString(16).padStart(2, "0");
    let s = b.length + ":";
    for (let i = 0; i < 8 && i < b.length; i++) s += hex(i);
    s += ":";
    for (let i = Math.max(0, b.length - 8); i < b.length; i++) s += hex(i);
    return s;
}

// Does b begin with the WebAssembly magic number "\0asm"?
function isWasm(b) {
    return b && b.length >= 4 &&
        b[0] === 0x00 && b[1] === 0x61 && b[2] === 0x73 && b[3] === 0x6d;
}

// Compile bytes to a Module and cache it under their signature, so run() can
// instantiate it synchronously later. A buffer that will not compile is skipped.
async function registerWasm(bytes) {
    const k = sigOf(bytes);
    if (!userModules.has(k)) {
        try {
            userModules.set(k, await WebAssembly.compile(bytes));
        } catch (e) {
            return null;
        }
    }
    return k;
}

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

// Compile a .wasm to a Module, trying the streaming path first.
async function compileWasm(url) {
    try {
        return await WebAssembly.compileStreaming(fetch(url));
    } catch (e) {
        return await WebAssembly.compile(await (await fetch(url)).arrayBuffer());
    }
}

// Compile jsh.wasm and the /bin box.wasm once, up front. box is optional: if it
// fails to load the shell still runs and externals report "not found".
(async () => {
    try {
        wasmModule = await compileWasm("jsh.wasm");
    } catch (e2) {
        wasmError = e2;
    }
    try {
        boxModule = await compileWasm("box.wasm");
    } catch (e) {
        boxModule = null;
    }
    // The seeded sample program; optional, like box. Compile it up front so the
    // synchronous host call can instantiate it, and keep its bytes for seeding.
    try {
        const buf = await (await fetch("hello.wasm")).arrayBuffer();
        sampleBytes = new Uint8Array(buf);
        await registerWasm(sampleBytes);
    } catch (e) {
        sampleBytes = null;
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

// The demo's /bin is one multi-call WebAssembly module, box.wasm, built from the
// very same C utilities as every other jsh target (cmd/box.c dispatching on the
// name). jsh's WASI build cannot spawn, so port_spawn calls the host function
// "jsh.run" this builds; run() instantiates box against the shell's own
// filesystem and terminal, so the real ls, cat, grep, wc, sort and the rest act
// on the sandbox the shell sees. A name box does not carry makes run() return
// -1, and jsh reports "not found", exactly as a missing program would. The
// filesystem lives only for one replay, and the whole session replays each
// time, so the files a command makes are rebuilt deterministically next time.
//
// box resolves a relative path against a preopen set to the shell's current
// directory, so it honors cd; absolute paths are not used by the examples and
// are left unsupported. A redirect (cmd < file) is passed through as the child's
// standard input; a bare standard input is left empty so a filter does not read
// the replayed session script.
//
// A command that box does not carry is then looked up as a file in the sandbox:
// if it is a .wasm program (its bytes begin with the wasm magic) and was
// compiled to a Module up front, it runs the same way, as a child sharing the
// shell's terminal and directory. That is how a program built elsewhere and
// carried into the filesystem runs here; the demo seeds one such program,
// "hello". Only a name that is neither a box applet nor a wasm file makes run()
// return -1, so jsh reports "not found".
const BOX_APPLETS = new Set([
    "echo", "cat", "pwd", "env", "true", "false", "ls", "rm", "mkdir", "mv",
    "cp", "rmdir", "wc", "head", "tail", "cut", "stat", "touch", "ln", "tr",
    "grep", "sed", "hexdump", "tee", "cmp", "uniq", "seq", "sort", "mktemp",
]);

function makeBin(wasi) {
    const dec = new TextDecoder();
    const enc = new TextEncoder();
    let mem = null;

    const cstr = (ptr) => {
        const b = new Uint8Array(mem.buffer);
        let e = ptr;
        while (b[e] !== 0) e++;
        return dec.decode(b.subarray(ptr, e));
    };
    const argvOf = (ptr, argc) => {
        const dv = new DataView(mem.buffer);
        const a = [];
        for (let i = 0; i < argc; i++)
            a.push(cstr(dv.getUint32(ptr + i * 4, true)));
        return a;
    };
    const root = () => wasi.fds[3].dir;		// the preopened Directory
    const split = (path) => path.split("/").filter((p) => p !== "" && p !== ".");

    // The Directory at an absolute logical path ("/" is the preopen root),
    // falling back to the root if any component is missing so a child always
    // starts somewhere sane. box's "." preopen is set from this, so a command
    // resolves relative paths against the shell's current directory.
    const dirAt = (parts) => {
        let dir = root();
        for (const p of parts) {
            const e = dir.contents.get(p);
            if (!(e instanceof Directory))
                return root();
            dir = e;
        }
        return dir;
    };

    // The File at a path, resolved against the shell's cwd (or the root for an
    // absolute path), or null if it is not a plain file.
    const fileAt = (path, cwdParts) => {
        const parts = split(path);
        if (parts.length === 0)
            return null;
        const base = parts[parts.length - 1];
        const dirParts = (path.startsWith("/") ? [] : cwdParts)
            .concat(parts.slice(0, -1));
        const e = dirAt(dirParts).contents.get(base);
        return (e instanceof File) ? e : null;
    };

    const run = (argvPtr, argc, fd0, fd1, fd2, cwdPtr) => {
        const argv = argvOf(argvPtr, argc);
        const name = argv[0].split("/").pop();
        const cwdParts = split(cwdPtr ? cstr(cwdPtr) : "");
        const cwdDir = dirAt(cwdParts);
        const out = fd1 < 0 ? 1 : fd1, err = fd2 < 0 ? 2 : fd2;
        // Share jsh's terminal streams, and for a redirect its open file; a bare
        // standard input is left empty so a filter does not read the session
        // script. The "." preopen is the shell's cwd, so paths resolve as jsh's.
        const stdin = (fd0 >= 3 && wasi.fds[fd0]) ? wasi.fds[fd0]
            : new OpenFile(new File([]));

        // Instantiate a compiled Module as a child sharing the shell's terminal
        // and current directory, and return its exit status.
        const launch = (module) => {
            const fds = [
                stdin, wasi.fds[out], wasi.fds[err],
                new PreopenDirectory(".", cwdDir.contents),
            ];
            const child = new WASI(argv, [], fds, { debug: false });
            try {
                const inst = new WebAssembly.Instance(module, {
                    wasi_snapshot_preview1: child.wasiImport,
                });
                return child.start(inst) | 0;
            } catch (e) {
                if (e instanceof WASIProcExit)
                    return e.code;
                wasi.fds[err].fd_write(enc.encode(name + ": " + e.message + "\n"));
                return 1;
            }
        };

        // A built-in utility from box's /bin.
        if (boxModule && BOX_APPLETS.has(name))
            return launch(boxModule);
        // Otherwise a wasm program sitting in the sandbox filesystem, compiled to
        // a Module up front (it cannot be compiled synchronously here).
        const file = fileAt(argv[0], cwdParts);
        if (file && isWasm(file.data)) {
            const mod = userModules.get(sigOf(file.data));
            if (mod)
                return launch(mod);
            wasi.fds[err].fd_write(
                enc.encode(name + ": wasm program not loaded in this demo\n"));
            return 1;
        }
        return -1;			// unknown command: jsh says "not found"
    };
    return { run, setMemory: (m) => { mem = m; } };
}

// A fresh starting filesystem for each replay: a few small text files so the
// real utilities (ls, cat, wc, sort, grep) have something to act on from the
// start. Names avoid those the examples create (notes/, lib.sh). The map is
// rebuilt each run, so the sandbox is identical every replay.
function initialFS() {
    const enc = new TextEncoder();
    const f = (s) => new File(enc.encode(s));
    const m = new Map([
        ["README", f(
            "jsh, compiled to WebAssembly, running in your browser.\n" +
            "Its /bin is the real jsh utility suite, built to one wasm module.\n" +
            "Try: ls; cat README; wc poem.txt; sort fruits.txt; " +
            "grep -c an fruits.txt\n")],
        ["fruits.txt", f("banana\napple\ncherry\napple\nbanana\ndate\n")],
        ["poem.txt", f(
            "the sea is calm tonight\n" +
            "the tide is full the moon lies fair\n" +
            "upon the straits\n")],
    ]);
    // A sample external program carried in as a file: a WASI module the shell can
    // run (try "./hello there"). Its bytes are copied so a replay cannot mutate
    // the shared buffer the module was compiled from.
    if (sampleBytes)
        m.set("hello", new File(sampleBytes.slice()));
    return m;
}

// Run the whole session script in a fresh jsh.wasm, returning jsh's output and
// exit status. Standard output and standard error share one OpenFile, so its
// two streams land in one buffer in write order, the way a terminal shows them.
// jsh runs with -i, so it writes PS1 and PS2 even though stdin is not a tty.
function runSession(script) {
    const enc = new TextEncoder();
    const dec = new TextDecoder();
    const stdin = new OpenFile(new File(enc.encode(script)));
    const console = new OpenFile(new File([]));  /* stdout and stderr both */
    const fds = [stdin, console, console, new PreopenDirectory(".", initialFS())];
    const wasi = new WASI(["jsh", "-i"], [], fds, { debug: false });
    const bin = makeBin(wasi);

    let code = 0;
    try {
        const inst = new WebAssembly.Instance(wasmModule, {
            wasi_snapshot_preview1: wasi.wasiImport,
            jsh: { run: bin.run },
        });
        bin.setMemory(inst.exports.memory);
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

// Is cmd a complete command in the context of the session so far? Append a
// probe command after it; the probe runs only when cmd is complete. When cmd
// leaves a compound open, the probe is read as part of it and never runs, so
// its mark is absent. This tells a multi-line entry where one command ends and
// the next begins, the way a terminal's PS2 does, without matching error text.
function isComplete(cmd) {
    const MARK = "\u0001";
    const { merged } = runSession(sessionScript + cmd + "\necho '" + MARK + "'\n");
    return merged.indexOf(MARK) !== -1;
}

// Run one command as a terminal turn: append it to the session, replay, show
// its output under the prompt that invited it, and update the live prompt.
function runTurn(cmd) {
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
}

function submit() {
    if (ended || !wasmModule)
        return;
    const raw = input.value.replace(/\n+$/, "");
    if (raw.trim() === "") {
        input.value = "";
        fitInput();
        return;
    }
    input.value = "";
    fitInput();
    history.push(raw);
    histPos = history.length;

    // A multi-line entry may hold several commands or one compound spanning
    // lines. Run each complete command as its own turn, so separate statements
    // each get their own prompt and a compound stays a single turn. The last
    // line always closes the current group, even if it leaves a compound open
    // (then the turn shows the shell's error, as submitting it alone would).
    const lines = raw.split("\n");
    let group = [];
    for (let i = 0; i < lines.length && !ended; i++) {
        group.push(lines[i]);
        if (i === lines.length - 1 || isComplete(group.join("\n"))) {
            runTurn(group.join("\n"));
            group = [];
        }
    }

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

// Ctrl-C: abandon the line being typed. The terminal echoes it with a ^C and
// gives a fresh prompt; nothing runs, so the shell's state and $? are untouched.
function cancelLine() {
    const div = document.createElement("div");
    div.className = "out";
    div.appendChild(makePrompt(curPS1));
    div.appendChild(document.createTextNode(input.value + "^C\n"));
    transcript.appendChild(div);
    term.scrollTop = term.scrollHeight;
    input.value = "";
    fitInput();
    histPos = history.length;
}

// Ctrl-D on an empty line: end of input, so the shell's stdin closes and the
// session ends, the way typing Ctrl-D at a real prompt would.
function endByEof() {
    ended = true;
    curPS1 = "";
    setPrompt("");
    appendSys("[end of input - press Reset to start a new session]");
    input.disabled = true;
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
    // Ctrl-C abandons the current line; Ctrl-D on an empty line ends the
    // session. Leave Ctrl-C with a selection alone, so copying still works.
    if (e.ctrlKey && (e.key === "c" || e.key === "C")) {
        // Let Ctrl-C copy a selection, in the transcript or in the input box;
        // only a bare Ctrl-C with nothing selected abandons the line.
        const inInput = input.selectionStart !== input.selectionEnd;
        if (window.getSelection().isCollapsed && !inInput) {
            e.preventDefault();
            cancelLine();
        }
        return;
    }
    if (e.ctrlKey && (e.key === "d" || e.key === "D")) {
        if (input.value === "") {
            e.preventDefault();
            endByEof();
        }
        return;
    }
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
