#!/bin/sh
# test-applets.sh : smoke-test the in-process applet build of jsh under wasmtime.
#
# jsh-applets.wasm links the cmd/ utilities into the shell and runs them in
# process (plat-wasi.c built with PORT_BUILTIN_APPLETS), so a plain wasmtime with
# no host import and no second module runs ls, cat, grep and the rest. This
# checks that external commands now run, that a pipeline and an in-pipeline
# redirect work through the serial temporary-file path, and it documents the one
# limitation the model carries: a utility's file-scope state survives from one
# call to the next, because C initializes a static once per process.
#
# Needs the wasi-sdk to build and wasmtime to run; skips cleanly when either is
# missing. wasmtime needs the exceptions proposal for the setjmp lowering.

WASI_SDK=${WASI_SDK:-$HOME/wasi-sdk}
WASM=jsh-applets.wasm

wasmtime=$(command -v wasmtime 2>/dev/null || echo "$HOME/.wasmtime/bin/wasmtime")
if [ ! -x "$wasmtime" ]; then
    echo "wasmtime not found; skipping applet smoke test"
    exit 0
fi
if [ ! -f "$WASM" ]; then
    if [ -x "$WASI_SDK/bin/clang" ]; then
        make port-wasi-applets || exit 1
    else
        echo "wasi-sdk not found at $WASI_SDK and no $WASM; skipping"
        exit 0
    fi
fi

dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cp "$WASM" "$dir/jsh-applets.wasm"
cd "$dir" || exit 1

printf 'apple\nbanana\ncherry\n' > fruits.txt
printf 'one two three\n' > words.txt

run() { "$wasmtime" run -W exceptions=y --dir=. jsh-applets.wasm -c "$1"; }

pass=0
fail=0
chk() { # chk DESC EXPECTED ACTUAL
    if [ "$2" = "$3" ]; then
        pass=$((pass + 1))
    else
        echo "FAIL: $1"
        echo "  want: [$2]"
        echo "  got:  [$3]"
        fail=$((fail + 1))
    fi
}

# An external command runs in process, rather than reporting "not found".
chk "cat a file"        "apple"              "$(run 'cat fruits.txt' | head -1)"
chk "wc counts lines"   "3"                  "$(run 'wc -l < fruits.txt' 2>/dev/null | tr -s ' ' | sed 's/^ *//' | cut -d' ' -f1)"
chk "ls sees the dir"   "fruits.txt"         "$(run 'ls' | grep fruits.txt)"

# A pipeline, staged one command at a time through a temporary file. The first
# stage writes to the temp file (cmd_fd_out), the next reads it (cmd_fd_in),
# with no dup2.
chk "pipe echo|tr"      "HELLO"              "$(run 'echo hello | tr a-z A-Z')"
chk "pipe cat|wc -w"    "3"                  "$(run 'cat words.txt | wc -w' | tr -s ' ' | sed 's/^ *//' | cut -d' ' -f1)"
chk "three-stage pipe"  "2"                  "$(run 'cat fruits.txt | grep a | wc -l' | tr -s ' ' | sed 's/^ *//' | cut -d' ' -f1)"

# A redirect to a file, through the same fd-variable path inside a pipeline.
chk "redirect via pipe" "APPLE"              "$(run 'echo apple | tr a-z A-Z > o.txt; cat o.txt')"

# Repeated in-process calls must behave as fresh processes would: a utility's
# file-scope state (an option flag, sort's line array) is reset at the top of
# its main, so a second call does not inherit the first's. These run two calls
# of the same utility in one shell process and check the second.
chk "grep flag not sticky" "apple" \
    "$(run 'grep -c p fruits.txt > junk.txt; grep apple fruits.txt')"
chk "sort opt not sticky"  "apple" \
    "$(run 'sort -r fruits.txt > junk.txt; sort fruits.txt | head -n 1')"
chk "sort reuse is clean"  "cherry" \
    "$(run 'sort -u fruits.txt > junk.txt; sort -r fruits.txt | head -n 1')"
chk "cut range not sticky" "y" \
    "$(run 'echo a:b:c | cut -d: -f3 > junk.txt; echo x:y:z | cut -d: -f2')"

echo "applet smoke test: $pass passed, $fail failed"
[ $fail -eq 0 ]
