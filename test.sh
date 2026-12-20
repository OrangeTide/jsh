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

# Words and quoting
check 'echo'            'echo hello world'                  'hello world'
check 'single quote'    "echo 'a  b'"                       'a  b'
check 'double quote'    'x=hi; echo "$x there"'             'hi there'
check 'field split'     'v="a b   c"; for w in $v; do echo [$w]; done' '[a]
[b]
[c]'

# Variables and expansion
check 'assign+use'      'a=5; echo $a'                      '5'
check 'arithmetic'      'echo $((2 + 3 * 4))'               '14'
check 'arith var'       'n=10; echo $((n / 2 - 1))'         '4'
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

# --version prints "jsh <version>" from the @version line and exits
want="jsh $(sed -n 's/^#define JSH_VERSION "\([^"]*\)".*@version.*/\1/p' jsh.c)"
got=$("$jsh" --version)
if [ "$got" = "$want" ]; then
	pass=$((pass + 1))
else
	fail=$((fail + 1))
	printf 'FAIL: --version\n  expected: %s\n  got:      %s\n' "$want" "$got"
fi

printf '\n%d passed, %d failed\n' "$pass" "$fail"
[ "$fail" -eq 0 ]
