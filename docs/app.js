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

// The demo's /bin. jsh's WASI build cannot spawn, so port_spawn calls the host
// function "jsh.run" this builds; it runs a small set of file commands against
// the sandbox filesystem (the preopened directory) and writes to the command's
// descriptors, resolving relative paths against the shell's current directory,
// which port_spawn passes as the last argument. A command it does not know
// returns -1, and jsh reports "not found", exactly as a missing program would.
// The filesystem lives only for one
// replay, and the whole session replays each time, so the files a command makes
// are rebuilt deterministically on the next command.
function makeBin(wasi) {
    const enc = new TextEncoder();
    const dec = new TextDecoder();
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
    const put = (fd, s) => wasi.fds[fd].fd_write(enc.encode(s));
    const base = (p) => p.split("/").pop();

    // The shell's current directory, set per command from the cwd the WASI port
    // passes to run(). jsh resolves paths through wasi-libc, which honors cd, but
    // these /bin commands resolve paths themselves, so they must start from the
    // same directory or they would ignore cd and always act on the root. cwd is
    // an absolute logical path ("/" is the preopen root); walk it to the inode,
    // falling back to the root if any component is missing.
    let cwd = root;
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
    const split = (path) => path.split("/").filter((p) => p !== "" && p !== ".");
    const setCwd = (path) => {
        cwd = () => dirAt(split(path || ""));
    };

    // The directory a path is resolved against: the root for an absolute path,
    // the current directory for a relative one.
    const startOf = (path) => (path[0] === "/" ? root() : cwd());

    // Resolve path to { parent directory, final name }, or null if a directory
    // along the way is missing. entryAt returns the inode at path, or null.
    const locate = (path) => {
        const parts = split(path);
        if (!parts.length)
            return null;
        let dir = startOf(path);
        for (let i = 0; i < parts.length - 1; i++) {
            const e = dir.contents.get(parts[i]);
            if (!(e instanceof Directory))
                return null;
            dir = e;
        }
        return { parent: dir, name: parts[parts.length - 1] };
    };
    const entryAt = (path) => {
        const l = locate(path);
        return l ? l.parent.contents.get(l.name) || null : null;
    };
    // Split argv into single-letter flags (-a, -rf) and operands.
    const parse = (args) => {
        const flags = new Set(), ops = [];
        for (const a of args) {
            if (a.length > 1 && a[0] === "-")
                for (const c of a.slice(1)) flags.add(c);
            else
                ops.push(a);
        }
        return { flags, ops };
    };

    const listDir = (dir, out, all) => {
        const names = [...dir.contents.keys()]
            .filter((n) => all || !n.startsWith("."))
            .sort();
        if (names.length)
            put(out, names.join("\n") + "\n");
    };
    const rmTree = (dir, name) => {	// remove name under dir, recursively
        const e = dir.contents.get(name);
        if (e instanceof Directory)
            for (const k of [...e.contents.keys()]) rmTree(e, k);
        dir.contents.delete(name);
    };

    const cmds = {
        ls(args, out, err) {
            const { flags, ops } = parse(args);
            const targets = ops.length ? ops : ["."];
            let status = 0;
            for (const t of targets) {
                const e = t === "." ? cwd() : entryAt(t);
                if (e == null) {
                    put(err, "ls: " + t + ": No such file or directory\n");
                    status = 1;
                } else if (e instanceof Directory) {
                    if (targets.length > 1) put(out, t + ":\n");
                    listDir(e, out, flags.has("a"));
                } else {
                    put(out, t + "\n");
                }
            }
            return status;
        },
        cat(args, out, err) {
            const { ops } = parse(args);
            let status = 0;
            for (const f of ops) {
                const e = entryAt(f);
                if (e instanceof File)
                    wasi.fds[out].fd_write(e.data);
                else if (e instanceof Directory) {
                    put(err, "cat: " + f + ": Is a directory\n");
                    status = 1;
                } else {
                    put(err, "cat: " + f + ": No such file or directory\n");
                    status = 1;
                }
            }
            return status;
        },
        touch(args, out, err) {
            let status = 0;
            for (const f of parse(args).ops) {
                const l = locate(f);
                if (!l) {
                    put(err, "touch: cannot touch " + f + "\n");
                    status = 1;
                } else if (!l.parent.contents.has(l.name)) {
                    l.parent.contents.set(l.name, new File([]));
                }
            }
            return status;
        },
        rm(args, out, err) {
            const { flags, ops } = parse(args);
            let status = 0;
            for (const f of ops) {
                const l = locate(f);
                const e = l && l.parent.contents.get(l.name);
                if (!e) {
                    if (!flags.has("f")) {
                        put(err, "rm: " + f + ": No such file or directory\n");
                        status = 1;
                    }
                } else if (e instanceof Directory && !flags.has("r")) {
                    put(err, "rm: " + f + ": is a directory\n");
                    status = 1;
                } else {
                    rmTree(l.parent, l.name);
                }
            }
            return status;
        },
        mkdir(args, out, err) {
            let status = 0;
            for (const d of parse(args).ops) {
                const l = locate(d);
                if (!l || l.parent.contents.has(l.name)) {
                    put(err, "mkdir: " + d + ": cannot create directory\n");
                    status = 1;
                } else {
                    l.parent.contents.set(l.name, new Directory(new Map()));
                }
            }
            return status;
        },
        rmdir(args, out, err) {
            let status = 0;
            for (const d of parse(args).ops) {
                const l = locate(d);
                const e = l && l.parent.contents.get(l.name);
                if (!(e instanceof Directory)) {
                    put(err, "rmdir: " + d + ": No such directory\n");
                    status = 1;
                } else if (e.contents.size) {
                    put(err, "rmdir: " + d + ": Directory not empty\n");
                    status = 1;
                } else {
                    l.parent.contents.delete(l.name);
                }
            }
            return status;
        },
        cp(args, out, err) {
            const { ops } = parse(args);
            if (ops.length < 2) {
                put(err, "usage: cp src dst\n");
                return 2;
            }
            const src = entryAt(ops[0]);
            if (!(src instanceof File)) {
                put(err, "cp: " + ops[0] + ": No such file\n");
                return 1;
            }
            const l = locate(ops[1]);
            const dst = l && l.parent.contents.get(l.name);
            if (dst instanceof Directory)
                dst.contents.set(base(ops[0]), new File(src.data));
            else if (l)
                l.parent.contents.set(l.name, new File(src.data));
            else {
                put(err, "cp: " + ops[1] + ": No such file or directory\n");
                return 1;
            }
            return 0;
        },
        mv(args, out, err) {
            const { ops } = parse(args);
            if (ops.length < 2) {
                put(err, "usage: mv src dst\n");
                return 2;
            }
            const sl = locate(ops[0]);
            const src = sl && sl.parent.contents.get(sl.name);
            if (!src) {
                put(err, "mv: " + ops[0] + ": No such file or directory\n");
                return 1;
            }
            const l = locate(ops[1]);
            const dst = l && l.parent.contents.get(l.name);
            if (dst instanceof Directory)
                dst.contents.set(base(ops[0]), src);
            else if (l)
                l.parent.contents.set(l.name, src);
            else {
                put(err, "mv: " + ops[1] + ": No such file or directory\n");
                return 1;
            }
            sl.parent.contents.delete(sl.name);
            return 0;
        },
    };

    const run = (argvPtr, argc, fd0, fd1, fd2, cwdPtr) => {
        const argv = argvOf(argvPtr, argc);
        setCwd(cwdPtr ? cstr(cwdPtr) : "");
        const fn = cmds[base(argv[0])];
        if (!fn)
            return -1;			// unknown command: jsh says "not found"
        const out = fd1 < 0 ? 1 : fd1;
        const err = fd2 < 0 ? 2 : fd2;
        try {
            return fn(argv.slice(1), out, err) | 0;
        } catch (e) {
            put(err, base(argv[0]) + ": " + e.message + "\n");
            return 1;
        }
    };
    return { run, setMemory: (m) => { mem = m; } };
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
    const fds = [stdin, console, console, new PreopenDirectory(".", new Map())];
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
