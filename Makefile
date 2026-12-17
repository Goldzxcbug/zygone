# Zygone build system
# Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

OUT := output
NPROC := $(shell nproc 2>/dev/null || echo 4)
ANDROID_HOME ?= $(HOME)/Android/Sdk
NDK ?= $(lastword $(sort $(wildcard $(ANDROID_HOME)/ndk/*)))
NDK_BIN := $(NDK)/toolchains/llvm/prebuilt/linux-x86_64/bin
MUSL_CC ?= $(firstword $(shell command -v aarch64-linux-musl-gcc) $(HOME)/toolchains/aarch64-linux-musl-cross/bin/aarch64-linux-musl-gcc)

WARN := -Wall -Wextra -Werror
CFLAGS ?= -O2 -g

# Where each part runs. host: this machine, for the tests. static64: the zygone program, the same
# file on the phone and in the guest. android64 and android32: the library app_process loads.
PLATFORMS := host static64 android64 android32
CC_host := cc
CC_static64 := $(MUSL_CC)
CC_android64 := $(NDK_BIN)/aarch64-linux-android30-clang
CC_android32 := $(NDK_BIN)/armv7a-linux-androideabi30-clang
TRIPLET_static64 := aarch64-linux-musl
TRIPLET_android64 := aarch64-linux-android
TRIPLET_android32 := armv7a-linux-androideabi
AR_host := ar
AR_static64 := $(patsubst %gcc,%ar,$(MUSL_CC))
AR_android64 := $(NDK_BIN)/llvm-ar
AR_android32 := $(NDK_BIN)/llvm-ar
FLAGS_android64 := -fPIC
FLAGS_android32 := -fPIC

WAYLAND := external/wayland
WAYLAND_VERSION := $(shell sed -n "s/^\tversion: '\(.*\)',/\1/p" $(WAYLAND)/meson.build)
GEN := $(OUT)/gen
XDG_SHELL := external/wayland-protocols/stable/xdg-shell/xdg-shell.xml
WAYLAND_XML := $(WAYLAND)/protocol/wayland.xml
GENERATED := $(addprefix $(GEN)/,config.h wayland-version.h wayland-protocol.c wayland-client-protocol.h \
	wayland-server-protocol.h xdg-shell-protocol.c xdg-shell-client-protocol.h xdg-shell-server-protocol.h)

SERVER_SRCS := $(addprefix src/server/,server.c surface.c shell.c seat.c output.c render.c)
SERVER_LIB := $(addprefix $(WAYLAND)/src/,wayland-server.c wayland-shm.c event-loop.c connection.c \
	wayland-os.c wayland-util.c) $(GEN)/wayland-protocol.c $(GEN)/xdg-shell-protocol.c
CLIENT_LIB := $(addprefix $(WAYLAND)/src/,wayland-client.c connection.c wayland-os.c wayland-util.c) \
	$(GEN)/wayland-protocol.c $(GEN)/xdg-shell-protocol.c

.PHONY: all help check check-asan clean format
all: host

help:
	@echo "make host     build the tests for this machine"
	@echo "make check    build and run the tests"
	@echo "make check-asan   the same with the sanitizers"
	@echo "make format   clang-format over our sources"
	@echo "make clean"

# Generated sources

$(GEN)/config.h: src/include/wayland_config.h | $(GEN)/up
	cp $< $@
$(GEN)/wayland-version.h: $(WAYLAND)/src/wayland-version.h.in $(WAYLAND)/meson.build | $(GEN)/up
	sed -e 's/@WAYLAND_VERSION@/$(WAYLAND_VERSION)/' \
		-e 's/@WAYLAND_VERSION_MAJOR@/$(word 1,$(subst ., ,$(WAYLAND_VERSION)))/' \
		-e 's/@WAYLAND_VERSION_MINOR@/$(word 2,$(subst ., ,$(WAYLAND_VERSION)))/' \
		-e 's/@WAYLAND_VERSION_MICRO@/$(word 3,$(subst ., ,$(WAYLAND_VERSION)))/' $< > $@
$(GEN)/wayland-protocol.c: $(WAYLAND_XML) | $(GEN)/up
	wayland-scanner private-code $< $@
$(GEN)/wayland-%-protocol.h: $(WAYLAND_XML) | $(GEN)/up
	wayland-scanner $*-header $< $@
$(GEN)/xdg-shell-protocol.c: $(XDG_SHELL) | $(GEN)/up
	wayland-scanner private-code $< $@
$(GEN)/xdg-shell-%-protocol.h: $(XDG_SHELL) | $(GEN)/up
	wayland-scanner $*-header $< $@
$(GEN)/up:
	mkdir -p $@

# libffi's own build system, once per platform. Its configure comes from autotools.

$(OUT)/libffi-src/configure:
	mkdir -p $(OUT)
	rm -rf $(OUT)/libffi-src
	cp -r external/libffi $(OUT)/libffi-src
	cd $(OUT)/libffi-src && rm -f .git && ./autogen.sh >/dev/null 2>&1

define platform
$(OUT)/$(1)/libffi.a: $(OUT)/libffi-src/configure
	rm -rf $(OUT)/$(1)/ffi && mkdir -p $(OUT)/$(1)/ffi
	cd $(OUT)/$(1)/ffi && $(CURDIR)/$(OUT)/libffi-src/configure $$(if $(TRIPLET_$(1)),--host=$(TRIPLET_$(1))) \
		--disable-shared --enable-static --disable-docs --disable-multi-os-directory \
		CC="$(CC_$(1))" AR="$(AR_$(1))" CFLAGS="-O2 $(FLAGS_$(1))" >configure.log 2>&1 || \
		{ tail -20 configure.log; false; }
	$(MAKE) -C $(OUT)/$(1)/ffi -j$(NPROC) libffi.la >$(OUT)/$(1)/ffi/make.log 2>&1 || \
		{ tail -20 $(OUT)/$(1)/ffi/make.log; false; }
	cp $(OUT)/$(1)/ffi/.libs/libffi.a $$@

# $(GEN)/up: wayland includes ../config.h
INC_$(1) := -I$(GEN) -I$(GEN)/up -I$(WAYLAND)/src -I$(OUT)/$(1)/ffi/include -Isrc/include

# Not ours, so no -Werror
$(OUT)/$(1)/ext/%.o: %.c $(GENERATED) $(OUT)/$(1)/libffi.a
	@mkdir -p $$(dir $$@)
	$(CC_$(1)) $(CFLAGS) $(FLAGS_$(1)) -DZG_WAYLAND_VERSION='"$(WAYLAND_VERSION)"' $$(INC_$(1)) -c $$< -o $$@

$(OUT)/$(1)/our/%.o: %.c $(GENERATED) $(OUT)/$(1)/libffi.a
	@mkdir -p $$(dir $$@)
	$(CC_$(1)) $(CFLAGS) $(WARN) $(FLAGS_$(1)) -MMD -MP -D_GNU_SOURCE $$(INC_$(1)) -c $$< -o $$@

-include $(shell find $(OUT)/$(1)/our -name '*.d' 2>/dev/null)
endef
$(foreach p,$(PLATFORMS),$(eval $(call platform,$(p))))

ext = $(patsubst %.c,$(OUT)/$(1)/ext/%.o,$(2))
our = $(patsubst %.c,$(OUT)/$(1)/our/%.o,$(2))

# Tests, on this machine

$(OUT)/host/fake-panel: $(call our,host,$(SERVER_SRCS) tests/fake_panel.c) $(call ext,host,$(SERVER_LIB))
	$(CC_host) $(CFLAGS) $^ $(OUT)/host/libffi.a -pthread -lm -o $@
$(OUT)/host/clawd: $(call our,host,src/clawd/clawd.c tests/clawd_main.c) $(call ext,host,$(CLIENT_LIB))
	$(CC_host) $(CFLAGS) $^ $(OUT)/host/libffi.a -pthread -lm -o $@

$(OUT)/host/hostile: $(call our,host,tests/hostile.c) $(call ext,host,$(CLIENT_LIB))
	$(CC_host) $(CFLAGS) $^ $(OUT)/host/libffi.a -pthread -lm -o $@

.PHONY: host
host: $(addprefix $(OUT)/host/,fake-panel clawd hostile)

check: host
	tests/run.sh $(OUT)/host

# The same with ASan and UBSan. Slower, and it finds what merely looks fine.
check-asan:
	$(MAKE) check OUT=$(OUT)/asan CFLAGS="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer"

format:
	clang-format -i $(shell find src tests -name '*.c' -o -name '*.h' | grep -v wayland_config)

clean:
	rm -rf $(OUT)
