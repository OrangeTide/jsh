# Build jsh, the host POSIX shell. jsh.c also carries JOS and SKJEGG build
# variants, selected with -DJOS or -DSKJEGG, but those need headers from their
# respective trees and do not build here.

CC      ?= cc
CSTD    ?= -std=c99
CFLAGS  ?= -O2 -Wall -Wextra
CPPFLAGS ?= -D_POSIX_C_SOURCE=200809L

PREFIX  ?= /usr/local
BINDIR  ?= $(PREFIX)/bin
MANDIR  ?= $(PREFIX)/share/man/man1

PROG    = jsh
SRC     = jsh.c

$(PROG): $(SRC)
	$(CC) $(CSTD) $(CPPFLAGS) $(CFLAGS) -o $@ $(SRC)

test: $(PROG)
	./test.sh

install: $(PROG)
	mkdir -p $(DESTDIR)$(BINDIR) $(DESTDIR)$(MANDIR)
	cp $(PROG) $(DESTDIR)$(BINDIR)/$(PROG)
	cp jsh.1 $(DESTDIR)$(MANDIR)/jsh.1

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(PROG) $(DESTDIR)$(MANDIR)/jsh.1

clean:
	rm -f $(PROG)

.PHONY: test install uninstall clean
