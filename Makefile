# Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
# GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
# Needs only a C++17 compiler, and for headphones the Open Audio Renderer.
CXX      ?= c++
CXXFLAGS ?= -O3
WARN     := -Wall -Wextra -Wpedantic
PREFIX   ?= /usr/local

BUILD := build
CPP   := $(CXX) $(CXXFLAGS) $(WARN) -std=c++17 -D_FILE_OFFSET_BITS=64 -Isrc -isystem third_party/pocketfft -MMD -MP
LIB   := $(BUILD)/libconvolver.a

# Headphones are rendered by the Open Audio Renderer, which is the submodule
# third_party/oar: git submodule update --init third_party/oar. Where that
# has not been done this builds without, as OAR= does; OAR=DIR takes another
# checkout of the renderer.
# The library needs only its headers. Its own build, which a program that
# renders is linked with, needs cmake 3.28, a compiler for C++20 and, the
# first time, the network for what it depends on; OAR_DIR is where it goes.
OAR ?= $(if $(wildcard third_party/oar/include/oar.h),third_party/oar)
ifneq ($(strip $(OAR)),)
OAR_DIR ?= $(abspath $(BUILD))/oar
OAR_LIB := $(OAR_DIR)/liboar.a
EARS    := headphones-oar.o
WITH    := with-oar
# It is some sixty libraries, which need each other in no one order.
ifeq ($(shell uname -s),Darwin)
OAR_LIBS = $$(find $(OAR_DIR) -name '*.a') -framework CoreFoundation
else
OAR_LIBS = -Wl,--start-group $$(find $(OAR_DIR) -name '*.a') -Wl,--end-group -pthread
endif
else
EARS    := headphones-none.o
WITH    := without-oar
endif

OBJS  := $(addprefix $(BUILD)/,convolver.o fft.o filter_cfg.o filters.o samples.o wav.o $(EARS))

vpath %.cpp src tool test

.PHONY: all check bench install clean renderer
all: $(BUILD)/convolve $(LIB)

# The one file holds either kind of headphones.o: made anew when OAR changes.
$(LIB): $(OBJS) $(BUILD)/$(WITH)
	rm -f $@
	$(AR) rcs $@ $(OBJS)
$(BUILD)/with-oar $(BUILD)/without-oar: | $(BUILD)
	rm -f $(BUILD)/with-oar $(BUILD)/without-oar
	touch $@

$(BUILD)/convolve: $(BUILD)/convolve.o $(LIB)
$(BUILD)/convolver-test: $(BUILD)/convolver_test.o $(LIB)
$(BUILD)/bench: $(BUILD)/bench.o $(LIB)
$(BUILD)/convolve $(BUILD)/convolver-test $(BUILD)/bench:
	$(CXX) $(LDFLAGS) $^ -o $@
$(BUILD)/headphones-test: $(BUILD)/headphones_test.o $(LIB) $(OAR_LIB)
	$(CXX) $(LDFLAGS) $(filter-out $(OAR_LIB),$^) -o $@ $(OAR_LIBS)

$(BUILD)/%.o: %.cpp | $(BUILD)
	$(CPP) -c $< -o $@
# Named apart, so that changing OAR makes them anew.
$(BUILD)/%-oar.o: %.cpp | $(BUILD)
	$(CPP) -DHAVE_OAR -isystem $(OAR)/include -c $< -o $@
$(BUILD)/%-none.o: %.cpp | $(BUILD)
	$(CPP) -c $< -o $@

# The renderer's own build. Whoever links a program with this library and
# renders with it asks for this, with OAR_DIR for where: make renderer.
# Without its lines of what it does, which it would write to stderr.
# That build remembers where the renderer's sources were. It is set up anew
# when they are somewhere else, as in an OAR_DIR that was made from a checkout
# beside this project; source-dir there says where they were the last time.
ifneq ($(strip $(OAR)),)
OAR_SRC := $(abspath $(OAR))
renderer: $(OAR_LIB)
$(OAR_LIB): FORCE
	@[ "$$(cat $(OAR_DIR)/source-dir 2>/dev/null)" = "$(OAR_SRC)" ] || { \
	    echo "setting up the renderer's build in $(OAR_DIR) from $(OAR_SRC)"; \
	    cmake --fresh -S $(OAR_SRC) -B $(OAR_DIR) -DCMAKE_BUILD_TYPE=Release -DOAR_BUILD_SHARED_LIBRARY=OFF \
	        -DCMAKE_CXX_FLAGS=-DABSL_MIN_LOG_LEVEL=2 && echo "$(OAR_SRC)" > $(OAR_DIR)/source-dir; }
	cmake --build $(OAR_DIR) --target oar
else
renderer:
	@echo "no Open Audio Renderer: git submodule update --init third_party/oar, or say where it is with OAR=DIR" >&2; exit 1
endif
FORCE:

check: $(BUILD)/convolver-test $(BUILD)/headphones-test $(BUILD)/convolve
	$(BUILD)/convolver-test $(BUILD)/convolve
	$(BUILD)/headphones-test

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
