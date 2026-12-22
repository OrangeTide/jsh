#!/bin/sh
# Smoke-test the DOS build (jsh-dos.exe) under dosbox. DOS gives jsh no external
# programs and no pipes, so this builds a tiny multi-call tool (echo, cat,
# upper, penv) with Open Watcom and drives the shell with a script fed in by
# DOS file redirection (jsh < in.txt > out.txt). It exercises the serial
# machinery: spawn-and-wait, the temp-file pipeline, temp-file $(...) capture,
# redirects (including the DOS append seek), and env inheritance.
#
# Requires Open Watcom (owcc) and dosbox. WATCOM must be set and point at the
# install; $(WATCOM)/binw supplies dos4gw.exe and the stub. Uses the SDL dummy
# video/audio drivers, so no X display is needed.

: "${WATCOM:=$HOME/owc}"
export WATCOM
PATH="$WATCOM/binl:$WATCOM/binw:$PATH"
export PATH
INCLUDE="$WATCOM/h"       # owcc -b dos4g wants the DOS headers here
export INCLUDE

command -v owcc   >/dev/null 2>&1 || { echo "skip: owcc not found (set WATCOM)"; exit 0; }
command -v dosbox >/dev/null 2>&1 || { echo "skip: dosbox not found"; exit 0; }
[ -f "$WATCOM/binw/dos4gw.exe" ] || { echo "skip: dos4gw.exe not found under $WATCOM/binw"; exit 0; }

[ -f jsh-dos.exe ] || make port-dos

run=$(mktemp -d)
conf="$run/dosbox.conf"
trap 'rm -rf "$run"' EXIT

# The test toolset, portable across Open Watcom (DOS) and the C library. DOS
# hands argv[0] upper-cased, so applet matching ignores case.
cat > "$run/tool.c" <<'EOF'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <io.h>
#include <fcntl.h>
static const char *applet(const char *a){const char *b=a,*p;for(p=a;*p;p++)if(*p=='\\'||*p=='/')b=p+1;return b;}
static int is(const char *n,const char *w){for(;*w;n++,w++){int c=(*n>='A'&&*n<='Z')?*n-'A'+'a':*n;if(c!=*w)return 0;}return 1;}
int main(int argc,char **argv){
    const char *n=applet(argv[0]); int i,c;
    setmode(0,O_BINARY); setmode(1,O_BINARY);
    if(is(n,"echo")){for(i=1;i<argc;i++){if(i>1)putchar(' ');fputs(argv[i],stdout);}putchar('\n');return 0;}
    if(is(n,"cat")){while((c=getchar())!=EOF)putchar(c);return 0;}
    if(is(n,"upper")){while((c=getchar())!=EOF)putchar(c>='a'&&c<='z'?c-'a'+'A':c);return 0;}
    if(is(n,"penv")){const char *v=argc>1?getenv(argv[1]):0;fputs(v?v:"",stdout);putchar('\n');return 0;}
    fprintf(stderr,"tool: unknown applet %s\n",n);return 2;
}
EOF
owcc -std=c99 -b dos4g -O2 -o "$run/tool.exe" "$run/tool.c"
for a in echo cat upper penv; do cp "$run/tool.exe" "$run/$a.exe"; done
cp jsh-dos.exe "$run/jsh.exe"
cp "$WATCOM/binw/dos4gw.exe" "$run/"

# The script fed to jsh, and the output it should produce. One dosbox run; state
# (an exported variable) persists across the lines, which the cases allow for.
printf '%s\n' \
    'echo hello world' \
    'echo hi | upper' \
    'echo written > wt.txt' \
    'cat < wt.txt' \
    'echo one > ap.txt' \
    'echo two >> ap.txt' \
    'cat < ap.txt' \
    'cat <<EOF' \
    'hd body' \
    'EOF' \
    'echo [$(echo nested)]' \
    'echo $(echo hi | upper)' \
    'export X=1' \
    'penv X' \
    'for i in a b c; do echo $i; done' \
    'false || echo ok' \
    'true && echo yep' \
    ':' \
    'echo $?' \
    'echo done # x' \
    'test -z "" && echo yes' \
    '[ abc = abc ] && echo yes' \
    '[ abc != xyz ] && echo yes' \
    '[ 3 -lt 10 ] && echo yes' \
    '[ ! -z abc ] && echo yes' \
    '[ a = b ]; echo $?' \
    'echo x > tf.txt' \
    '[ -f tf.txt ] && echo yes' \
    '[ -e nofile ] || echo no' \
    'set a b c' \
    'shift' \
    'echo $#' \
    'printf '\''%s-%d\n'\'' hi 42' \
    'alias al="echo hi"' \
    'al' \
    'alias al2="echo one"' \
    'al2 two' \
    'alias a1="echo A"' \
    'alias b1="a1 B"' \
    'b1 C' \
    'alias sx="echo y"' \
    'alias sx' \
    'alias e1=echo' \
    'e1 hi' \
    'unalias e1' \
    'path set C:/one' \
    'path add C:/two' \
    'path add C:/one' \
    'path prepend C:/zero' \
    'path rm C:/two' \
    'path' \
    'path set C:/Bin' \
    'path add c:/bin' \
    'path' \
    'echo ok2' > "$run/in.txt"

want=$(printf '%s\n' hello\ world HI written one two 'hd body' '[nested]' HI 1 a b c ok yep 0 done \
    yes yes yes yes yes 1 yes no 2 hi-42 hi 'one two' 'A B C' 'alias sx=echo y' hi \
    C:/zero C:/one C:/Bin ok2)

cat > "$conf" <<EOF
[autoexec]
set DOS4G=quiet
mount c $run
c:
jsh.exe < in.txt > out.txt
exit
EOF

SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy dosbox -conf "$conf" -exit >/dev/null 2>&1

got=$(tr -d '\r' < "$run/OUT.TXT" 2>/dev/null)
if [ "$got" = "$want" ]; then
    echo "DOS smoke test passed"
    exit 0
fi
echo "DOS smoke test FAILED"
echo "--- expected ---"; printf '%s\n' "$want"
echo "--- got ---";      printf '%s\n' "$got"
exit 1
