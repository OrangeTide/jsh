#!/bin/sh
# Smoke-test the POSIX cmd utilities that no cross target builds: touch, ln,
# chmod, chown, chgrp and mknod. These need a permission, ownership, link or
# node model that only the host (POSIX) plat offers, so they are exercised here
# rather than under wine, dosbox or wasmtime. `make test-cmd-posix` builds the
# suite and runs this.
#
# chown and chgrp are set to the caller's own id (a no-op that must still
# succeed), since changing to another is not permitted without privilege, and
# mknod makes a fifo, which needs none.

if [ ! -f cmd/touch ]; then
    make cmd || exit 1
fi

B=$(cd cmd && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work" || exit 1

pass=0; fail=0
chk() { # label test-result (0 = ok)
    if [ "$2" -eq 0 ]; then
        pass=$((pass + 1))
    else
        fail=$((fail + 1))
        echo "FAIL: $1"
    fi
}

# touch creates a file.
"$B/touch" f.txt
[ -f f.txt ]; chk 'touch create' $?

# chmod sets the bits; read them back through the stat utility's octal mode.
"$B/chmod" 640 f.txt
mode=$("$B/stat" f.txt | sed -n 's/.*(\([0-7][0-7][0-7]\)).*/\1/p')
[ "$mode" = "640" ]; chk 'chmod 640' $?

# ln makes a hard link and (with -s) a symbolic link.
"$B/ln" f.txt hard.txt
[ -f hard.txt ]; chk 'ln hard' $?
"$B/ln" -s f.txt sym.txt
[ -L sym.txt ]; chk 'ln -s' $?

# chown and chgrp to the caller's own id must succeed.
"$B/chown" "$(id -u)" f.txt; chk 'chown self' $?
"$B/chgrp" "$(id -g)" f.txt; chk 'chgrp self' $?

# mknod makes a fifo (needs no privilege).
"$B/mknod" fifo p
[ -p fifo ]; chk 'mknod fifo' $?

printf '\n%d passed, %d failed\n' "$pass" "$fail"
[ "$fail" -eq 0 ]
