# Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
# GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
# Needs only a C++17 compiler.
CXX      ?= c++
CXXFLAGS ?= -O3
WARN     := -Wall -Wextra -Wpedantic
PREFIX   ?= /usr/local

BUILD := build
CPP   := $(CXX) $(CXXFLAGS) $(WARN) -std=c++17 -D_FILE_OFFSET_BITS=64 -Isrc -isystem third_party/pocketfft -MMD -MP
LIB   := $(BUILD)/libconvolver.a
OBJS  := $(addprefix $(BUILD)/,convolver.o fft.o filter_cfg.o filters.o samples.o wav.o)

vpath %.cpp src tool test

.PHONY: all check bench install clean
all: $(BUILD)/convolve $(LIB)

$(LIB): $(OBJS)
	rm -f $@
	$(AR) rcs $@ $^

$(BUILD)/convolve: $(BUILD)/convolve.o $(LIB)
$(BUILD)/convolver-test: $(BUILD)/convolver_test.o $(LIB)
$(BUILD)/bench: $(BUILD)/bench.o $(LIB)
$(BUILD)/convolve $(BUILD)/convolver-test $(BUILD)/bench:
	$(CXX) $(LDFLAGS) $^ -o $@

$(BUILD)/%.o: %.cpp | $(BUILD)
	$(CPP) -c $< -o $@

check: $(BUILD)/convolver-test $(BUILD)/convolve
	$(BUILD)/convolver-test $(BUILD)/convolve

bench: $(BUILD)/bench
	$(BUILD)/bench

install: $(BUILD)/convolve
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 0755 $(BUILD)/convolve $(DESTDIR)$(PREFIX)/bin/convolve

$(BUILD):
	@mkdir -p $(BUILD)

clean:
	rm -rf $(BUILD)

-include $(wildcard $(BUILD)/*.d)
