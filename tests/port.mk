# Builds and runs the port's own C tests, for what upstream's suite leaves out,
# the example programs, and a program that uses an installation.

P := $B/port-tests

PORT_TESTS := shm-test fuse-test cursor-test egl-test trap-test trace-test logger-test stream-test fixes-test memory-test
PORT_CHECKS := $(PORT_TESTS:%=run-%) run-examples check-install check-api check-inlined check-protocol check-entries check-dtd

.PHONY: test-port $(PORT_CHECKS)
test-port: $(PORT_CHECKS)

PORT_CFLAGS := -O1 -g -D_GNU_SOURCE -Wall -Wextra -Wno-deprecated-declarations -Icabi/include -I$(GEN)

$P/shm-test: $(CLIENT) $(SERVER)
$P/fuse-test: $(CLIENT) $(SERVER)
$P/cursor-test: $(CLIENT) $(SERVER) $(CURSOR)
$P/egl-test: $(EGL)
$P/trap-test: $(CLIENT)
$P/trace-test: $(CLIENT) $(SERVER)
$P/logger-test: $(CLIENT) $(SERVER)
$P/stream-test: $(CLIENT) $(SERVER)
$P/fixes-test: $(CLIENT) $(SERVER)
$P/memory-test: $(LIBRARIES)

$P/%: tests/%.c tests/harness.h tests/pair.h $(GEN)/wayland-client-protocol.h $(GEN)/wayland-server-protocol.h
	@mkdir -p $(@D)
	$(CC) $(PORT_CFLAGS) $< $(filter $B/lib/%,$^) -Wl,-rpath,$(abspath $B/lib) -o $@

$(PORT_TESTS:%=run-%): run-%: $P/% | $(TEST_RUNTIME_DIR)
	@if XDG_RUNTIME_DIR=$(TEST_RUNTIME_DIR) timeout 60 $< > $P/$*.log 2>&1; \
	then echo "ok   $*$$(sed -n 's/^\([0-9]*\) tests, .*/ (\1 tests)/p' $P/$*.log)"; \
	else echo "FAIL $*: see $P/$*.log"; false; fi

run-examples: $(EXAMPLES) | $(TEST_RUNTIME_DIR)
	@mkdir -p $P
	@if XDG_RUNTIME_DIR=$(TEST_RUNTIME_DIR) sh tests/examples.sh $(abspath $B/examples) $(abspath $P/examples) > $P/examples.log 2>&1; \
	then echo "ok   examples"; else echo "FAIL examples: see $P/examples.log"; false; fi

check-install: all
	@mkdir -p $P
	@if { $(MAKE) --no-print-directory install DESTDIR=$(abspath $P/install) && \
		CC='$(CC)' sh tests/install.sh $(abspath $P/install) $(LIBDIR) $(abspath $P); } > $P/install.log 2>&1; \
	then echo "ok   install"; else echo "FAIL install: see $P/install.log"; false; fi

# The index of the API is complete, and right about where everything is.
check-api: $(LIBRARIES)
	@sh tests/api.sh $B/lib && echo "ok   api.tsv"

# Messages take a third to two thirds longer if every access to memory calls the check
# for null. `load` in src/native.blood says when that happens, and what helps.
check-inlined: $(CLIENT) $(SERVER)
	@sh tests/inlined.sh $^ && echo "ok   null check inlined"

# What the repository has of the scanner's work is what it would write now.
GENERATED_CODE := native/wayland-protocol.c src/client/protocol.blood src/server/protocol.blood \
	examples/src/xdg_shell_client.blood examples/src/xdg_shell_server.blood \
	examples/desktop/src/xdg.blood examples/desktop/src/xdg_server.blood

check-protocol: $(SCANNER)
	@mkdir -p $(addprefix $P/protocol/,$(dir $(GENERATED_CODE)))
	@$(call write_protocol,$P/protocol)
	@for f in $(GENERATED_CODE); do diff -u $$f $P/protocol/$$f || exit 1; done; echo "ok   generated protocol code"

# So do the functions that C programs call.
check-entries:
	@sh cabi/entries.sh $(abspath $P/entries)
	@for f in src/entries.blood native/entries.h; do diff -u cabi/$$f $P/entries/$$f || exit 1; done; echo "ok   entries of the C functions"

# The scanner carries a copy of the document type definition.
check-dtd:
	@sed -n '/^pub const DTD/,/^"""/p' scanner/src/dtd.blood | sed '1d;$$d' | diff -u protocol/wayland.dtd - && echo "ok   wayland.dtd"
