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

HYDROGEN_VERSION := 0.7.0-h7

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
    -I kernel/src -I user/include -I third_party/limine-protocol -I third_party/font8x8 \
    -DHYDROGEN_VERSION='"$(HYDROGEN_VERSION)"' \
    -MMD -MP

KLDFLAGS := -m elf_x86_64 -nostdlib -static --no-dynamic-linker \
    -z max-page-size=0x1000 -z noexecstack --build-id=none \
    -T kernel/linker.ld

KSRC := $(sort $(shell find kernel/src -name '*.c'))
KASM := $(sort $(shell find kernel/src -name '*.S'))
KOBJS := $(patsubst kernel/src/%.c,$(KOBJ)/%.o,$(KSRC)) \
         $(patsubst kernel/src/%.S,$(KOBJ)/%.S.o,$(KASM))

.PHONY: all kernel user disk iso run run-headless debug limine toolchain \
        test test-host test-static test-boot test-fb test-panic test-user test-fs test-shell test-gui test-lang test-edit test-gdb \
        test-negative test-repro \
        clean distclean

all: iso
kernel: $(KERNEL)
iso: $(ISO)
limine: $(LIMINE_STAMP)

# Rebuild what embeds the version when it changes.
VERSION_STAMP := $(BUILD)/version.stamp
$(VERSION_STAMP): FORCE
	@mkdir -p $(@D)
	@[ "$$(cat $@ 2>/dev/null)" = "$(HYDROGEN_VERSION)" ] || echo "$(HYDROGEN_VERSION)" > $@
FORCE:
.PHONY: FORCE

$(KOBJ)/%.o: kernel/src/%.c $(VERSION_STAMP)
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

# ---- User programs (ADR 0008): static ELF64, project-owned runtime -------
# No SSE/x87: H3 does not save FPU state across context switches yet.
UOBJ := $(BUILD)/user
USER_APPS := ping pong spin isolate badptr fstest init sh ls cat mkdir rm write uname true spawntest \
             gui clock term paint viewer hy edit
USER_ELFS := $(patsubst %,$(UOBJ)/%.elf,$(USER_APPS))
UCFLAGS := \
    --target=x86_64-unknown-none-elf -std=c17 \
    -ffreestanding -fno-builtin -nostdinc -isystem $(CLANG_RESOURCE_DIR)/include \
    -fno-stack-protector -fno-pic -fno-pie -fno-omit-frame-pointer \
    -fno-asynchronous-unwind-tables -fno-unwind-tables \
    -mno-80387 -mno-mmx -mno-sse -mno-sse2 \
    -O2 -g -ffile-prefix-map=$(CURDIR)=. \
    -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes -Wmissing-prototypes \
    -I user/include -I user/lib -I kernel/src -I lang -MMD -MP \
    -DHYDROGEN_VERSION='"$(HYDROGEN_VERSION)"'
ULIB_OBJS := $(UOBJ)/lib/crt0.S.o $(UOBJ)/lib/hy.o $(UOBJ)/lib/format.o $(UOBJ)/lib/string.o \
             $(UOBJ)/lib/gfx.o $(UOBJ)/lib/wmclient.o $(UOBJ)/lib/font.o $(UOBJ)/lib/himgload.o

$(UOBJ)/lib/%.S.o: user/lib/%.S
	@mkdir -p $(@D)
	$(CC) --target=x86_64-unknown-none-elf -g -c $< -o $@
$(UOBJ)/lib/%.o: user/lib/%.c
	@mkdir -p $(@D)
	$(CC) $(UCFLAGS) -c $< -o $@
# Pure library code shared with the kernel (no kernel dependencies).
$(UOBJ)/lib/%.o: kernel/src/lib/%.c
	@mkdir -p $(@D)
	$(CC) $(UCFLAGS) -c $< -o $@
# The public-domain 8x8 font, shared with the kernel console.
$(UOBJ)/lib/font.o: kernel/src/console/font.c
	@mkdir -p $(@D)
	$(CC) $(UCFLAGS) -I third_party/font8x8 -c $< -o $@
# The Hydrogen language (ADR 0012), linked into /bin/hy only.
$(UOBJ)/lang/hl.o: lang/hl.c
	@mkdir -p $(@D)
	$(CC) $(UCFLAGS) -c $< -o $@
$(UOBJ)/hy.elf: $(UOBJ)/apps/hy.o $(UOBJ)/lang/hl.o $(ULIB_OBJS) user/link.ld
	$(LD) -m elf_x86_64 -nostdlib -static --no-dynamic-linker --build-id=none \
	    -z max-page-size=0x1000 -T user/link.ld $(ULIB_OBJS) $(UOBJ)/lang/hl.o $< -o $@
$(UOBJ)/apps/%.o: user/apps/%.c $(VERSION_STAMP)
	@mkdir -p $(@D)
	$(CC) $(UCFLAGS) -c $< -o $@
$(UOBJ)/%.elf: $(UOBJ)/apps/%.o $(ULIB_OBJS) user/link.ld
	$(LD) -m elf_x86_64 -nostdlib -static --no-dynamic-linker --build-id=none \
	    -z max-page-size=0x1000 -T user/link.ld $(ULIB_OBJS) $< -o $@

user: $(USER_ELFS)

# ---- Host tools (ADR 0009) -----------------------------------------------
HOSTBIN := $(BUILD)/host
MKINITRAMFS := $(HOSTBIN)/mkinitramfs.exe
MKFAT32 := $(HOSTBIN)/mkfat32.exe
$(HOSTBIN)/%.exe: tools/host/%.c
	@mkdir -p $(@D)
	$(HOST_CC) -std=c17 -O1 -g -Wall -Wextra -Werror $< -o $@
# mkimage includes stb_image (third party, host only): no -Werror on it.
MKIMAGE := $(HOSTBIN)/mkimage.exe
$(MKIMAGE): tools/host/mkimage.c third_party/stb/stb_image.h user/include/hydrogen/himg.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c17 -O1 -g -Wall -Wextra -Wno-unused-function -Wno-sign-compare \
	    -I third_party/stb -I user/include $< -o $@

# ---- Image assets (royalty-free, see docs/THIRD_PARTY.md) ------------------
ASSETS := $(BUILD)/assets
$(ASSETS)/terre.himg: assets/images/terre-apollo17.jpg $(MKIMAGE)
	@mkdir -p $(@D)
	$(MKIMAGE) $< $@ 500 500

# ---- Initramfs: programs in /bin, files of user/rootfs ---------------------
INITRAMFS := $(BUILD)/initramfs.tar
ROOTFS_FILES := $(sort $(shell find user/rootfs -type f))
$(INITRAMFS): $(MKINITRAMFS) $(USER_ELFS) $(ROOTFS_FILES) $(ASSETS)/terre.himg
	$(MKINITRAMFS) $@ $(SOURCE_DATE_EPOCH) dir:bin \
	    $(foreach a,$(sort $(USER_APPS)),file:bin/$(a)=$(UOBJ)/$(a).elf) \
	    dir:data dir:etc dir:usr dir:usr/share dir:usr/share/images dir:usr/share/exemples \
	    file:usr/share/images/terre.himg=$(ASSETS)/terre.himg \
	    $(foreach f,$(ROOTFS_FILES),file:$(patsubst user/rootfs/%,%,$(f))=$(f))

# ---- Test disk: a fresh FAT32 image for /data -----------------------------
DISK := $(BUILD)/disk.img
$(DISK): $(MKFAT32)
	$(MKFAT32) $@ 64
disk: $(MKFAT32)
	$(MKFAT32) $(DISK) 64

$(ISO): $(KERNEL) boot/limine.conf $(LIMINE_STAMP) tools/make-iso.sh $(INITRAMFS)
	tools/make-iso.sh $(KERNEL) boot/limine.conf $(LIMINE_DIR) $@ $(INITRAMFS)
	@echo "iso: $@ ($$(sha256sum $@ | cut -c1-16)...)"

run: $(ISO) $(DISK)
	HYDROGEN_DISK=$(DISK) tools/qemu.sh $(ISO) run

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

HOST_ELF_TEST := $(BUILD)/host/test_elf.exe
$(HOST_ELF_TEST): tests/host/test_elf.c kernel/src/lib/elf.c
	@mkdir -p $(@D)
	$(HOST_CC) -std=c17 -O1 -g -Wall -Wextra -Werror -I kernel/src $^ -o $@

HOST_FS_TEST := $(BUILD)/host/test_fs.exe
$(HOST_FS_TEST): tests/host/test_fs.c kernel/src/fs/fat32.c kernel/src/fs/path.c \
                 kernel/src/fs/tar.c kernel/src/fs/vfs.c $(wildcard tests/host/shim/*/*.h)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c17 -O1 -g -Wall -Wextra -Werror -I tests/host/shim -I kernel/src \
	    -I user/include $(filter %.c,$^) -o $@

HOST_GFX_TEST := $(BUILD)/host/test_gfx.exe
$(HOST_GFX_TEST): tests/host/test_gfx.c user/lib/gfx.c kernel/src/console/font.c
	@mkdir -p $(@D)
	$(HOST_CC) -std=c17 -O1 -g -Wall -Wextra -Werror -I kernel/src -I user/lib \
	    -I third_party/font8x8 $^ -o $@

HOST_LANG_TEST := $(BUILD)/host/test_lang.exe
$(HOST_LANG_TEST): tests/host/test_lang.c lang/hl.c lang/hl.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c17 -O1 -g -Wall -Wextra -Werror -I lang $(filter %.c,$^) -o $@

# FAT32 driver against a mkfat32 image and an independent mkfs.fat image,
# then fsck.fat (dosfstools) checks both images the driver wrote to.
test-host: $(HOST_TEST) $(HOST_ELF_TEST) $(HOST_FS_TEST) $(HOST_GFX_TEST) $(HOST_LANG_TEST) $(USER_ELFS) $(MKFAT32) $(INITRAMFS)
	$(HOST_TEST)
	$(HOST_GFX_TEST)
	$(HOST_LANG_TEST) user/rootfs/usr/share/exemples tests/lang
	$(HOST_ELF_TEST) $(USER_ELFS)
	@rm -f $(HOSTBIN)/fat-own.img $(HOSTBIN)/fat-ref.img
	$(MKFAT32) $(HOSTBIN)/fat-own.img 40
	mkfs.fat -F 32 -s 1 -S 512 -n REFERENCE -i 12345678 -C $(HOSTBIN)/fat-ref.img 40960 >/dev/null
	$(HOST_FS_TEST) $(HOSTBIN)/fat-own.img $(HOSTBIN)/fat-ref.img $(INITRAMFS)
	tools/fsck-image.sh $(HOSTBIN)/fat-own.img
	tools/fsck-image.sh $(HOSTBIN)/fat-ref.img

test-user: $(ISO)
	tools/test-user.sh $(ISO)

test-fs: $(ISO) $(MKFAT32)
	tools/test-fs.sh $(ISO) $(MKFAT32) $(BUILD)/fs

test-shell: $(ISO) $(MKFAT32)
	tools/test-shell.sh $(ISO) $(MKFAT32) $(BUILD)/shell

test-gui: $(ISO) $(MKFAT32)
	tools/test-gui.sh $(ISO) $(MKFAT32) $(BUILD)/gui

test-lang: $(ISO) $(MKFAT32)
	tools/test-lang.sh $(ISO) $(MKFAT32) $(BUILD)/lang

test-edit: $(ISO) $(MKFAT32)
	tools/test-edit.sh $(ISO) $(MKFAT32) $(BUILD)/edit

test-fb: $(ISO)
	tools/test-fb.sh $(ISO)

test-panic: $(KERNEL) $(LIMINE_STAMP) $(INITRAMFS)
	tools/test-panic.sh $(KERNEL) $(LIMINE_DIR) $(BUILD)/panic $(INITRAMFS)

test: toolchain test-host test-static test-boot test-fb test-panic test-user \
      test-fs test-shell test-gui test-lang test-edit test-gdb test-negative test-repro
	@echo "test: all checks passed"

clean:
	rm -rf $(KOBJ) $(KERNEL) $(ISO_ROOT) $(ISO) $(BUILD)/negative $(BUILD)/repro \
	       $(BUILD)/panic $(BUILD)/host $(BUILD)/*.log $(BUILD)/*.fd $(BUILD)/*.ppm

distclean:
	rm -rf $(BUILD)

-include $(KOBJS:.o=.d)
-include $(wildcard $(UOBJ)/*/*.d)
