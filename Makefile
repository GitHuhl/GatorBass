# GatorBass -- build inside `nix-shell` (or `nix develop`); see README.md.
#   make              -> ./gatorbass (standalone) and ./gatorbass.clap (CLAP plugin)
#   make test         -> run tests/run_tests.sh (pass/fail checks + golden fingerprints)
#   make test-golden  -> the same, rewriting tests/golden.txt (after an intended sound change)
#   make bench        -> DSP performance: how far ahead of real time it renders
CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -std=gnu11
CPPFLAGS += -Isrc -Ithird_party/clap/include
BUILD := build

# PipeWire is optional: auto-detected; without it the standalone is ALSA-only.
PIPEWIRE := $(shell pkg-config --exists libpipewire-0.3 && echo 1 || echo 0)
ifeq ($(PIPEWIRE),1)
PW_CFLAGS := -DGB_PIPEWIRE=1 $(shell pkg-config --cflags libpipewire-0.3)
PW_LIBS := $(shell pkg-config --libs libpipewire-0.3)
endif

# The DSP is Rust (rust/gatorbass-dsp), built by cargo as a static library and linked in; the
# headers in src/engine and src/instrument declare its C interface.
CARGO ?= cargo
DSP_DIR := rust/gatorbass-dsp
DSP_LIB := $(DSP_DIR)/target/release/libgatorbass_dsp.a
DSP_SRC := $(DSP_DIR)/Cargo.toml $(wildcard $(DSP_DIR)/src/*.rs)
CORE_HDR := $(wildcard src/engine/*.h src/instrument/*.h)
DSP_LIBS := $(DSP_LIB) -lpthread -ldl -lm

.PHONY: all test test-golden test-rust bench clean
all: gatorbass gatorbass.clap

$(DSP_LIB): $(DSP_SRC)
	$(CARGO) build --release --manifest-path $(DSP_DIR)/Cargo.toml

gatorbass: $(DSP_LIB) src/standalone/gb_standalone.c $(CORE_HDR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(PW_CFLAGS) -o $@ src/standalone/gb_standalone.c $(DSP_LIBS) -lasound $(PW_LIBS)

# Only clap_entry is exported: the Rust symbols stay inside the plugin.
gatorbass.clap: $(DSP_LIB) src/clap/gb_clap.c $(CORE_HDR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -fPIC -fvisibility=hidden -shared -Wl,--exclude-libs,ALL -o $@ src/clap/gb_clap.c $(DSP_LIBS)

TESTS := $(BUILD)/test_string $(BUILD)/test_instrument $(BUILD)/test_clap
$(BUILD)/test_string: tests/test_string.c $(DSP_LIB) $(CORE_HDR) tests/test_common.h
	@mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) -Itests $(CFLAGS) -o $@ tests/test_string.c $(DSP_LIBS)
$(BUILD)/test_instrument: tests/test_instrument.c $(DSP_LIB) $(CORE_HDR) tests/test_common.h
	@mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) -Itests $(CFLAGS) -o $@ tests/test_instrument.c $(DSP_LIBS)
$(BUILD)/test_clap: tests/test_clap.c tests/test_common.h
	@mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) -Itests $(CFLAGS) -o $@ tests/test_clap.c -ldl -lm

test: all $(TESTS) test-rust
	bash tests/run_tests.sh $(BUILD) ./gatorbass ./gatorbass.clap
# Performance gauge: x real time, share of one core, worst block against its deadline.
bench:
	$(CARGO) run --release --example bench --manifest-path $(DSP_DIR)/Cargo.toml
test-rust:
	$(CARGO) test --release --manifest-path $(DSP_DIR)/Cargo.toml
test-golden: all $(TESTS)
	bash tests/run_tests.sh --update $(BUILD) ./gatorbass ./gatorbass.clap

clean:
	rm -rf $(BUILD) gatorbass gatorbass.clap $(DSP_DIR)/target
