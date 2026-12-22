#!/bin/sh
# test-wasi.sh : smoke-test the WASI build of jsh under wasmtime.
#
# WASI preview1 has no process creation, so jsh runs builtins only. This checks
# the builtins, command substitution and output redirection that the
# PORT_CAPTURE_STREAM path provides, and that an external command degrades to
# "not found". It needs the wasi-sdk to build and wasmtime to run, and skips
# cleanly when either is missing. wasmtime needs the exceptions proposal, which
# the setjmp/longjmp lowering uses (-W exceptions=y).

WASI_SDK=${WASI_SDK:-$HOME/wasi-sdk}
WASM=jsh.wasm

wasmtime=$(command -v wasmtime 2>/dev/null || echo "$HOME/.wasmtime/bin/wasmtime")
if [ ! -x "$wasmtime" ]; then
    echo "wasmtime not found; skipping WASI smoke test"
    exit 0
fi
if [ ! -f "$WASM" ]; then
    if [ -x "$WASI_SDK/bin/clang" ]; then
        make port-wasi || exit 1
    else
        echo "wasi-sdk not found at $WASI_SDK and no $WASM; skipping"
        exit 0
    fi
fi

dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cp "$WASM" "$dir/jsh.wasm"
cd "$dir" || exit 1

cat > in.txt <<'EOF'
echo hello world
printf '%d\n' $((6 * 7))
x=$(echo captured); echo [$x]
echo $(echo $(echo deep))
for i in a b c; do echo $i; done
if [ 3 -gt 2 ]; then echo yes; else echo no; fi
n=0; while [ $n -lt 3 ]; do echo n=$n; n=$((n + 1)); done
greet() { echo "hi $1"; }
greet there
echo -n no-nl; echo
case foo in f*) echo matched;; esac
path set /a; path add /b; path add /a; path
echo redirected > out.sub
notacommand
EOF

cat > want <<'EOF'
hello world
42
[captured]
deep
a
b
c
yes
n=0
n=1
n=2
hi there
no-nl
matched
/a
/b
EOF

"$wasmtime" run -W exceptions=y --dir=. jsh.wasm < in.txt > out.txt 2> err.txt

fail=0
if ! diff -u want out.txt; then
    echo "FAIL: stdout mismatch"
    fail=1
fi
if [ "$(cat out.sub 2>/dev/null)" != "redirected" ]; then
    echo "FAIL: '> out.sub' redirect (got: '$(cat out.sub 2>/dev/null)')"
    fail=1
fi
if ! grep -q 'notacommand: not found' err.txt; then
    echo "FAIL: an external command should report 'not found'"
    fail=1
fi

if [ $fail -eq 0 ]; then
    echo "WASI smoke test passed"
else
    exit 1
fi
