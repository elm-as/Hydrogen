# Hydrogen top-level build.
#
#   make              build the kernel and the bootable ISO (build/hydrogen.iso)
#   make run          boot the ISO in QEMU (window + serial on the terminal)
#   make run-headless boot without a window, serial on the terminal
#   make debug        boot paused with a GDB stub on tcp::1234
#   make test         every H0 check (see docs/TESTING.md)
#   make clean        remove build outputs, keep downloaded dependencies
#   make distclean    remove the whole build directory
#
# Every output goes under $(BUILD); nothing is written to source directories.

SHELL := bash
.SHELLFLAGS := -eu -o pipefail -c
.DELETE_ON_ERROR:
.DEFAULT_GOAL := iso
MAKEFLAGS += --no-builtin-rules

HYDROGEN_VERSION := 0.2.0-h2

# Put the pinned host tools on PATH (MSYS2 UCRT64 and QEMU on Windows).
HYDROGEN_PATH := $(shell . tools/env.sh && printf '%s' "$$PATH")
ifeq ($(HYDROGEN_PATH),)
$(error unsupported host shell, see the message above and docs/BUILDING.md)
endif
export PATH := $(HYDROGEN_PATH)

BUILD    ?= build
DEPS     ?= build/deps
KOBJ     := $(BUILD)/kernel
KERNEL   := $(BUILD)/hydrogen.elf
ISO_ROOT := $(BUILD)/hydrogen.root
ISO      := $(BUILD)/hydrogen.iso

LIMINE_VERSION := $(shell . tools/versions.sh && printf '%s' "$$HYDROGEN_LIMINE_VERSION")
LIMINE_DIR     := $(DEPS)/limine-$(LIMINE_VERSION)
LIMINE_STAMP   := $(LIMINE_DIR)/.hydrogen-limine-$(LIMINE_VERSION)

CC := clang
LD := ld.lld

# Fixed timestamps for reproducible ISOs: the last commit, or a constant
# before the first commit exists.
SOURCE_DATE_EPOCH ?= $(shell git log -1 --format=%ct 2>/dev/null || echo 1765670400)
export SOURCE_DATE_EPOCH

CLANG_RESOURCE_DIR := $(shell $(CC) -print-resource-dir)

# Freestanding C17 for the x86-64 kernel: no host headers or libc, no SSE/x87
# state in kernel code, no red zone (interrupts would clobber it), kernel code
# model for the top 2 GiB, debug info kept, absolute paths stripped from it.
KCFLAGS := \
    --target=x86_64-unknown-none-elf -std=c17 \
    -ffreestanding -fno-builtin -nostdinc \
    -isystem $(CLANG_RESOURCE_DIR)/include \
    -fno-stack-protector -fno-stack-check -fno-lto -fno-pic -fno-pie \
    -fno-omit-frame-pointer -fno-asynchronous-unwind-tables -fno-unwind-tables \
    -m64 -march=x86-64 -mno-80387 -mno-mmx -mno-sse -mno-sse2 \
    -mno-red-zone -mcmodel=kernel \
    -O2 -g -ffile-prefix-map=$(CURDIR)=. \
    -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes -Wmissing-prototypes \
    -Wvla -Wpointer-arith -Wcast-qual -Wundef \
    -I kernel/src -I third_party/limine-protocol -I third_party/font8x8 \
    -DHYDROGEN_VERSION='"$(HYDROGEN_VERSION)"' \
    -MMD -MP

KLDFLAGS := -m elf_x86_64 -nostdlib -static --no-dynamic-linker \
    -z max-page-size=0x1000 -z noexecstack --build-id=none \
    -T kernel/linker.ld

KSRC := $(sort $(shell find kernel/src -name '*.c'))
KASM := $(sort $(shell find kernel/src -name '*.S'))
KOBJS := $(patsubst kernel/src/%.c,$(KOBJ)/%.o,$(KSRC)) \
         $(patsubst kernel/src/%.S,$(KOBJ)/%.S.o,$(KASM))

.PHONY: all kernel iso run run-headless debug limine toolchain \
        test test-host test-static test-boot test-fb test-panic test-gdb \
        test-negative test-repro \
        clean distclean

all: iso
kernel: $(KERNEL)
iso: $(ISO)
limine: $(LIMINE_STAMP)

$(KOBJ)/%.o: kernel/src/%.c
	@mkdir -p $(@D)
	$(CC) $(KCFLAGS) -c $< -o $@

$(KOBJ)/%.S.o: kernel/src/%.S
	@mkdir -p $(@D)
	$(CC) --target=x86_64-unknown-none-elf -g -ffile-prefix-map=$(CURDIR)=. \
	    -I kernel/src -MMD -MP -c $< -o $@

$(KERNEL): $(KOBJS) kernel/linker.ld
	@mkdir -p $(@D)
	$(LD) $(KLDFLAGS) $(KOBJS) -o $@

$(LIMINE_STAMP):
	tools/fetch-limine.sh $(LIMINE_DIR)

$(ISO): $(KERNEL) boot/limine.conf $(LIMINE_STAMP) tools/make-iso.sh
	tools/make-iso.sh $(KERNEL) boot/limine.conf $(LIMINE_DIR) $@
	@echo "iso: $@ ($$(sha256sum $@ | cut -c1-16)...)"

run: $(ISO)
	tools/qemu.sh $(ISO) run

run-headless: $(ISO)
	tools/qemu.sh $(ISO) headless

debug: $(ISO)
	@echo "debug: CPU paused; attach with:  gdb $(KERNEL) -ex 'target remote :1234'"
	tools/qemu.sh $(ISO) debug

toolchain:
	tools/check-toolchain.sh

test-static: $(ISO)
	tools/check-kernel.sh $(KERNEL)
	tools/check-iso.sh $(ISO)

test-boot: $(ISO)
	tools/test-boot.sh $(ISO)

test-gdb: $(ISO)
	tools/test-gdb.sh $(ISO) $(KERNEL)

test-negative: $(ISO)
	tools/test-negative.sh $(ISO_ROOT) $(BUILD)/negative

test-repro:
	tools/test-repro.sh

# Host unit tests: kernel library code compiled for the build machine.
HOST_CC   := clang
HOST_TEST := $(BUILD)/host/test_lib.exe
$(HOST_TEST): tests/host/test_lib.c kernel/src/lib/format.c kernel/src/lib/cmdline.c
	@mkdir -p $(@D)
	$(HOST_CC) -std=c17 -O1 -g -Wall -Wextra -Werror -I kernel/src $^ -o $@

test-host: $(HOST_TEST)
	$(HOST_TEST)

test-fb: $(ISO)
	tools/test-fb.sh $(ISO)

test-panic: $(KERNEL) $(LIMINE_STAMP)
	tools/test-panic.sh $(KERNEL) $(LIMINE_DIR) $(BUILD)/panic

test: toolchain test-host test-static test-boot test-fb test-panic test-gdb \
      test-negative test-repro
	@echo "test: all checks passed"

clean:
	rm -rf $(KOBJ) $(KERNEL) $(ISO_ROOT) $(ISO) $(BUILD)/negative $(BUILD)/repro \
	       $(BUILD)/panic $(BUILD)/host $(BUILD)/*.log $(BUILD)/*.fd $(BUILD)/*.ppm

distclean:
	rm -rf $(BUILD)

-include $(KOBJS:.o=.d)
