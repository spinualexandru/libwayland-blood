# Builds the C-compatible libraries and wayland-scanner, and checks them against
# upstream. Blood programs need none of this: they depend on the packages.
#
#   make            the libraries, the scanner and the headers, in build/
#   make LTO=thin   the same with link-time optimization, which needs LLVM's ld.lld
#   make install    puts those where C programs find them, under $(PREFIX)
#   make examples   the example programs, in build/examples/
#   make desktop    the compositor and the clients of the video, in build/desktop/
#   make video      runs them and makes the video again; needs FFmpeg
#   make test       every test; needs an upstream checkout in $(UPSTREAM)
#   make protocol   writes the generated code that is in the repository again
#   make upgrade    moves to the latest Blood, or to VERSION, and tests that

UPSTREAM ?= ../libwayland
BLOOD ?= blood
OBJCOPY ?= objcopy
NM ?= nm

PREFIX ?= /usr/local
LIBDIR ?= $(PREFIX)/lib
# Where libwayland-cursor looks for themes last.
ICONDIR ?= $(PREFIX)/share/icons

# Link-time optimization of the libraries: off, thin or full. Without ld.lld, Blood
# leaves it out and does not say so.
LTO ?= off
ifneq ($(LTO),off)
ifeq ($(shell command -v ld.lld || command -v ld.lld-$$(clang -dumpversion | cut -d. -f1)),)
$(error LTO=$(LTO) needs LLVM's ld.lld)
endif
endif

B := build
GEN := $B/gen

# Builds take turns: two at once in one workspace can cancel each other.
BLOOD_BUILD = flock $B/.blood-lock $(BLOOD) build

.PHONY: all clean
all: libraries scanner headers

clean:
	rm -rf $B

## The scanner

SCANNER := $B/bin/wayland-scanner

.PHONY: scanner headers protocol
scanner: $(SCANNER)

$(SCANNER): workspace.blood package.lock scanner/package.blood $(wildcard scanner/src/*.blood)
	@mkdir -p $(@D)
	$(BLOOD_BUILD) wayland.scanner.main -o $@

headers: $(GEN)/wayland-client-protocol.h $(GEN)/wayland-server-protocol.h

$(GEN)/wayland-%-protocol.h: protocol/wayland.xml $(SCANNER)
	@mkdir -p $(@D)
	$(SCANNER) -s $*-header $< $@

# What the scanner writes for the packages is in the repository, so that Blood
# programs can use them without running it. $1 is the folder to put it in.
define write_protocol
$(SCANNER) -s public-code protocol/wayland.xml $1/native/wayland-protocol.c
$(SCANNER) -s blood-client wayland.client protocol/wayland.xml $1/src/client/protocol.blood
$(SCANNER) -s blood-server wayland.server protocol/wayland.xml $1/src/server/protocol.blood
$(SCANNER) -s blood-client wayland.examples.client $(XDG_SHELL) $1/examples/src/xdg_shell_client.blood
$(SCANNER) -s blood-server wayland.examples.server $(XDG_SHELL) $1/examples/src/xdg_shell_server.blood
$(SCANNER) -s blood-client desktop.xdg $(XDG_SHELL) $1/examples/desktop/src/xdg.blood
$(SCANNER) -s blood-server desktop.xdg.server $(XDG_SHELL) $1/examples/desktop/src/xdg_server.blood
endef

XDG_SHELL := examples/protocol/xdg-shell.xml

protocol: $(SCANNER)
	$(call write_protocol,.)
	sh cabi/entries.sh $(CURDIR)/cabi

## The libraries

# The version upstream gives its libraries for the release this is a port of.
LIB_VERSION := 26.90
CLIENT := $B/lib/libwayland-client.so.0.$(LIB_VERSION)
SERVER := $B/lib/libwayland-server.so.0.$(LIB_VERSION)
CURSOR := $B/lib/libwayland-cursor.so.0.$(LIB_VERSION)
EGL := $B/lib/libwayland-egl.so.1.$(LIB_VERSION)
LIBRARIES := $(CLIENT) $(SERVER) $(CURSOR) $(EGL)
# The names that programs look for, and the names for the linker.
SONAMES := $(basename $(basename $(LIBRARIES)))
LINK_NAMES := $(basename $(SONAMES))

.PHONY: libraries
libraries: $(LIBRARIES)

CORE_SOURCES := workspace.blood package.blood $(wildcard native/*.c native/*.h) cabi/include/wayland-util.h \
	$(filter-out %_tests.blood,$(wildcard src/*.blood src/*/*.blood))

# One archive holds the C entry points of three libraries. The fourth calls the
# client library instead of containing it.
$B/libwayland.a: $(CORE_SOURCES) $B/lto cabi/package.blood $(wildcard cabi/src/*.blood cabi/native/*varargs*) \
		cabi/native/entries.c cabi/native/entries.h
	@mkdir -p $(@D)
	$(BLOOD_BUILD) wayland.cabi --emit staticlib --lto $(LTO) -o $@

$B/libwayland-cursor.a: $(CORE_SOURCES) $B/lto cabi/cursor/package.blood $(wildcard cabi/cursor/src/*.blood)
	@mkdir -p $(@D)
	$(BLOOD_BUILD) wayland.cabi.cursor --emit staticlib --lto $(LTO) -o $@

$B/entries.o: cabi/native/entries.S cabi/native/entries.h
	@mkdir -p $(@D)
	$(CC) -c $< -o $@

# After a failed check, a call of the cursor library returns. Anywhere else the
# program ends.
$B/trap.o $B/cursor-trap.o: cabi/native/trap.c
	@mkdir -p $(@D)
	$(CC) -O2 -g -fPIC -Wall -Wextra $(TRAP_FLAGS) -c $< -o $@

$B/cursor-trap.o: TRAP_FLAGS := -DTRAPS_RETURN

$B/icon-dir.o: cabi/cursor/native/icon-dir.c $B/icon-dir
	$(CC) -O2 -g -fPIC -Wall -Wextra -DICONDIR='"$(ICONDIR)"' -c $< -o $@

# Each holds a setting, and only changes with it.
$B/icon-dir: SETTING = $(ICONDIR)
$B/lto: SETTING = $(LTO)
$B/icon-dir $B/lto: FORCE
	@mkdir -p $(@D)
	@echo '$(SETTING)' | cmp -s - $@ || echo '$(SETTING)' > $@

.PHONY: FORCE
FORCE:

$(CLIENT): cabi/client.map $B/libwayland.a $B/trap.o $B/entries.o
$(SERVER): cabi/server.map $B/libwayland.a $B/trap.o $B/entries.o
$(EGL): cabi/egl.map $B/libwayland.a $B/trap.o $B/entries.o
$(CURSOR): cabi/cursor.map $B/libwayland-cursor.a $B/cursor-trap.o $B/icon-dir.o $(CLIENT)

SYSTEM_LIBS := -lpthread -lm -ldl

# Each library exports exactly the symbols of the C one, which its version script
# lists. The linker drops the parts of the archive that these do not reach. The
# soname is the file's name without the last two numbers.
$(LIBRARIES): soname = $(basename $(basename $(@F)))
# The objects come first, and muldefs makes what they define count: the entries in
# place of the exported functions, and the settings of trap.c in place of the runtime's.
$(LIBRARIES):
	@mkdir -p $(@D)
	$(CC) -shared -o $@ -Wl,-soname,$(soname) \
		-Wl,--version-script=$(filter %.map,$^) -Wl,--no-undefined-version -Wl,--no-undefined \
		-Wl,--gc-sections -Wl,-z,muldefs $(filter %.o,$^) \
		-Wl,--whole-archive $(filter %.a,$^) -Wl,--no-whole-archive \
		$(filter $B/lib/%,$^) $(SYSTEM_LIBS)
	ln -sf $(@F) $(@D)/$(soname)
	ln -sf $(soname) $(@D)/$(basename $(soname))

## The installation

PC_FILES := $(patsubst cabi/pkgconfig/%.in,%,$(wildcard cabi/pkgconfig/*.pc.in))

.PHONY: install
install: all
	install -d $(addprefix $(DESTDIR)$(PREFIX)/,bin include share/wayland share/aclocal) $(DESTDIR)$(LIBDIR)/pkgconfig
	install $(SCANNER) $(DESTDIR)$(PREFIX)/bin
	install -m 644 $(wildcard cabi/include/*.h) $(GEN)/wayland-client-protocol.h $(GEN)/wayland-server-protocol.h $(DESTDIR)$(PREFIX)/include
	install $(LIBRARIES) $(DESTDIR)$(LIBDIR)
	cp -P $(SONAMES) $(LINK_NAMES) $(DESTDIR)$(LIBDIR)
	install -m 644 protocol/wayland.xml protocol/wayland.dtd scanner/wayland-scanner.mk $(DESTDIR)$(PREFIX)/share/wayland
	install -m 644 scanner/wayland-scanner.m4 $(DESTDIR)$(PREFIX)/share/aclocal
	@for f in $(PC_FILES); do \
		sed -e 's|@prefix@|$(PREFIX)|' -e 's|@libdir@|$(LIBDIR:$(PREFIX)/%=$${prefix}/%)|' cabi/pkgconfig/$$f.in \
			> $(DESTDIR)$(LIBDIR)/pkgconfig/$$f && chmod 644 $(DESTDIR)$(LIBDIR)/pkgconfig/$$f || exit 1; \
	done

## The examples

EXAMPLES := $B/examples/globals $B/examples/window $B/examples/compositor

.PHONY: examples
examples: $(EXAMPLES)

$(EXAMPLES): $(CORE_SOURCES) examples/package.blood $(wildcard examples/src/*.blood)
	@mkdir -p $(@D)
	$(BLOOD_BUILD) wayland.examples.$(@F).main -o $@

## The desktop and its video

DESKTOP := $(addprefix $B/desktop/,record term cells drop paint code)

.PHONY: desktop video
desktop: $(DESKTOP)

$(DESKTOP): $(CORE_SOURCES) examples/desktop/package.blood $(wildcard examples/desktop/src/*.blood)
	@mkdir -p $(@D)
	$(BLOOD_BUILD) desktop.$(@F).main -o $@

FFMPEG ?= ffmpeg
VIDEO := examples/media/desktop

# The script starts the clients by their names, and one of them shows a file from
# the folder with the sources.
video: SHELL := bash
video: .SHELLFLAGS := -o pipefail -c
video: $(DESKTOP) | $(TEST_RUNTIME_DIR)
	cd examples/desktop/src && \
	XDG_RUNTIME_DIR=$(TEST_RUNTIME_DIR) DESKTOP_FONTS=../fonts PATH="$(abspath $B/desktop):$$PATH" record | \
	$(FFMPEG) -loglevel warning -stats -y \
		-f rawvideo -pixel_format bgr0 -video_size 1920x1080 -framerate 60 -i - \
		-vf scale=out_color_matrix=bt709:out_range=tv,format=yuv420p \
		-colorspace bt709 -color_primaries bt709 -color_trc bt709 -color_range tv \
		-c:v libx264 -preset slow -crf 18 -movflags +faststart $(abspath $(VIDEO).mp4)
	$(FFMPEG) -loglevel warning -y -ss 32.8 -i $(VIDEO).mp4 -frames:v 1 -update 1 -vf scale=1280:-1 $(VIDEO).png

# Blood verifies the whole workspace's lockfile before any build or check,
# even though only the scanner imports xml.
.PHONY: fetch
fetch:
	$(BLOOD) pkg fetch

$(SCANNER) $B/libwayland.a $B/libwayland-cursor.a $(EXAMPLES) $(DESKTOP) check: | fetch

## The tests

.PHONY: test check
test: check test-port test-upstream

check:
	$(BLOOD) check
	$(BLOOD) lint
	$(BLOOD) test

# Where the tests put their sockets. The path of a socket can only be 107 bytes
# long, so set this if the checkout is somewhere deep.
TEST_RUNTIME_DIR ?= $(abspath $B/run)

$(TEST_RUNTIME_DIR):
	mkdir -p -m 700 $@

include tests/port.mk tests/upstream.mk

## Another version of Blood

.PHONY: upgrade
upgrade:
	@BLOOD='$(BLOOD)' UPSTREAM='$(UPSTREAM)' sh upgrade.sh $(VERSION)
