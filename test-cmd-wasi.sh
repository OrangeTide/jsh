#!/bin/sh
# Smoke-test the WASI cmd suite (cmd/wasi/*.wasm) under wasmtime. Each utility
# is a standalone WASI program, so this runs them one at a time against a
# preopened working directory (--dir=.) and checks the output or the effect on
# the filesystem. It covers the extension seam (mkdir, mv, rmdir, stat, sleep)
# and the directory reader (ls) alongside the plain byte and file I/O.
#
# Requires the wasi-sdk (to build) and wasmtime (to run); skips cleanly when
# either is missing. `make test-cmd-wasi` builds and runs this; invoked on its
# own, it builds the suite via make if it is missing. The utilities use no
# setjmp, so wasmtime needs no exceptions proposal here.

set -e
WASI_SDK=${WASI_SDK:-$HOME/wasi-sdk}
wasmtime=$(command -v wasmtime 2>/dev/null || echo "$HOME/.wasmtime/bin/wasmtime")

[ -x "$wasmtime" ] || { echo "skip: wasmtime not found"; exit 0; }

if [ ! -f cmd/wasi/echo.wasm ]; then
    [ -x "$WASI_SDK/bin/clang" ] || { echo "skip: wasi-sdk clang not found (set WASI_SDK)"; exit 0; }
    make cmd-wasi
fi

# Absolute path to the modules, fixed before we move into the work directory;
# wasmtime reads the module from the host path, while the utility's own file
# operands go through the preopened working directory.
B=$(cd cmd/wasi && pwd)

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"

# Fixed inputs: three lines, six words, 36 bytes, and a record for cut.
printf 'alpha beta\ngamma\ndelta epsilon zeta\n' > data.txt
printf 'one:two:three\n' > fields.txt

# Output is byte-clean (the utilities set binary mode and wasmtime does no
# newline translation), so it compares directly.
W() { "$wasmtime" run --dir=. "$@"; }

pass=0; fail=0

eq() { # name expected actual
    if [ "$2" = "$3" ]; then
        pass=$((pass + 1))
    else
        fail=$((fail + 1))
        printf 'FAIL: %s\n  expected: %s\n  got:      %s\n' "$1" "$2" "$3"
    fi
}

has() { # name needle actual
    case "$3" in
        *"$2"*) pass=$((pass + 1));;
        *) fail=$((fail + 1));
           printf 'FAIL: %s\n  wanted substring: %s\n  got: %s\n' "$1" "$2" "$3";;
    esac
}

# Run a command and echo its exit status without tripping set -e on a nonzero
# one (false exits nonzero on purpose).
status() { if "$@" >/dev/null 2>&1; then echo 0; else echo $?; fi; }

rc() { # name want-status actual-status
    if [ "$2" = "$3" ]; then
        pass=$((pass + 1))
    else
        fail=$((fail + 1))
        printf 'FAIL: %s\n  expected status %s, got %s\n' "$1" "$2" "$3"
    fi
}

# --- output-producing utilities ---
eq 'echo'     'hello world'          "$(W "$B/echo.wasm" hello world 2>/dev/null)"
eq 'cat'      'alpha beta
gamma
delta epsilon zeta'                   "$(W "$B/cat.wasm" data.txt 2>/dev/null)"
eq 'wc -l'    '      3'              "$(W "$B/wc.wasm" -l < data.txt 2>/dev/null)"
eq 'wc -w'    '      6'              "$(W "$B/wc.wasm" -w < data.txt 2>/dev/null)"
eq 'wc -c'    '     36'             "$(W "$B/wc.wasm" -c < data.txt 2>/dev/null)"
eq 'head -n 2' 'alpha beta
gamma'                                "$(W "$B/head.wasm" -n 2 data.txt 2>/dev/null)"
eq 'tail -n 1' 'delta epsilon zeta'  "$(W "$B/tail.wasm" -n 1 data.txt 2>/dev/null)"
eq 'cut -f'   'two'                  "$(W "$B/cut.wasm" -d: -f2 fields.txt 2>/dev/null)"
eq 'cut -c'   'one'                  "$(W "$B/cut.wasm" -c1-3 fields.txt 2>/dev/null)"

# Text filters fed on a pipe the host shell supplies.
eq 'tr'   'HELLO'    "$(printf 'hello\n'    | W "$B/tr.wasm" a-z A-Z 2>/dev/null)"
eq 'grep' 'bar'      "$(printf 'foo\nbar\n' | W "$B/grep.wasm" bar 2>/dev/null)"
eq 'sed'  'ONE two'  "$(printf 'one two\n'  | W "$B/sed.wasm" s/one/ONE/ 2>/dev/null)"
hd=$(printf 'A\n' | W "$B/hexdump.wasm" 2>/dev/null)
has 'hexdump hex'  '00000000  41 0a' "$hd"
has 'hexdump text' '|A.|'            "$hd"

eq 'sort' 'a
b
c' "$(printf 'b\na\nc\n' | W "$B/sort.wasm" 2>/dev/null)"
eq 'uniq' 'a
b' "$(printf 'a\na\nb\n' | W "$B/uniq.wasm" 2>/dev/null)"
eq 'seq'  '1
2
3' "$(W "$B/seq.wasm" 3 2>/dev/null)"

# tee: standard output and the file both get the input.
eq 'tee stdout' 'hi' "$(printf 'hi\n' | W "$B/tee.wasm" teed.txt 2>/dev/null)"
eq 'tee file'   'hi' "$(cat teed.txt 2>/dev/null)"

# cmp: identical is silent, a difference names the byte.
printf 'x\n' > cmpa; printf 'x\n' > cmpb
eq  'cmp same'   ''       "$(W "$B/cmp.wasm" cmpa cmpb 2>/dev/null)"
printf 'y\n' > cmpb
has 'cmp differ' 'differ' "$(W "$B/cmp.wasm" cmpa cmpb 2>/dev/null)"

# mktemp: prints and creates a file in the current directory.
rm -f jsht*.tmp
mkname=$(W "$B/mktemp.wasm" 2>/dev/null)
{ [ -n "$mkname" ] && ls jsht*.tmp >/dev/null 2>&1; } \
    && pass=$((pass + 1)) || { fail=$((fail + 1)); echo 'FAIL: mktemp'; }

# touch creates a file; ln makes a hard and a symbolic link (WASI has both).
rm -f tchd
W "$B/touch.wasm" tchd >/dev/null 2>&1
[ -f tchd ] && pass=$((pass + 1)) || { fail=$((fail + 1)); echo 'FAIL: touch'; }
rm -f lnsrc lnhard lnsym
: > lnsrc
W "$B/ln.wasm" lnsrc lnhard >/dev/null 2>&1
[ -f lnhard ] && pass=$((pass + 1)) || { fail=$((fail + 1)); echo 'FAIL: ln'; }
W "$B/ln.wasm" -s lnsrc lnsym >/dev/null 2>&1
[ -L lnsym ] && pass=$((pass + 1)) || { fail=$((fail + 1)); echo 'FAIL: ln -s'; }

# stat reports type and size the same way everywhere; WASI has no permission
# bits (the mode reads as zero), so match only the stable parts.
st=$(W "$B/stat.wasm" data.txt 2>/dev/null)
has 'stat type' 'regular file' "$st"
has 'stat size' '36 bytes'     "$st"

# pwd just has to name a directory.
pwd_out=$(W "$B/pwd.wasm" 2>/dev/null)
[ -n "$pwd_out" ] && pass=$((pass + 1)) || { fail=$((fail + 1)); echo 'FAIL: pwd empty'; }

# env must carry a variable, which wasmtime passes through only when told to.
has 'env' 'markvalue' \
    "$("$wasmtime" run --env MARK=markvalue --dir=. "$B/env.wasm" 2>/dev/null)"

# --- exit status ---
rc 'true'  0 "$(status "$wasmtime" run --dir=. "$B/true.wasm")"
rc 'false' 1 "$(status "$wasmtime" run --dir=. "$B/false.wasm")"
rc 'sleep' 0 "$(status "$wasmtime" run --dir=. "$B/sleep.wasm" 1)"

# --- the directory reader (ls) ---
mkdir ldir; : > ldir/aaa; : > ldir/bbb
eq 'ls' 'aaa
bbb' "$(W "$B/ls.wasm" ldir 2>/dev/null | grep -v '^\.' | sort)"

# --- filesystem effects (portx seam), checked on the host ---
W "$B/mkdir.wasm" nd >/dev/null 2>&1
[ -d nd ] && pass=$((pass + 1)) || { fail=$((fail + 1)); echo 'FAIL: mkdir'; }

W "$B/rmdir.wasm" nd >/dev/null 2>&1
[ ! -e nd ] && pass=$((pass + 1)) || { fail=$((fail + 1)); echo 'FAIL: rmdir'; }

: > togo
W "$B/rm.wasm" togo >/dev/null 2>&1
[ ! -e togo ] && pass=$((pass + 1)) || { fail=$((fail + 1)); echo 'FAIL: rm'; }

: > src
W "$B/mv.wasm" src dst >/dev/null 2>&1
{ [ -e dst ] && [ ! -e src ]; } && pass=$((pass + 1)) \
    || { fail=$((fail + 1)); echo 'FAIL: mv'; }

W "$B/cp.wasm" data.txt copy.txt >/dev/null 2>&1
{ [ -e copy.txt ] && cmp -s data.txt copy.txt; } && pass=$((pass + 1)) \
    || { fail=$((fail + 1)); echo 'FAIL: cp'; }

printf '\n%d passed, %d failed\n' "$pass" "$fail"
[ "$fail" -eq 0 ]
