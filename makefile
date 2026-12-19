PREFIX ?= /usr/local
BINDIR = $(PREFIX)/bin
CFLAGS ?= -O2
WARN = -Wall -Wextra -pedantic -std=c11

SRC = $(wildcard src/*.c)
OBJ = $(SRC:src/%.c=build/%.o)
DEBUG_OBJ = $(SRC:src/%.c=build/debug/%.o)
SANITIZE = -fsanitize=address,undefined -fno-omit-frame-pointer

all: kilo

kilo: $(OBJ)
	$(CC) $(CFLAGS) $(OBJ) -o kilo $(LDFLAGS)

build/%.o: src/%.c src/kilo.h | build
	$(CC) $(CFLAGS) $(WARN) -c $< -o $@

build:
	mkdir -p build

# Debug build with AddressSanitizer and UBSan: catches out-of-bounds
# accesses, use-after-free and undefined behaviour as soon as they happen.
debug: kilo-debug
kilo-debug: $(DEBUG_OBJ)
	$(CC) -g $(SANITIZE) $(DEBUG_OBJ) -o kilo-debug

build/debug/%.o: src/%.c src/kilo.h | build/debug
	$(CC) -g -O1 $(SANITIZE) $(WARN) -c $< -o $@

build/debug:
	mkdir -p build/debug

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
	rm -rf build kilo kilo-debug

.PHONY: all debug test test-debug install uninstall clean
