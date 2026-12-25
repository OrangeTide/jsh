#!/bin/sh
# Smoke-test the DOS cmd suite (cmd/dos/*.exe) under dosbox. The programs under
# test are the utilities themselves, so a single dosbox run drives them from a
# batch, each writing its output to its own file, and the host then compares.
# It covers the extension seam (mkdir, mv, rmdir, stat, sleep) and the directory
# reader (ls) that the shell build leaves out, alongside plain byte and file I/O.
#
# Two dosbox quirks shape the batch. COMMAND.COM mis-tokenizes a typed "name.exe"
# (the ".exe" leaks in as an argument), so the utilities are run by bare name;
# and echo, mkdir and rmdir are COMMAND.COM builtins that would shadow the
# externals, so those three are copied under non-clashing names (necho, xmkdir,
# xrmdir). dosbox also presents and writes FAT 8.3 names upper-cased, so the
# output files are read as O01.TXT and ls prints upper-case names.
#
# Requires Open Watcom (owcc) and dosbox. WATCOM must be set and point at the
# install; $(WATCOM)/binw supplies dos4gw.exe. Uses the SDL dummy video/audio
# drivers, so no X display is needed. `make test-cmd-dos` builds and runs this;
# invoked on its own, it builds the suite via make if it is missing.

: "${WATCOM:=$HOME/owc}"
export WATCOM
PATH="$WATCOM/binl:$WATCOM/binw:$PATH"
export PATH

command -v owcc   >/dev/null 2>&1 || { echo "skip: owcc not found (set WATCOM)"; exit 0; }
command -v dosbox >/dev/null 2>&1 || { echo "skip: dosbox not found"; exit 0; }
[ -f "$WATCOM/binw/dos4gw.exe" ] || { echo "skip: dos4gw.exe not found under $WATCOM/binw"; exit 0; }

[ -f cmd/dos/echo.exe ] || make cmd-dos

run=$(mktemp -d)
conf="$run/dosbox.conf"
trap 'rm -rf "$run"' EXIT

# The suite, copied in by bare name. The three that clash with a COMMAND.COM
# builtin get a non-clashing name so the external runs, not the builtin.
cp cmd/dos/echo.exe  "$run/necho.exe"
cp cmd/dos/mkdir.exe "$run/xmkdir.exe"
cp cmd/dos/rmdir.exe "$run/xrmdir.exe"
for u in cat pwd env true false ls rm mv cp wc head tail cut stat sleep \
         tr grep sed hexdump tee cmp uniq seq sort mktemp touch; do
    cp "cmd/dos/$u.exe" "$run/$u.exe"
done
cp "$WATCOM/binw/dos4gw.exe" "$run/"

# Fixed inputs: three lines, six words, 36 bytes (LF only), and a
# colon-separated record for cut.
printf 'alpha beta\ngamma\ndelta epsilon zeta\n' > "$run/data.txt"
printf 'one:two:three\n' > "$run/fields.txt"

# One dosbox run. Each output-producing utility redirects to its own oNN.txt;
# the filesystem mutators are checked by a round-trip (write, then read back)
# or, for rmdir, by the directory being gone on the host afterward. Stderr is
# left to the dosbox console (COMMAND.COM has no 2>&1), so a utility that fails
# leaves an empty stdout file, which the rm case relies on.
cat > "$conf" <<EOF
[autoexec]
set DOS4G=quiet
set MARK=markvalue
mount c $run
c:
necho hello world > o01.txt
cat data.txt > o02.txt
wc -l < data.txt > o03.txt
wc -w < data.txt > o04.txt
wc -c < data.txt > o05.txt
head -n 2 data.txt > o06.txt
tail -n 1 data.txt > o07.txt
cut -d: -f2 fields.txt > o08.txt
cut -c1-3 fields.txt > o09.txt
stat data.txt > o10.txt
env > o11.txt
pwd > o12.txt
xmkdir nd
necho inside > nd\inf.txt
cat nd\inf.txt > o13.txt
cp data.txt copy.txt
cat copy.txt > o14.txt
mv copy.txt moved.txt
cat moved.txt > o15.txt
rm moved.txt
cat moved.txt > o16.txt
xmkdir ldir
necho a > ldir\aaa
necho b > ldir\bbb
ls ldir > o17.txt
necho hello > trin.txt
tr a-z A-Z < trin.txt > o18.txt
necho foo > grin.txt
necho bar >> grin.txt
grep bar < grin.txt > o19.txt
necho one two > sedin.txt
sed s/one/ONE/ < sedin.txt > o20.txt
necho A > hdin.txt
hexdump < hdin.txt > o21.txt
necho b > sortin.txt
necho a >> sortin.txt
necho c >> sortin.txt
sort < sortin.txt > o22.txt
necho a > uniqin.txt
necho a >> uniqin.txt
necho b >> uniqin.txt
uniq < uniqin.txt > o23.txt
seq 3 > o24.txt
necho hi > teein.txt
tee teed.txt < teein.txt > o25.txt
necho x > cmpa.txt
necho x > cmpb.txt
cmp cmpa.txt cmpb.txt > o26.txt
necho y > cmpb.txt
cmp cmpa.txt cmpb.txt > o27.txt
mktemp > o28.txt
touch tchd.txt
sleep 1
xmkdir rd
xrmdir rd
exit
EOF

SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy dosbox -conf "$conf" -exit >/dev/null 2>&1

# The utilities call port_init() at startup, which puts the standard descriptors
# in binary mode, so their output is byte-clean (plain \n, no \r) and the files
# compare directly against the expected text.
pass=0; fail=0
out() { cat "$run/$1" 2>/dev/null; }

eq() { # name expected file
    got=$(out "$3")
    if [ "$got" = "$2" ]; then
        pass=$((pass + 1))
    else
        fail=$((fail + 1))
        printf 'FAIL: %s\n  expected: %s\n  got:      %s\n' "$1" "$2" "$got"
    fi
}

has() { # name needle file
    case "$(out "$3")" in
        *"$2"*) pass=$((pass + 1));;
        *) fail=$((fail + 1));
           printf 'FAIL: %s\n  wanted substring: %s\n  got: %s\n' \
               "$1" "$2" "$(out "$3")";;
    esac
}

eq 'echo'      'hello world'         O01.TXT
eq 'cat'       'alpha beta
gamma
delta epsilon zeta'                   O02.TXT
eq 'wc -l'     '      3'             O03.TXT
eq 'wc -w'     '      6'             O04.TXT
eq 'wc -c'     '     36'            O05.TXT
eq 'head -n 2' 'alpha beta
gamma'                                O06.TXT
eq 'tail -n 1' 'delta epsilon zeta'  O07.TXT
eq 'cut -f'    'two'                 O08.TXT
eq 'cut -c'    'one'                 O09.TXT
has 'stat type' 'regular file'       O10.TXT
has 'stat size' '36 bytes'           O10.TXT
has 'env'       'markvalue'          O11.TXT

# pwd just has to name a directory.
if [ -n "$(out O12.TXT)" ]; then pass=$((pass + 1)); else
    fail=$((fail + 1)); echo 'FAIL: pwd empty'; fi

# mkdir made a usable directory (we wrote a file into it and read it back).
eq 'mkdir'     'inside'              O13.TXT
# cp and mv carried the content; rm removed the file, so the final cat is empty.
eq 'cp'        'alpha beta
gamma
delta epsilon zeta'                   O14.TXT
eq 'mv'        'alpha beta
gamma
delta epsilon zeta'                   O15.TXT
if [ -z "$(out O16.TXT)" ]; then pass=$((pass + 1)); else
    fail=$((fail + 1)); echo 'FAIL: rm left content'; fi

# ls lists the directory (dosbox upper-cases the 8.3 names).
eq 'ls'        'AAA
BBB'                                  O17.TXT

# Text filters.
eq 'tr'        'HELLO'               O18.TXT
eq 'grep'      'bar'                 O19.TXT
eq 'sed'       'ONE two'             O20.TXT
has 'hexdump hex'  '00000000  41 0a' O21.TXT
has 'hexdump text' '|A.|'            O21.TXT

eq 'sort'      'a
b
c'                                    O22.TXT
eq 'uniq'      'a
b'                                    O23.TXT
eq 'seq'       '1
2
3'                                    O24.TXT
eq 'tee stdout' 'hi'                 O25.TXT
eq 'tee file'   'hi'                 TEED.TXT
eq 'cmp same'   ''                   O26.TXT
has 'cmp differ' 'differ'            O27.TXT

# mktemp names and creates a file (jsht*.tmp) in the current directory.
if [ -n "$(out O28.TXT)" ] && ls "$run"/[Jj][Ss][Hh][Tt]*.[Tt][Mm][Pp] >/dev/null 2>&1; then
    pass=$((pass + 1))
else
    fail=$((fail + 1)); echo 'FAIL: mktemp'
fi

# touch creates a file (the one portx mutator DOS supports).
if ls "$run"/[Tt][Cc][Hh][Dd].[Tt][Xx][Tt] >/dev/null 2>&1; then
    pass=$((pass + 1))
else
    fail=$((fail + 1)); echo 'FAIL: touch'
fi

# rmdir removed the empty directory: it is gone on the host (any case).
if ls -dA "$run"/[Rr][Dd] >/dev/null 2>&1; then
    fail=$((fail + 1)); echo 'FAIL: rmdir left directory'
else
    pass=$((pass + 1))
fi

printf '\n%d passed, %d failed\n' "$pass" "$fail"
[ "$fail" -eq 0 ]
