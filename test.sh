#!/bin/sh
# Feed scripts to jsh on standard input and check its output. jsh prints no
# prompt and does not echo its input when standard input is not a terminal, so
# what it writes is the commands' own output, compared here against the
# expected text.

jsh=${JSH:-./jsh}
pass=0
fail=0

# check NAME INPUT EXPECTED
check() {
	name=$1
	got=$(printf '%s\n' "$2" | "$jsh" 2>&1)
	if [ "$got" = "$3" ]; then
		pass=$((pass + 1))
	else
		fail=$((fail + 1))
		printf 'FAIL: %s\n' "$name"
		printf '  input:    %s\n' "$2"
		printf '  expected: %s\n' "$3"
		printf '  got:      %s\n' "$got"
	fi
}

if [ ! -x "$jsh" ]; then
	echo "test.sh: $jsh not found; run make first" >&2
	exit 2
fi

# check_file NAME INPUT EXPECTED -- like check, but the script is a real file on
# standard input, not a pipe. A seekable regular file turns on the reader's
# block buffering, so these exercise that path and its seek-back handoff to a
# child that inherits standard input.
scfile=$(mktemp)
trap 'rm -f "$scfile"' EXIT
check_file() {
	name=$1
	printf '%s' "$2" > "$scfile"
	got=$("$jsh" < "$scfile" 2>&1)
	if [ "$got" = "$3" ]; then
		pass=$((pass + 1))
	else
		fail=$((fail + 1))
		printf 'FAIL: %s\n' "$name"
		printf '  expected: %s\n' "$3"
		printf '  got:      %s\n' "$got"
	fi
}

# check_args NAME EXPECTED ARG... -- run jsh with the given arguments and empty
# standard input, comparing combined output. Exercises -c and the script-file
# operand, which the stdin-fed check() cannot reach.
check_args() {
	name=$1
	expect=$2
	shift 2
	got=$("$jsh" "$@" </dev/null 2>&1)
	if [ "$got" = "$expect" ]; then
		pass=$((pass + 1))
	else
		fail=$((fail + 1))
		printf 'FAIL: %s\n' "$name"
		printf '  expected: %s\n' "$expect"
		printf '  got:      %s\n' "$got"
	fi
}

# check_scriptfile NAME SCRIPT EXPECTED ARG... -- write SCRIPT to a file, run it
# as a named operand with ARG as $1.., and compare output. A named script is
# read from its own descriptor while children still inherit the shell's stdin.
check_scriptfile() {
	name=$1
	printf '%s' "$2" > "$scfile"
	expect=$3
	shift 3
	got=$("$jsh" "$scfile" "$@" </dev/null 2>&1)
	if [ "$got" = "$expect" ]; then
		pass=$((pass + 1))
	else
		fail=$((fail + 1))
		printf 'FAIL: %s\n' "$name"
		printf '  expected: %s\n' "$expect"
		printf '  got:      %s\n' "$got"
	fi
}

# Words and quoting
check 'echo'            'echo hello world'                  'hello world'
check 'echo -n'         'echo -n ab; echo cd'               'abcd'
check 'echo empty'      'echo'                              ''
check 'single quote'    "echo 'a  b'"                       'a  b'
check 'double quote'    'x=hi; echo "$x there"'             'hi there'
check 'field split'     'v="a b   c"; for w in $v; do echo [$w]; done' '[a]
[b]
[c]'

# Variables and expansion
check 'assign+use'      'a=5; echo $a'                      '5'
check 'arithmetic'      'echo $((2 + 3 * 4))'               '14'
check 'arith var'       'n=10; echo $((n / 2 - 1))'         '4'
check 'arith assign'    'echo $((x = 5)) $x'                '5 5'
check 'arith compound'  'x=10; echo $((x += 3)) $x'         '13 13'
check 'arith chain'     'echo $((a = b = 7)) $a $b'         '7 7 7'
check 'arith mod assign' 'y=10; echo $((y %= 3)) $y'        '1 1'
check 'arith eq noassign' 'k=5; echo $((k == 5)) $k'        '1 5'
check 'cmdsub'          'echo [$(echo inner)]'              '[inner]'
check 'cmdsub nested'   'echo $(echo $(echo deep))'         'deep'

# Status propagation (builtins used as conditions)
check 'if false else'   'if false; then echo T; else echo F; fi' 'F'
check 'if true then'     'if true; then echo T; fi'         'T'
check 'and shortcircuit' 'false && echo no; echo done'      'done'
check 'or shortcircuit'  'true || echo no; echo done'       'done'
check 'status of false'  'false; echo $?'                   '1'
check 'status of true'   'true; echo $?'                    '0'
check 'colon is noop'    ': ignored args; echo $?'          '0'

# Words with '!' (no special pipeline-negation token)
check 'not-equal test'  '[ 1 != 2 ]; echo $?'               '0'
check 'bang in word'    'x=a!b; echo $x'                     'a!b'
check 'while != cond'   'i=0; while [ $i != 3 ]; do echo $i; i=$((i+1)); done' '0
1
2'

# Control flow
check 'elif'            'x=2; if [ $x = 1 ]; then echo one; elif [ $x = 2 ]; then echo two; else echo other; fi' 'two'
check 'case'           'case abc in x*) echo x;; a*) echo a;; esac' 'a'
check 'for list'        'for i in a b c; do echo $i; done'  'a
b
c'
check 'nested loops'    'for a in 1 2; do for b in x y; do echo $a$b; done; done' '1x
1y
2x
2y'

# Loops run many times in bounded memory (arena reclaim)
check 'until counts'    'i=0; until [ $i = 50 ]; do i=$((i+1)); done; echo $i' '50'
check 'while+break 60'  'i=0; while true; do i=$((i+1)); if [ $i = 60 ]; then break; fi; done; echo $i' '60'
check 'for many words'  'c=0; for x in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30 31 32 33 34 35 36 37 38 39 40; do c=$((c+1)); done; echo $c' '40'

# break and continue
check 'break'           'for i in 1 2 3 4; do if [ $i = 3 ]; then break; fi; echo $i; done' '1
2'
check 'continue'        'for i in 1 2 3 4; do if [ $i = 2 ]; then continue; fi; echo $i; done' '1
3
4'

# Functions, locals, positional parameters
check 'function args'   'f() { echo "$1-$2"; }; f a b'      'a-b'
check 'local scope'     'g() { local v=inner; echo $v; }; v=outer; g; echo $v' 'inner
outer'
check 'return status'   'r() { return 3; }; r; echo $?'     '3'
check 'param count'     'set a b c; echo $#'                '3'

# set builtin
check 'set params'      'set x y z; echo "$1 $3 $#"'        'x z 3'
check 'set dashdash'    'set -- -a -b; echo "$1 $2"'        '-a -b'
check 'set bare keeps'  'set a b; set; echo $#'             '2'
check 'set in function' 'f() { set p q r; echo $#; }; set a b; f; echo $#' '3
2'

# Comments (# to end of line) in command position
check 'comment trailing' 'echo hi # a comment'               'hi'
check 'comment whole'    '# nothing here
echo after'                                                  'after'
check 'hash in word'     'echo a#b'                           'a#b'

# export builtin: exported variables reach a child process
check 'export var'       "export X=1; sh -c 'echo \$X'"       '1'
check 'export then set'  "export X=1; X=2; sh -c 'echo \$X'"  '2'
check 'export existing'  "v=hi; export v; sh -c 'echo \$v'"   'hi'
check 'unexported hidden' "Y=2; sh -c 'echo [\$Y]'"           '[]'

# Block buffering: a script read from a seekable file. The reader must not read
# ahead past the line it runs, so a command that reads standard input inherits
# the rest of the file.
check_file 'file: plain lines' 'echo a
echo b
echo c
'                                                            'a
b
c'
check_file 'file: blank line' 'echo a

echo b
'                                                            'a
b'
check_file 'file: no trailing newline' 'echo x
echo y'                                                      'x
y'
check_file 'file: cat drains rest' 'echo one
cat
LEFTOVER LINE
more
'                                                            'one
LEFTOVER LINE
more'
check_file 'file: two cats one line' 'echo head
cat; cat
tail stuff
'                                                            'head
tail stuff'

# A long script forces a refill across the read-ahead block boundary; every
# line must still run, in order. Built in a loop so no literal is huge.
long_in=''
long_exp=''
i=1
while [ "$i" -le 600 ]; do
	long_in="${long_in}echo L$i
"
	long_exp="${long_exp}L$i
"
	i=$((i + 1))
done
check_file 'file: across block boundary' "$long_in" "$(printf '%s' "$long_exp")"

# A cat past the block boundary drains the correct remaining bytes.
mid_in=''
mid_exp=''
i=1
while [ "$i" -le 500 ]; do
	mid_in="${mid_in}echo N$i
"
	mid_exp="${mid_exp}N$i
"
	i=$((i + 1))
done
mid_in="${mid_in}cat
TAIL1
TAIL2
"
mid_exp="${mid_exp}TAIL1
TAIL2"
check_file 'file: cat drains past block' "$mid_in" "$mid_exp"

# A line longer than MAXLINE aborts with "overflow!" rather than running a
# silently truncated command.
big='echo '
i=0
while [ "$i" -lt 2500 ]; do
	big="${big}x"
	i=$((i + 1))
done
check_file 'file: long line aborts' "$big
" 'overflow!'

# $PWD tracks a logical working directory across cd (no symlink resolution)
check 'pwd cd absolute'  'cd /tmp; echo $PWD'            '/tmp'
check 'pwd cd relative'  'cd /; cd tmp; echo $PWD'       '/tmp'
check 'pwd cd dot'       'cd /tmp; cd .; echo $PWD'      '/tmp'
check 'pwd cd dotdot'    'cd /tmp; cd ..; echo $PWD'     '/'

check 'test empty'       'test -z "" && echo yes'            'yes'
check 'test nonempty'    'test -n abc && echo yes'           'yes'
check 'test streq'       '[ abc = abc ] && echo yes'         'yes'
check 'test strne'       '[ abc != xyz ] && echo yes'        'yes'
check 'test one arg'     '[ x ] && echo yes'                 'yes'
check 'test negate'      '[ ! -z abc ] && echo yes'          'yes'
check 'test int lt'      '[ 3 -lt 10 ] && echo yes'          'yes'
check 'test int ge'      '[ 10 -ge 10 ] && echo yes'         'yes'
check 'test file'        '[ -f jsh.c ] && echo yes'          'yes'
check 'test noent'       '[ -e no_such ] || echo no'         'no'
check 'test false stat'  '[ a = b ]; echo $?'                '1'
check 'test paren'       '[ "(" -n abc ")" ] && echo yes'    'yes'

check 'alias simple'     "alias g='echo hi'; g"              'hi'
check 'alias args'       "alias g='echo one'; g two"         'one two'
check 'alias chain'      "alias a='echo A'; alias b='a B'; b C" 'A B C'
check 'alias recurse'    "alias e=echo; e done"              'done'
check 'alias show one'   "alias x='echo y'; alias x"         'alias x=echo y'
check 'unalias'          "alias x=echo; unalias x; alias x 2>/dev/null; echo gone" 'gone'
check 'path list'        'export PATH=/bin:/usr/bin; path'   '/bin
/usr/bin'
check 'path add'         'export PATH=/bin; path add /opt; path add /bin; path' '/bin
/opt'
check 'path prepend'     'export PATH=/bin; path prepend /first; path' '/first
/bin'
check 'path rm'          'export PATH=/a:/b:/c; path rm /b; path' '/a
/c'
check 'path set'         'export PATH=/x:/y; path set /only; path' '/only'

# eval runs its joined arguments as shell input, in the current shell.
check 'eval echo'        'eval echo hi there'                'hi there'
check 'eval defers'      "eval 'a=2; b=3; echo \$((a + b))'" '5'
check 'eval sets var'    "eval 'v=42'; echo \$v"             '42'
check 'eval statements'  "eval 'echo one; echo two'"         'one
two'
check 'eval no args'     'eval; echo done'                   'done'
check 'eval syntax err'  'eval "while"; echo rc=$?'          'missing do in while
rc=2'

# The dot command reads a file and runs it in the current shell. A file is
# written, sourced, then its variable and function are used in the parent.
srcfile=$(mktemp)
trap 'rm -f "$scfile" "$srcfile"' EXIT
printf 'V=sourced\ngreet() { echo "hi $1"; }\nfor n in 1 2\ndo\n  echo "line $n"\ndone\n' \
	> "$srcfile"
check 'dot sources' ". $srcfile; echo \$V; greet world" 'line 1
line 2
sourced
hi world'
check 'dot missing' '. /no/such/jsh/file 2>/dev/null; echo rc=$?' 'rc=1'

# Here-documents: body runs to a line equal to the delimiter.
check 'heredoc basic' 'cat <<EOF
one
two
EOF' 'one
two'
check 'heredoc expands' 'x=planet
cat <<EOF
hello $x
EOF' 'hello planet'
check 'heredoc quoted literal' "x=planet
cat <<'EOF'
hello \$x
EOF" 'hello $x'
check 'heredoc then pipe' 'cat <<EOF | tr a-z A-Z
quiet
EOF' 'QUIET'
check 'heredoc then cmd' 'cat <<EOF; echo after
body
EOF' 'body
after'
check 'heredoc dash strips tabs' 'cat <<-EOF
	tabbed
	EOF' 'tabbed'
check 'heredoc feeds read' 'read a b <<EOF
x y
EOF
echo "$a-$b"' 'x-y'
check 'heredoc in loop' 'for n in 1 2
do
cat <<EOF
n=$n
EOF
done' 'n=1
n=2'

# exec: with a command it replaces the shell (so nothing after runs); bare exec
# is a no-op; exec with only a redirection applies it to the shell for good.
check 'exec replaces' 'exec echo gone
echo after' 'gone'
check 'exec bare noop' 'exec
echo still' 'still'
check 'exec perm redir' 'exec > /dev/null
echo hidden' ''

# Multi-line compound commands: the reader pulls continuation lines while a
# compound is open, so for/while/if/case/funcdef may span several lines.
check 'multiline for' 'for i in a b c
do
  echo $i
done' 'a
b
c'
check 'multiline for semi do' 'for i in 1 2; do
  echo $i
done' '1
2'
check 'multiline if' 'if true
then
  echo yes
else
  echo no
fi' 'yes'
check 'multiline while' 'i=0
while [ $i -lt 2 ]
do
  echo $i
  i=$((i+1))
done' '0
1'
check 'multiline case' 'for x in cat dog
do
  case $x in
    cat) echo meow ;;
    *) echo other ;;
  esac
done' 'meow
other'
check 'multiline funcdef' 'greet() {
  echo hi $1
}
greet world' 'hi world'
check 'multiline blank lines' 'for i in a b
do

  echo $i

done' 'a
b'
check 'multiline unterminated' 'for i in a b
do
  echo $i' 'missing done in for'

# The buffered (seekable-file) reader must pull continuation lines too.
check_file 'file: multiline for' 'for i in a b c
do
  echo $i
done
' 'a
b
c'
check_file 'file: multiline if nested' 'for i in 1 2
do
  if [ $i = 1 ]
  then
    echo one
  else
    echo other
  fi
done
' 'one
other'

# Invocation: -c runs a string, a named operand runs a script file.
check_args 'c: simple'        'hi'            -c 'echo hi'
check_args 'c: statements'    '10'            -c 'x=5; echo $((x*2))'
check_args 'c: multiline'     'a
b'                                            -c 'for i in a b
do
  echo $i
done'
check_args 'c: positionals'   '0=N 1=a 2=b #=2' -c 'echo "0=$0 1=$1 2=$2 #=$#"' N a b
check_args 'c: missing arg'   'jsh: -c requires an argument' -c
check_args 'c: unknown opt'   'jsh: unknown option -z'       -z
check_scriptfile 'file operand'      'echo "name=$0 a=$1 n=$#"' \
                 "name=$scfile a=one n=2" one two
check_scriptfile 'file operand loop' 'for i in p q
do
  echo $i
done' 'p
q'

# Globbing runs in a temp directory holding a known set of names, so the matches
# and their order are fixed. An absolute jsh path, since check_glob cd's away.
case $jsh in
/*) jshabs=$jsh ;;
*)  jshabs=$PWD/$jsh ;;
esac
globdir=$(mktemp -d)
trap 'rm -f "$scfile" "$srcfile"; rm -rf "$globdir"' EXIT
( cd "$globdir" && : > alpha && : > beta && : > gamma && : > .dot &&
  mkdir d && : > d/one.txt && : > d/two.txt )
check_glob() {	# NAME INPUT EXPECTED -- run INPUT in the glob dir
	name=$1
	got=$(cd "$globdir" && printf '%s\n' "$2" | "$jshabs" 2>&1)
	if [ "$got" = "$3" ]; then
		pass=$((pass + 1))
	else
		fail=$((fail + 1))
		printf 'FAIL: %s\n  input:    %s\n  expected: %s\n  got:      %s\n' \
			"$name" "$2" "$3" "$got"
	fi
}
check_glob 'glob star'      'echo *'        'alpha beta d gamma'
check_glob 'glob prefix'    'echo a*'       'alpha'
check_glob 'glob middle'    'echo *a*'      'alpha beta gamma'
check_glob 'glob question'  'echo ????a'    'alpha gamma'
check_glob 'glob class'     'echo [ab]*'    'alpha beta'
check_glob 'glob dir'       'echo d/*.txt'  'd/one.txt d/two.txt'
check_glob 'glob no match'  'echo zzz*'     'zzz*'
check_glob 'glob quoted'    'echo "*"'      '*'
check_glob 'glob escaped'   'echo \*'       '*'
check_glob 'glob dotfile'   'echo .*'       '.dot'
check_glob 'glob var'       "p='a*'; echo \$p"   'alpha'

# --version prints "jsh <version>" from the @version line and exits
want="jsh $(sed -n 's/^#define JSH_VERSION "\([^"]*\)".*@version.*/\1/p' jsh.c)"
got=$("$jsh" --version)
if [ "$got" = "$want" ]; then
	pass=$((pass + 1))
else
	fail=$((fail + 1))
	printf 'FAIL: --version\n  expected: %s\n  got:      %s\n' "$want" "$got"
fi

# -i forces prompts on a non-terminal stdin, and they go to standard error, so
# standard output stays just the commands' own output.
iout=$(printf 'echo hi\n' | "$jsh" -i 2>/dev/null)
if [ "$iout" = "hi" ]; then
	pass=$((pass + 1))
else
	fail=$((fail + 1))
	printf 'FAIL: -i stdout clean\n  expected: hi\n  got:      %s\n' "$iout"
fi

# The prompts appear on standard error, and PS1 takes effect from the next line.
ierr=$(printf 'echo hi\nPS1="jsh%% "\n' | "$jsh" -i 2>&1 >/dev/null)
case $ierr in
*"jsh% ")
	pass=$((pass + 1)) ;;
*)
	fail=$((fail + 1))
	printf 'FAIL: -i PS1 on stderr\n  got:      %s\n' "$ierr" ;;
esac

printf '\n%d passed, %d failed\n' "$pass" "$fail"
[ "$fail" -eq 0 ]
