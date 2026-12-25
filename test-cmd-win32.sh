#!/bin/sh
# Smoke-test the Win32 cmd suite (cmd/win32/*.exe) under wine. Unlike the shell
# test, the programs under test are the utilities themselves, so this runs each
# one directly and checks its output or its effect on the filesystem. It covers
# the extension seam (mkdir, mv, rmdir, stat, sleep) and the directory reader
# (ls) that the shell build leaves out, alongside the plain byte and file I/O.
#
# Requires mingw-w64 and wine. `make test-cmd-win32` builds and runs this;
# invoked on its own, it builds the suite via make if it is missing.

set -e
WINCC=${WINCC:-x86_64-w64-mingw32-gcc}

command -v "$WINCC" >/dev/null 2>&1 || { echo "skip: $WINCC not found"; exit 0; }
command -v wine     >/dev/null 2>&1 || { echo "skip: wine not found"; exit 0; }

[ -f cmd/win32/echo.exe ] || make cmd-win32

# Absolute path to the binaries, fixed before we move into the work directory.
B=$(cd cmd/win32 && pwd)

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"

# Fixed inputs: three lines, six words, 36 bytes (LF only, so the byte count is
# the same on every platform), and a colon-separated record for cut.
printf 'alpha beta\ngamma\ndelta epsilon zeta\n' > data.txt
printf 'one:two:three\n' > fields.txt

export WINEDEBUG=-all
pass=0; fail=0

# The utilities call port_init() at startup, which puts the standard descriptors
# in binary mode, so their output is byte-clean (plain \n, no \r) and compares
# directly against the expected text.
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

# Run a command and echo its exit status, without tripping set -e on a nonzero
# one (true/false/sleep are checked by status, and false exits nonzero on
# purpose).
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
eq 'echo'     'hello world'          "$(wine "$B/echo.exe" hello world 2>/dev/null)"
eq 'cat'      'alpha beta
gamma
delta epsilon zeta'                   "$(wine "$B/cat.exe" data.txt 2>/dev/null)"
eq 'wc -l'    '      3'              "$(wine "$B/wc.exe" -l < data.txt 2>/dev/null)"
eq 'wc -w'    '      6'              "$(wine "$B/wc.exe" -w < data.txt 2>/dev/null)"
eq 'wc -c'    '     36'             "$(wine "$B/wc.exe" -c < data.txt 2>/dev/null)"
eq 'head -n 2' 'alpha beta
gamma'                                "$(wine "$B/head.exe" -n 2 data.txt 2>/dev/null)"
eq 'tail -n 1' 'delta epsilon zeta'  "$(wine "$B/tail.exe" -n 1 data.txt 2>/dev/null)"
eq 'cut -f'   'two'                  "$(wine "$B/cut.exe" -d: -f2 fields.txt 2>/dev/null)"
eq 'cut -c'   'one'                  "$(wine "$B/cut.exe" -c1-3 fields.txt 2>/dev/null)"

# Text filters fed on a pipe the host shell supplies.
eq 'tr'   'HELLO'    "$(printf 'hello\n'     | wine "$B/tr.exe" a-z A-Z 2>/dev/null)"
eq 'grep' 'bar'      "$(printf 'foo\nbar\n'  | wine "$B/grep.exe" bar 2>/dev/null)"
eq 'sed'  'ONE two'  "$(printf 'one two\n'   | wine "$B/sed.exe" s/one/ONE/ 2>/dev/null)"
hd=$(printf 'A\n' | wine "$B/hexdump.exe" 2>/dev/null)
has 'hexdump hex'  '00000000  41 0a' "$hd"
has 'hexdump text' '|A.|'            "$hd"

eq 'sort' 'a
b
c' "$(printf 'b\na\nc\n' | wine "$B/sort.exe" 2>/dev/null)"
eq 'uniq' 'a
b' "$(printf 'a\na\nb\n' | wine "$B/uniq.exe" 2>/dev/null)"
eq 'seq'  '1
2
3' "$(wine "$B/seq.exe" 3 2>/dev/null)"

# tee: standard output and the file both get the input.
eq 'tee stdout' 'hi' "$(printf 'hi\n' | wine "$B/tee.exe" teed.txt 2>/dev/null)"
eq 'tee file'   'hi' "$(cat teed.txt 2>/dev/null)"

# cmp: identical is silent, a difference names the byte.
printf 'x\n' > cmpa; printf 'x\n' > cmpb
eq  'cmp same'   ''       "$(wine "$B/cmp.exe" cmpa cmpb 2>/dev/null)"
printf 'y\n' > cmpb
has 'cmp differ' 'differ' "$(wine "$B/cmp.exe" cmpa cmpb 2>/dev/null)"

# mktemp: prints and creates a file in the current directory.
rm -f jsht*.tmp
mkname=$(wine "$B/mktemp.exe" 2>/dev/null)
{ [ -n "$mkname" ] && ls jsht*.tmp >/dev/null 2>&1; } \
    && pass=$((pass + 1)) || { fail=$((fail + 1)); echo 'FAIL: mktemp'; }

# touch creates a file (the one portx mutator Win32 supports).
rm -f tchd
wine "$B/touch.exe" tchd >/dev/null 2>&1
[ -f tchd ] && pass=$((pass + 1)) || { fail=$((fail + 1)); echo 'FAIL: touch'; }

# stat reports type and size the same way on every platform; the permission
# bits differ by OS, so match only the stable parts.
st=$(wine "$B/stat.exe" data.txt 2>/dev/null)
has 'stat type' 'regular file' "$st"
has 'stat size' '36 bytes'     "$st"

# pwd just has to name a directory.
pwd_out=$(wine "$B/pwd.exe" 2>/dev/null)
[ -n "$pwd_out" ] && pass=$((pass + 1)) || { fail=$((fail + 1)); echo 'FAIL: pwd empty'; }

# env must carry a variable set in the environment handed to the process.
has 'env' 'markvalue' \
    "$(MARK=markvalue wine "$B/env.exe" 2>/dev/null)"

# --- exit status ---
rc 'true'  0 "$(status wine "$B/true.exe")"
rc 'false' 1 "$(status wine "$B/false.exe")"
rc 'sleep' 0 "$(status wine "$B/sleep.exe" 1)"

# --- the directory reader (ls) ---
mkdir ldir; : > ldir/aaa; : > ldir/bbb
eq 'ls' 'aaa
bbb' "$(wine "$B/ls.exe" ldir 2>/dev/null | grep -v '^\.' | sort)"

# --- filesystem effects (portx seam) ---
wine "$B/mkdir.exe" nd >/dev/null 2>&1
[ -d nd ] && pass=$((pass + 1)) || { fail=$((fail + 1)); echo 'FAIL: mkdir'; }

wine "$B/rmdir.exe" nd >/dev/null 2>&1
[ ! -e nd ] && pass=$((pass + 1)) || { fail=$((fail + 1)); echo 'FAIL: rmdir'; }

: > togo
wine "$B/rm.exe" togo >/dev/null 2>&1
[ ! -e togo ] && pass=$((pass + 1)) || { fail=$((fail + 1)); echo 'FAIL: rm'; }

: > src
wine "$B/mv.exe" src dst >/dev/null 2>&1
{ [ -e dst ] && [ ! -e src ]; } && pass=$((pass + 1)) \
    || { fail=$((fail + 1)); echo 'FAIL: mv'; }

wine "$B/cp.exe" data.txt copy.txt >/dev/null 2>&1
{ [ -e copy.txt ] && cmp -s data.txt copy.txt; } && pass=$((pass + 1)) \
    || { fail=$((fail + 1)); echo 'FAIL: cp'; }

printf '\n%d passed, %d failed\n' "$pass" "$fail"
[ "$fail" -eq 0 ]
