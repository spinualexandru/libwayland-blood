# Builds upstream's own C test suite against the Blood libraries and runs it.
# Needs an upstream checkout in $(UPSTREAM).

T := $B/tests

.PHONY: test-upstream
test-upstream: upstream-suite upstream-scanner upstream-egl

TEST_CFLAGS := -std=c99 -O2 -g -D_POSIX_C_SOURCE=200809L -D_FILE_OFFSET_BITS=64 \
	-fvisibility=hidden -pthread -Wno-unused-result \
	-Icabi/include -I$(GEN) -I$B -I$T -I$(UPSTREAM)/src -I$(UPSTREAM)/tests

$(GEN)/wayland-%-protocol-core.h: protocol/wayland.xml $(SCANNER)
	@mkdir -p $(@D)
	$(SCANNER) -s $*-header -c $< $@

$T/tests-%-protocol.h: $(UPSTREAM)/protocol/tests.xml $(SCANNER)
	@mkdir -p $(@D)
	$(SCANNER) -s $*-header $< $@

$T/tests-protocol.c: $(UPSTREAM)/protocol/tests.xml $(SCANNER)
	@mkdir -p $(@D)
	$(SCANNER) -s public-code $< $@

# What upstream's build finds out about the system.
$B/config.h:
	@mkdir -p $(@D)
	printf '#define %s\n' HAVE_GETTID HAVE_PRCTL HAVE_SYS_PRCTL_H > $@

GENERATED := $B/config.h $T/tests-client-protocol.h $T/tests-server-protocol.h \
	$(patsubst %,$(GEN)/wayland-%.h,client-protocol server-protocol client-protocol-core server-protocol-core)

$T/%.o: $(UPSTREAM)/tests/%.c $(GENERATED)
	@mkdir -p $(@D)
	$(CC) $(TEST_CFLAGS) -c $< -o $@

$T/tests-protocol.o: $T/tests-protocol.c $(GENERATED)
	$(CC) $(TEST_CFLAGS) -c $< -o $@

$T/cpp-compile-test.o: $(UPSTREAM)/tests/cpp-compile-test.cpp $(GENERATED)
	$(CXX) $(filter-out -std=c99,$(TEST_CFLAGS)) -c $< -o $@

# The unit tests also call internal functions. Those come from an object that
# hides everything else.
$B/everything.o: $B/libwayland.a $B/trap.o
	$(LD) -r -z muldefs $B/trap.o --whole-archive $B/libwayland.a --no-whole-archive -o $@

$B/private.o: $B/everything.o cabi/private.syms
	$(OBJCOPY) --keep-global-symbols=cabi/private.syms $< $@

$T/libtest-runner.a: $(patsubst %,$T/%.o,test-runner test-helpers test-compositor)
	$(AR) rcs $@ $^

$T/exec-fd-leak-checker: $T/exec-fd-leak-checker.o $T/test-helpers.o
	$(CC) -o $@ $^

TESTS := array client compositor-introspection connection cpp-compile display \
	enum-validator event-loop fixed headers interface list map message newsignal \
	os-wrappers protocol-logger proxy queue resources sanity signal socket
TESTS := $(TESTS:%=%-test)

$T/display-test: $T/tests-protocol.o
$T/headers-test: $T/headers-protocol-test.o $T/headers-protocol-core-test.o

$(TESTS:%=$T/%): %: %.o $T/libtest-runner.a $B/private.o $(CLIENT) $(SERVER)
	$(CC) -o $@ $(filter %.o %.a,$^) $(CLIENT) $(SERVER) \
		-Wl,-rpath,$(abspath $B/lib) -Wl,--gc-sections $(SYSTEM_LIBS)

RUN_TESTS := $(TESTS:%=run-%)
.PHONY: upstream-suite $(RUN_TESTS)
upstream-suite: $(RUN_TESTS)

$(RUN_TESTS): run-%: $T/% $T/exec-fd-leak-checker | $(TEST_RUNTIME_DIR)
	@if XDG_RUNTIME_DIR=$(TEST_RUNTIME_DIR) TEST_SRC_DIR=$(abspath $(UPSTREAM)/tests) TEST_BUILD_DIR=$(abspath $T) \
		timeout 120 $< > $T/$*.log 2>&1; \
	then echo "ok   $*$$(sed -n 's/^\([0-9]*\) tests, .*/ (\1 tests)/p' $T/$*.log)"; \
	else echo "FAIL $*: see $T/$*.log"; false; fi

.PHONY: upstream-scanner
upstream-scanner: $(SCANNER)
	@mkdir -p $T/scanner
	@if TEST_DATA_DIR=$(abspath $(UPSTREAM)/tests/data) TEST_OUTPUT_DIR=$(abspath $T/scanner) SED=sed \
		WAYLAND_SCANNER=$(abspath $(SCANNER)) sh $(UPSTREAM)/tests/scanner-test.sh > $T/scanner.log 2>&1; \
	then echo "ok   scanner-test.sh"; else echo "FAIL scanner-test.sh: see $T/scanner.log"; false; fi

$T/wayland-egl-abi-check: $(UPSTREAM)/egl/wayland-egl-abi-check.c
	@mkdir -p $(@D)
	$(CC) -Icabi/include -o $@ $<

.PHONY: upstream-egl
upstream-egl: $T/wayland-egl-abi-check $(EGL)
	@$< && echo "ok   wayland-egl-abi-check"
	@WAYLAND_EGL_LIB=$(EGL) NM=$(NM) sh $(UPSTREAM)/egl/wayland-egl-symbols-check && echo "ok   wayland-egl-symbols-check"
