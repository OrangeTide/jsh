# jsh is jsh.c plus one platform file (plat-<plat>.c) that implements the seam
# in port.h. Each platform is described parametrically by four make variables:
#
#   CC_<plat>     the compiler (a cross-compiler for a foreign target)
#   FLAGS_<plat>  the -D capability flags that match the plat file (see port.h)
#   OUT_<plat>    the binary name
#   TEST_<plat>   the test script, if the platform can be run here
#
# Then `make port-<plat>` builds it and `make test-<plat>` builds and tests it.
# Adding a platform is adding plat-<plat>.c and a block of these variables, not
# a new rule. Plain `make` builds the host (posix).

CC      ?= cc
CSTD    ?= -std=c99
CFLAGS  ?= -O2 -Wall -Wextra

# --- host POSIX: fork model, raw tty. Built and tested here. ---
CC_posix     ?= $(CC)
FLAGS_posix  ?= -D_POSIX_C_SOURCE=200809L -DPORT_HAVE_FORK -DPORT_HAS_RAW_TTY \
                -DPORT_HAVE_GLOB
OUT_posix    ?= jsh
TEST_posix   ?= test.sh

# macOS (Darwin) default volumes are case-insensitive, so the host build there
# gets PORT_PATH_NOCASE and the path builtin dedups the way the OS does; a Linux
# host stays case-sensitive. This is per-host, not per-filesystem, so a
# case-sensitive volume on macOS would still fold; see PORTING.md.
ifeq ($(shell uname -s),Darwin)
FLAGS_posix  += -DPORT_PATH_NOCASE
endif

# --- Win32: spawn model, inherited fds. Cross-built with mingw, run under wine. ---
CC_win32     ?= x86_64-w64-mingw32-gcc
FLAGS_win32  ?= -DPORT_INHERIT_FDS -DPORT_PATH_SEP="';'" -DPORT_PATH_NOCASE
OUT_win32    ?= jsh.exe
TEST_win32   ?= test-win32.sh

# --- JOS: spawn model, inherited fds, freestanding libc. Builds in the JOS tree only. ---
CC_jos       ?= cc
FLAGS_jos    ?= -DPORT_INHERIT_FDS -DPORT_NEED_JSHMAIN -DPORT_LIBC_FREESTANDING
OUT_jos      ?= jsh-jos

# --- DOS: spawn model, inherited fds, serial. Open Watcom, run under dosbox.
#     Needs owcc on PATH and WATCOM pointing at the install; the test also wants
#     $(WATCOM)/binw on PATH (the real-mode stub wstub.exe and dos4gw.exe). ---
WATCOM       ?= $(HOME)/owc
CC_dos       ?= owcc
FLAGS_dos    ?= -b dos4g -I$(WATCOM)/h -Wl,"op stub=$(WATCOM)/binw/wstub.exe" \
                -DPORT_INHERIT_FDS -DPORT_SERIAL -DPORT_PATH_SEP="';'" \
                -DPORT_PATH_NOCASE
OUT_dos      ?= jsh-dos.exe
TEST_dos     ?= test-dos.sh

# --- DOS (16-bit): spawn model, inherited fds, serial. ia16-elf-gcc, real mode.
#     Needs ia16-elf-gcc on PATH. The small memory model gives a 64 KB code and
#     a 64 KB data segment; -li86 supplies the DOS _spawn* family. The code must
#     fit the 64 KB code segment, so it needs -Os (it overflows at -O2). JSH_SMALL
#     selects the compact size profile (smaller arena, alias table and hash
#     cache), which cuts bss from ~42 KB to ~13 KB and leaves comfortable room in
#     the 64 KB data segment for the heap and stack. Not run here. ---
CC_dos16     ?= ia16-elf-gcc
FLAGS_dos16  ?= -mcmodel=small -Os -DJSH_SMALL -DPORT_INHERIT_FDS -DPORT_SERIAL \
                -DPORT_PATH_SEP="';'" -DPORT_PATH_NOCASE
OUT_dos16    ?= jsh-dos16.exe
TEST_dos16   ?= test-dos16.sh
LIBS_dos16   ?= -li86

# --- WASI: spawn model (but WASI cannot spawn), serial, stream capture.
#     Built with the wasi-sdk clang for wasm32-wasi and run under wasmtime.
#     WASI has no fork/spawn, so externals report "not found" and jsh is a
#     builtins-only shell; it has no dup/dup2, so PORT_CAPTURE_STREAM routes a
#     $(...) and a builtin's output redirect through the stdout stream. Set
#     WASI_SDK to the install if it is not at $(HOME)/wasi-sdk. ---
WASI_SDK     ?= $(HOME)/wasi-sdk
CC_wasi      ?= $(WASI_SDK)/bin/clang
# setjmp/longjmp on wasm needs LLVM's SjLj lowering (-wasm-enable-sjlj), lowered
# to the standard exception-handling proposal (-wasm-use-legacy-eh=false) that
# wasmtime and browsers accept; getpid needs the emulation library (WASI has no
# pid); _POSIX_C_SOURCE exposes open_memstream under c99.
FLAGS_wasi   ?= -D_POSIX_C_SOURCE=200809L -D_WASI_EMULATED_GETPID \
                -mllvm -wasm-enable-sjlj -mllvm -wasm-use-legacy-eh=false \
                -DPORT_INHERIT_FDS -DPORT_SERIAL -DPORT_CAPTURE_STREAM \
                -DPORT_HAVE_GLOB
OUT_wasi     ?= jsh.wasm
TEST_wasi    ?= test-wasi.sh
LIBS_wasi    ?= -lsetjmp -lwasi-emulated-getpid

# --- skjegg: spawn model, explicit fd map. Builds in the skjegg tree only. ---
CC_skjegg    ?= cc
FLAGS_skjegg ?= -DPORT_HAVE_KILL
OUT_skjegg   ?= jsh-skjegg

PREFIX  ?= /usr/local
BINDIR  ?= $(PREFIX)/bin
MANDIR  ?= $(PREFIX)/share/man/man1
# Where `make install-cmd` puts the optional utilities: a directory of their
# own, off the default PATH, so installing them never shadows a hosted system's
# own ls, cat and friends. Add it to PATH (or to jsh's PATH) to use them. A
# hobby OS or the WASI image, which wants these as its /bin, overrides CMDDIR to
# point straight there.
CMDDIR  ?= $(PREFIX)/libexec/jsh

SRC = jsh.c
HDR = port.h

# Pull the version straight out of the source, so the @version line in jsh.c
# is the one place it is defined.
VERSION := $(shell sed -n 's/^#define JSH_VERSION "\([^"]*\)".*@version.*/\1/p' $(SRC))

DISTFILES = jsh.c port.h plat-posix.c plat-jos.c plat-skjegg.c plat-win32.c \
            plat-dos.c plat-dos16.c plat-wasi.c Makefile README.md PORTING.md \
            NEWS jsh.1 test.sh test-win32.sh test-dos.sh test-dos16.sh \
            test-wasi.sh test-cmd-posix.sh test-cmd-win32.sh test-cmd-dos.sh \
            test-cmd-wasi.sh test-applets.sh
# The cmd/ suite ships under its own subdirectory in the tarball: every source
# and header (wildcards, so a new utility is picked up), its README and its
# ignore file. The shell's own plat-*.c, already in DISTFILES, are what the
# cmd cross builds link against, so no plat file is listed twice.
CMDDISTFILES = $(wildcard cmd/*.c cmd/*.h) cmd/README.md cmd/.gitignore
DISTNAME  = jsh-$(VERSION)

# --- Optional utilities (cmd/): a small coreutils-like suite, one C file per
#     utility. They reuse the shell's seam (port.h) for the primitives it
#     already exposes and add cmd/portx.h, a small extension seam the shell does
#     not need (mkdir, rename, ...). Each utility is cmd/<name>.c plus the shared
#     cmd/libcmd.c and the lifted cmd/xgetopt.c, linked with the host plat file
#     and the extension plat file cmd/platx-posix.c. Bringing the suite to a
#     platform is thus its plat-<plat>.c (already needed for jsh) plus a small
#     cmd/platx-<plat>.c. `make cmd` builds them for the host.
#     Some utilities only make sense where the platform supports them, so the
#     list is split: CMDS build everywhere, and CMDS_<plat> adds the ones that
#     platform's extension seam can offer (ln needs links; chmod, chown, chgrp
#     and mknod need a POSIX permission, ownership and node model). A platform
#     builds CMDS plus its own CMDS_<plat>.
CMDS      = echo cat pwd env true false ls rm mkdir mv cp rmdir wc head \
            tail cut stat sleep touch tr grep sed hexdump tee cmp uniq seq \
            sort mktemp
CMDS_posix = ln chmod chown chgrp mknod
CMDS_wasi  = ln
CMD_LIB   = cmd/libcmd.c cmd/xgetopt.c
CMD_PLATX = cmd/platx-posix.c
CMD_HDR   = cmd/libcmd.h cmd/xgetopt.h cmd/portx.h
CMD_BINS  = $(addprefix cmd/, $(CMDS) $(CMDS_posix))

all: port-posix

cmd: $(CMD_BINS)

cmd/%: cmd/%.c $(CMD_LIB) $(CMD_PLATX) $(CMD_HDR) $(HDR) plat-posix.c
	$(CC_posix) $(CSTD) $(CFLAGS) $(FLAGS_posix) -I. -o $@ \
	    $< $(CMD_LIB) $(CMD_PLATX) plat-posix.c

# Cross-build the whole suite for platform $*: each utility linked with that
# platform's plat file, its extension plat cmd/platx-<plat>.c, and the shared
# lib. The utilities need the directory reader (for ls), so the cmd build adds
# PORT_HAVE_GLOB even where the shell build for that platform does not (win32,
# dos); the plat file's reader is compiled in only for this build. Where the
# shell build already globs (wasi) the flag is simply redundant. Outputs land
# in cmd/<plat>/: make cmd-win32, make cmd-dos, make cmd-wasi.
CMDEXT_win32 = .exe
CMDEXT_dos   = .exe
CMDEXT_dos16 = .exe
CMDEXT_wasi  = .wasm

cmd-%: $(CMD_LIB) $(CMD_HDR) cmd/platx-%.c $(HDR) plat-%.c
	@mkdir -p cmd/$*
	@for c in $(CMDS) $(CMDS_$*); do \
	    out=cmd/$*/$$c$(CMDEXT_$*); \
	    echo "  CC   $$out"; \
	    $(CC_$*) $(CSTD) $(CFLAGS) $(FLAGS_$*) -DPORT_HAVE_GLOB -I. -o $$out \
	        cmd/$$c.c $(CMD_LIB) cmd/platx-$*.c plat-$*.c $(LIBS_$*) \
	        || exit 1; \
	done
	@echo "built the cmd suite for $* in cmd/$*/"

# Build any platform. $(CC_$*) and friends resolve the stem (posix, win32, ...)
# to that platform's variables.
port-%: $(SRC) plat-%.c $(HDR)
	$(CC_$*) $(CSTD) $(CFLAGS) $(FLAGS_$*) -o $(OUT_$*) $(SRC) plat-$*.c $(LIBS_$*)

# Build and test any platform that has a test script.
test-%: port-%
	./$(TEST_$*)

# Build and smoke-test the cmd suite. These run the utilities themselves (not
# the shell), so they are separate from test-<plat>. test-cmd-posix covers the
# host-only utilities (chmod, chown, ...) that the cross targets do not build.
test-cmd-posix: cmd
	./test-cmd-posix.sh

test-cmd-win32: cmd-win32
	./test-cmd-win32.sh

test-cmd-dos: cmd-dos
	./test-cmd-dos.sh

test-cmd-wasi: cmd-wasi
	./test-cmd-wasi.sh

# Convenience aliases for the host.
test: test-posix

# Build the browser demo's jsh.wasm into docs/ for local preview. Serve the
# docs/ directory with any static file server, then open index.html. The demo
# build adds PORT_WASI_HOST_SPAWN, so the page's imported /bin (ls, cat, ...)
# runs; the plain port-wasi build the smoke test uses leaves that import out.
# The demo's /bin is one multi-call wasm (cmd/box.c dispatching on argv[0]),
# not the thirty separate .wasm the suite would otherwise be; the page runs it
# with argv[0] set to the command name. Each applet keeps its own main, compiled
# with -Dmain=<name>_main so the names do not collide. sleep is left out: it
# would block the page's single thread.
BOX_CMDS = echo cat pwd env true false ls rm mkdir mv cp rmdir wc head tail \
           cut stat touch ln tr grep sed hexdump tee cmp uniq seq sort mktemp
BOXOBJ   = cmd/.boxobj

demo: $(SRC) plat-wasi.c $(HDR) cmd/box.c $(CMD_LIB) cmd/platx-wasi.c $(CMD_HDR)
	$(CC_wasi) $(CSTD) $(CFLAGS) $(FLAGS_wasi) -DPORT_WASI_HOST_SPAWN \
	    -o docs/jsh.wasm $(SRC) plat-wasi.c $(LIBS_wasi)
	@echo "built docs/jsh.wasm (with the demo /bin host bridge)"
	@mkdir -p $(BOXOBJ)
	@for u in $(BOX_CMDS); do \
	    echo "  CC   $(BOXOBJ)/$$u.o"; \
	    $(CC_wasi) $(CSTD) $(CFLAGS) $(FLAGS_wasi) -DPORT_HAVE_GLOB \
	        -Dmain=$${u}_main -I. -c cmd/$$u.c -o $(BOXOBJ)/$$u.o || exit 1; \
	done
	$(CC_wasi) $(CSTD) $(CFLAGS) $(FLAGS_wasi) -DPORT_HAVE_GLOB -I. \
	    -o docs/box.wasm cmd/box.c $(CMD_LIB) cmd/platx-wasi.c plat-wasi.c \
	    $(BOXOBJ)/*.o $(LIBS_wasi)
	@echo "built docs/box.wasm (the demo's multi-call /bin)"
	$(CC_wasi) $(CSTD) $(CFLAGS) -o docs/hello.wasm docs/hello.c
	@echo "built docs/hello.wasm (a sample external program for the demo)"

# Experimental: a single jsh-applets.wasm that runs the cmd suite in-process,
# so a plain wasmtime (no host import, no second module) runs ls, cat, grep and
# the rest. plat-wasi.c built with PORT_BUILTIN_APPLETS routes port_spawn to
# cmd/applets.c, which calls a utility's main directly. The utilities are built
# with -Dmain=<name>_main (so the names do not collide) and CMD_REDIRECTABLE_FDS
# (so the shell can point their stdin/stdout at a pipe's temporary file without a
# dup2 WASI lacks); jsh.c and plat-wasi.c are built without that macro, using the
# real descriptors. See cmd/applets.c for what this model does and does not get
# right across repeated calls. Run it with: make test-applets.
APPLETOBJ = cmd/.appletobj

port-wasi-applets: $(SRC) plat-wasi.c $(HDR) cmd/applets.c $(CMD_LIB) \
                   cmd/platx-wasi.c $(CMD_HDR)
	@mkdir -p $(APPLETOBJ)
	@for u in $(BOX_CMDS); do \
	    echo "  CC   $(APPLETOBJ)/$$u.o"; \
	    $(CC_wasi) $(CSTD) $(CFLAGS) $(FLAGS_wasi) -DPORT_HAVE_GLOB \
	        -DCMD_REDIRECTABLE_FDS -Dmain=$${u}_main -I. -c cmd/$$u.c \
	        -o $(APPLETOBJ)/$$u.o || exit 1; \
	done
	@for s in cmd/applets.c cmd/libcmd.c cmd/xgetopt.c cmd/platx-wasi.c; do \
	    o=$(APPLETOBJ)/`basename $$s .c`.o; \
	    echo "  CC   $$o"; \
	    $(CC_wasi) $(CSTD) $(CFLAGS) $(FLAGS_wasi) -DPORT_HAVE_GLOB \
	        -DCMD_REDIRECTABLE_FDS -I. -c $$s -o $$o || exit 1; \
	done
	$(CC_wasi) $(CSTD) $(CFLAGS) $(FLAGS_wasi) -DPORT_BUILTIN_APPLETS -I. \
	    -o jsh-applets.wasm $(SRC) plat-wasi.c $(APPLETOBJ)/*.o $(LIBS_wasi)
	@echo "built jsh-applets.wasm (the cmd suite linked in-process)"

test-applets: port-wasi-applets
	./test-applets.sh

version:
	@echo $(VERSION)

# Fail unless the tree is clean and tag v$(VERSION) names the current commit,
# so the tag and the JSH_VERSION #define cannot drift apart at release time.
release-check:
	@v=$(VERSION); \
	if ! git rev-parse --verify --quiet "refs/tags/v$$v" >/dev/null; then \
	    echo "release-check: no tag v$$v (jsh.c says $$v)" >&2; exit 1; \
	fi; \
	if [ "$$(git rev-parse "v$$v^{commit}")" != "$$(git rev-parse HEAD)" ]; then \
	    echo "release-check: tag v$$v is not at HEAD" >&2; exit 1; \
	fi; \
	if [ -n "$$(git status --porcelain)" ]; then \
	    echo "release-check: working tree is dirty" >&2; exit 1; \
	fi; \
	echo "release-check: v$$v ok"

dist: $(DISTFILES) $(CMDDISTFILES)
	rm -rf $(DISTNAME)
	mkdir -p $(DISTNAME)/cmd
	cp $(DISTFILES) $(DISTNAME)/
	cp $(CMDDISTFILES) $(DISTNAME)/cmd/
	tar czf $(DISTNAME).tar.gz $(DISTNAME)
	rm -rf $(DISTNAME)

# install puts only the shell on the system. The optional cmd/ utilities are a
# separate install-cmd into their own CMDDIR, so a hosted system is never
# blanketed with a second ls, cat and friends unless you ask for it.
install: port-posix
	mkdir -p $(DESTDIR)$(BINDIR) $(DESTDIR)$(MANDIR)
	cp $(OUT_posix) $(DESTDIR)$(BINDIR)/$(OUT_posix)
	cp jsh.1 $(DESTDIR)$(MANDIR)/jsh.1

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(OUT_posix) $(DESTDIR)$(MANDIR)/jsh.1

install-cmd: cmd
	mkdir -p $(DESTDIR)$(CMDDIR)
	for c in $(CMDS) $(CMDS_posix); do cp cmd/$$c $(DESTDIR)$(CMDDIR)/$$c; done
	@echo "installed the cmd utilities in $(DESTDIR)$(CMDDIR)"
	@echo "put that directory on PATH (or jsh's PATH) to use them"

uninstall-cmd:
	for c in $(CMDS) $(CMDS_posix); do rm -f $(DESTDIR)$(CMDDIR)/$$c; done
	-rmdir $(DESTDIR)$(CMDDIR)

clean:
	rm -f $(OUT_posix) $(OUT_win32) $(OUT_jos) $(OUT_skjegg) $(OUT_dos) \
	      $(OUT_dos16) $(OUT_wasi) jsh-applets.wasm $(DISTNAME).tar.gz \
	      $(CMD_BINS)
	rm -rf cmd/win32 cmd/dos cmd/dos16 cmd/wasi $(BOXOBJ) $(APPLETOBJ)

.PHONY: all cmd test test-cmd-posix test-cmd-win32 test-cmd-dos test-cmd-wasi \
        demo port-wasi-applets test-applets version release-check dist \
        install uninstall install-cmd uninstall-cmd clean
