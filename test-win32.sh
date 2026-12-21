#!/bin/sh
# Smoke-test the Win32 build (jsh.exe) under wine. The shell needs external
# programs to spawn, which Windows does not provide here, so this builds a tiny
# multi-call tool (echo, cat, upper, penv) with mingw and puts it on the path
# wine hands the shell. It checks the spawn seam end to end: process creation,
# fd inheritance, pipes, redirects, command substitution and env inheritance.
#
# Requires mingw-w64 and wine. `make test-win32` builds and runs this; invoked
# on its own, it builds jsh.exe via make if it is missing.

set -e
WINCC=${WINCC:-x86_64-w64-mingw32-gcc}

command -v "$WINCC" >/dev/null 2>&1 || { echo "skip: $WINCC not found"; exit 0; }
command -v wine     >/dev/null 2>&1 || { echo "skip: wine not found"; exit 0; }

[ -f jsh.exe ] || make port-win32

bin=$(mktemp -d)
trap 'rm -rf "$bin" wt.txt ap.txt sc.txt ft.txt' EXIT

# The test toolset: one binary dispatching on its own name.
cat > "$bin/wintool.c" <<'EOF'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <io.h>
#include <fcntl.h>
static const char *applet(const char *a){const char *b=a,*p;for(p=a;*p;p++)if(*p=='\\'||*p=='/')b=p+1;return b;}
int main(int argc,char **argv){
    const char *n=applet(argv[0]); int i,c;
    _setmode(0,_O_BINARY); _setmode(1,_O_BINARY);
    if(!strncmp(n,"echo",4)){for(i=1;i<argc;i++){if(i>1)fputc(' ',stdout);fputs(argv[i],stdout);}fputc('\n',stdout);return 0;}
    if(!strncmp(n,"cat",3)){while((c=getchar())!=EOF)putchar(c);return 0;}
    if(!strncmp(n,"upper",5)){while((c=getchar())!=EOF)putchar(c>='a'&&c<='z'?c-'a'+'A':c);return 0;}
    if(!strncmp(n,"penv",4)){const char *v=argc>1?getenv(argv[1]):0;fputs(v?v:"",stdout);fputc('\n',stdout);return 0;}
    fprintf(stderr,"wintool: unknown applet %s\n",n);return 2;
}
EOF
"$WINCC" -std=c99 -O2 -o "$bin/wintool.exe" "$bin/wintool.c"
for a in echo cat upper penv; do cp "$bin/wintool.exe" "$bin/$a.exe"; done

export WINEDEBUG=-all WINEPATH="$bin"
pass=0; fail=0
chk() {
    got=$(printf '%s\n' "$2" | wine jsh.exe 2>/dev/null)
    if [ "$got" = "$3" ]; then
        pass=$((pass + 1))
    else
        fail=$((fail + 1))
        printf 'FAIL: %s\n  input:    %s\n  expected: %s\n  got:      %s\n' \
            "$1" "$2" "$3" "$got"
    fi
}

chk 'simple'       'echo hello world'                                   'hello world'
chk 'pipe'         'echo hi | upper'                                    'HI'
chk 'redir out/in' 'echo written > wt.txt; cat < wt.txt'                'written'
chk 'append'       'echo one > ap.txt; echo two >> ap.txt; cat < ap.txt' 'one
two'
chk 'cmdsub'       'echo [$(echo nested)]'                              '[nested]'
chk 'cmdsub pipe'  'echo $(echo hi | upper)'                            'HI'
chk 'env inherit'  'export X=1; penv X'                                 '1'
chk 'unexported'   'Y=2; penv Y'                                        ''
chk 'for loop'     'for i in a b c; do echo $i; done'                   'a
b
c'
chk 'and/or'       'false || echo ok; true && echo yep'                 'ok
yep'
chk 'status'       ': ; echo $?'                                        '0'
chk 'comment'      'echo done # x'                                      'done'

# The builtins that need no external program. test/[ exercises the new
# port_filestat seam (the -f and -d predicates); the rest are self-contained.
chk 'test empty'   'test -z "" && echo yes'                             'yes'
chk 'test streq'   '[ abc = abc ] && echo yes'                          'yes'
chk 'test strne'   '[ abc != xyz ] && echo yes'                         'yes'
chk 'test int'     '[ 3 -lt 10 ] && echo yes'                           'yes'
chk 'test negate'  '[ ! -z abc ] && echo yes'                           'yes'
chk 'test false'   '[ a = b ]; echo $?'                                 '1'
chk 'test file'    'echo x > ft.txt; [ -f ft.txt ] && echo yes'         'yes'
chk 'test dir'     '[ -d . ] && echo yes'                               'yes'
chk 'test noent'   '[ -e no_such_file ] || echo no'                     'no'
chk 'shift'        'set a b c; shift; echo $#'                          '2'
chk 'printf'       "printf '%s-%d\\n' hi 42"                            'hi-42'
chk 'alias'        "alias g='echo hi'; g"                               'hi'
chk 'alias args'   "alias g='echo one'; g two"                          'one two'
chk 'alias chain'  "alias a='echo A'; alias b='a B'; b C"              'A B C'
chk 'alias show'   "alias x='echo y'; alias x"                          'alias x=echo y'
chk 'unalias'      "alias x=echo; unalias x; alias x; echo gone"        'gone'

# path edits PATH in the native ';'-separated format; the builtin is the
# portable way to do it, so the test never writes the separator itself.
chk 'path set'     'path set C:/one; path'                              'C:/one'
chk 'path add'     'path set C:/one; path add C:/two; path add C:/one; path' 'C:/one
C:/two'
chk 'path prepend' 'path set C:/one; path prepend C:/zero; path'        'C:/zero
C:/one'
chk 'path rm'      'path set C:/a; path add C:/b; path rm C:/a; path'   'C:/b'
chk 'path nocase'  'path set C:/Bin; path add c:/bin; path'            'C:/Bin'

# A script read from a regular file (not a pipe) turns on the cooked reader's
# block buffering. The shell must not read ahead past the line it is running, so
# a command that reads standard input still inherits the rest of the file.
chkf() {
    printf '%s' "$2" > sc.txt
    got=$(wine jsh.exe < sc.txt 2>/dev/null)
    if [ "$got" = "$3" ]; then
        pass=$((pass + 1))
    else
        fail=$((fail + 1))
        printf 'FAIL: %s\n  expected: %s\n  got:      %s\n' "$1" "$3" "$got"
    fi
}

chkf 'file: cat drains leftover' 'echo one
cat
LEFTOVER LINE
more
' 'one
LEFTOVER LINE
more'

chkf 'file: multi-line + blank' 'echo a
echo b

echo c
' 'a
b
c'

# A long script (~5 KB) forces a refill across the read-ahead block boundary;
# every line must still run, in order. Built in a loop so no literal is huge.
long_in=''; long_out=''
i=1
while [ "$i" -le 600 ]; do
    long_in="${long_in}echo L$i
"
    long_out="${long_out}L$i
"
    i=$((i + 1))
done
chkf 'file: across block boundary' "$long_in" "$(printf '%s' "$long_out")"

printf '\n%d passed, %d failed\n' "$pass" "$fail"
[ "$fail" -eq 0 ]
