PREFIX ?= /usr/local
BINDIR = $(PREFIX)/bin
CFLAGS ?= -O2
WARN = -Wall -Wextra -pedantic -std=c99

all: kilo

kilo: kilo.c
	$(CC) $(CFLAGS) $(WARN) kilo.c -o kilo

# Debug build with AddressSanitizer and UBSan: catches out-of-bounds
# accesses, use-after-free and undefined behaviour as soon as they happen.
debug: kilo-debug
kilo-debug: kilo.c
	$(CC) -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer $(WARN) kilo.c -o kilo-debug

# End-to-end tests in a pseudo-terminal (needs python3 and `pip install pyte`).
test: kilo
	python3 tests/test_kilo.py

test-debug: kilo-debug
	KILO=./kilo-debug ASAN_OPTIONS=detect_leaks=0 python3 tests/test_kilo.py

install: kilo
	install -d $(DESTDIR)$(BINDIR)
	install -m 0755 kilo $(DESTDIR)$(BINDIR)/kilo

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/kilo

clean:
	rm -f kilo kilo-debug

.PHONY: all debug test test-debug install uninstall clean
