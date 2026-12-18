PREFIX ?= /usr/local
BINDIR = $(PREFIX)/bin

all: kilo

kilo: kilo.c
	$(CC) kilo.c -o kilo -Wall -Wextra -pedantic -std=c99

install: kilo
	install -d $(DESTDIR)$(BINDIR)
	install -m 0755 kilo $(DESTDIR)$(BINDIR)/kilo

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/kilo

clean:
	rm -f kilo

.PHONY: all install uninstall clean

