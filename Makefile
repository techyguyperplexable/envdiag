PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin
MANDIR ?= $(PREFIX)/share/man

CC ?= cc
CPPFLAGS ?=
CFLAGS ?= -O2 -g
LDFLAGS ?=

CPPFLAGS += -Ilib -D_GNU_SOURCE -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L
WARN_CFLAGS := -Wall -Wextra -Wpedantic -Wformat=2 -Wmissing-prototypes -Wstrict-prototypes

PROGRAM := envdiag
BUILD_DIR := build
SRC := \
	src/main.c \
	src/title.c \
	src/report.c \
	src/explain.c \
	src/run.c \
	src/sandbox.c \
	lib/util.c \
	lib/envset.c \
	lib/diagnostics.c
OBJ := $(patsubst %.c,$(BUILD_DIR)/%.o,$(SRC))

.PHONY: all clean distclean check install uninstall

all: $(PROGRAM)

$(PROGRAM): $(OBJ)
	$(CC) $(CFLAGS) $(WARN_CFLAGS) $(CPPFLAGS) $(LDFLAGS) -o $@ $(OBJ)

$(BUILD_DIR)/%.o: %.c lib/envdiag.h | $(BUILD_DIR)
	mkdir -p "$(dir $@)"
	$(CC) $(CFLAGS) $(WARN_CFLAGS) $(CPPFLAGS) -c -o $@ $<

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

check: all
	ENVDIAG_BIN="$(CURDIR)/$(PROGRAM)" tests/run-tests.sh

install: all
	install -d "$(DESTDIR)$(BINDIR)"
	install -m 0755 "$(PROGRAM)" "$(DESTDIR)$(BINDIR)/$(PROGRAM)"
	install -d "$(DESTDIR)$(MANDIR)/man1"
	install -m 0644 docs/envdiag.1 "$(DESTDIR)$(MANDIR)/man1/envdiag.1"

uninstall:
	rm -f "$(DESTDIR)$(BINDIR)/$(PROGRAM)"
	rm -f "$(DESTDIR)$(MANDIR)/man1/envdiag.1"

clean:
	rm -rf "$(BUILD_DIR)" "$(PROGRAM)"

distclean: clean
