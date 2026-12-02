# GatorBass -- build inside `nix-shell` (or `nix develop`); see README.md.
#   make              -> ./gatorbass (standalone) and ./gatorbass.clap (CLAP plugin)
#   make test         -> run tests/run_tests.sh (pass/fail checks + golden fingerprints)
#   make test-golden  -> the same, rewriting tests/golden.txt (after an intended sound change)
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

CORE_SRC := src/engine/gb_string.c src/instrument/gb_params.c src/instrument/gb_instrument.c src/instrument/gb_noise.c
CORE_HDR := $(wildcard src/engine/*.h src/instrument/*.h)

.PHONY: all test test-golden clean
all: gatorbass gatorbass.clap

gatorbass: $(CORE_SRC) src/standalone/gb_standalone.c $(CORE_HDR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(PW_CFLAGS) -o $@ $(CORE_SRC) src/standalone/gb_standalone.c -lasound -lpthread -lm $(PW_LIBS)

gatorbass.clap: $(CORE_SRC) src/clap/gb_clap.c $(CORE_HDR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -fPIC -fvisibility=hidden -shared -o $@ $(CORE_SRC) src/clap/gb_clap.c -lm

TESTS := $(BUILD)/test_string $(BUILD)/test_instrument $(BUILD)/test_clap
$(BUILD)/test_string: tests/test_string.c src/engine/gb_string.c src/engine/gb_string.h tests/test_common.h
	@mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) -Itests $(CFLAGS) -o $@ tests/test_string.c src/engine/gb_string.c -lm
$(BUILD)/test_instrument: tests/test_instrument.c $(CORE_SRC) $(CORE_HDR) tests/test_common.h
	@mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) -Itests $(CFLAGS) -o $@ tests/test_instrument.c $(CORE_SRC) -lm
$(BUILD)/test_clap: tests/test_clap.c tests/test_common.h
	@mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) -Itests $(CFLAGS) -o $@ tests/test_clap.c -ldl -lm

test: all $(TESTS)
	bash tests/run_tests.sh $(BUILD) ./gatorbass ./gatorbass.clap
test-golden: all $(TESTS)
	bash tests/run_tests.sh --update $(BUILD) ./gatorbass ./gatorbass.clap

clean:
	rm -rf $(BUILD) gatorbass gatorbass.clap
