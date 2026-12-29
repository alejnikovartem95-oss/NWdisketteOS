CC      := gcc
CFLAGS  := -m32 -ffreestanding -fno-builtin -fno-stack-protector -nostdlib \
           -fno-pic -fno-pie -fno-tree-loop-distribute-patterns \
           -fno-asynchronous-unwind-tables -fno-unwind-tables \
           -mno-sse -mno-mmx -mno-80387 -msoft-float -fno-strict-aliasing \
           -Os -Wall -ffunction-sections -fdata-sections
INCLUDES := -Iinclude -Ikernel -Igui
KERNEL_MAX := 399360
ISO_TOOL := $(shell command -v genisoimage 2>/dev/null || command -v mkisofs 2>/dev/null || command -v xorrisofs 2>/dev/null)

KERNEL_SRCS := $(wildcard kernel/*.c)
GUI_SRCS    := $(wildcard gui/*.c)
GUI_SRCS    += gui/browser.c
GUI_SRCS    := $(sort $(GUI_SRCS))
KERNEL_OBJS := $(patsubst kernel/%.c,build/%.o,$(KERNEL_SRCS))
GUI_OBJS    := $(patsubst gui/%.c,build/%.o,$(GUI_SRCS))
APP_OBJS    := $(KERNEL_OBJS) $(GUI_OBJS)

.PHONY: all img iso run clean size release

all: img iso

build:
	mkdir -p build

build/boot.bin: boot/boot.asm | build
	nasm -f bin $< -o $@

build/kernel_entry.o: kernel/kernel_entry.asm | build
	nasm -f elf32 $< -o $@

build/%.o: kernel/%.c | build
	$(CC) $(CFLAGS) $(INCLUDES) -c $< -o $@

build/%.o: gui/%.c | build
	$(CC) $(CFLAGS) $(INCLUDES) -c $< -o $@

# Link ELF kernel image (for nm symbol analysis and gc-sections)
build/kernel.elf: build/kernel_entry.o $(APP_OBJS) kernel/linker.ld | build
	ld -m elf_i386 -T kernel/linker.ld -o $@ build/kernel_entry.o $(APP_OBJS) \
          --gc-sections --no-warn-rwx-segments

# Convert ELF to raw binary for floppy diskette
build/kernel.bin: build/kernel.elf | build
	objcopy -O binary -j .text -j .rodata -j .data -S $< $@

# Display top-10 heaviest symbols for memory control
size:
	@echo "=== Top 10 heaviest symbols in kernel object files ==="
	@nm $(KERNEL_OBJS) 2>/dev/null | grep ' T ' | awk '{printf "%s %s\n", $$1, $$3}' | sort -n -r | head -n 10
	@echo ""
	@echo "=== Kernel binary size ==="
	@sz=$$(stat -c%s build/kernel.bin 2>/dev/null || echo 0); \
	  echo "kernel.bin: $$sz bytes"

build/hdd.img: | build
	@if [ ! -f $@ ]; then \
	    dd if=/dev/zero of=$@ bs=1M count=16 status=none; \
	    echo "HDD image: $@ (16 MB)"; \
	fi

img: build/kernel.bin build/boot.bin build/hdd.img | build
	@sz=$$(stat -c%s build/kernel.bin); \
	  if [ $$sz -gt $(KERNEL_MAX) ]; then \
	    echo "ERROR: kernel.bin is $$sz bytes (max $(KERNEL_MAX) loadable)"; exit 1; \
	  fi; \
	  ksect=$$(( (sz + 511) / 512 + 8 )); \
	  max_ksect=$$(( ($(KERNEL_MAX) + 511) / 512 )); \
	  if [ $$ksect -gt $$max_ksect ]; then ksect=$$max_ksect; fi; \
	  echo "kernel.bin: $$sz bytes ($$(( (sz+511)/512 )) sectors), loading $$ksect sectors (max $$max_ksect)"; \
	  nasm -f bin -DKERNEL_SECT=$$ksect boot/stage2.asm -o build/stage2.bin
	dd if=/dev/zero of=build/nwdisketteos.img bs=512 count=2880 status=none
	dd if=build/boot.bin of=build/nwdisketteos.img conv=notrunc status=none
	dd if=build/stage2.bin of=build/nwdisketteos.img seek=1 conv=notrunc status=none
	dd if=build/kernel.bin of=build/nwdisketteos.img seek=5 conv=notrunc status=none
	# Backup kernel copy at LBA 1000 for service recovery
	dd if=build/kernel.bin of=build/nwdisketteos.img seek=1000 conv=notrunc status=none
	# Service record at last sector (2879)
	python3 tools/make_recovery_record.py build/kernel.bin build/recovery.bin
	dd if=build/recovery.bin of=build/nwdisketteos.img seek=2879 conv=notrunc status=none

iso: img
	@if [ -z "$(ISO_TOOL)" ]; then echo "ERROR: genisoimage/mkisofs/xorrisofs not found"; exit 1; fi
	mkdir -p build/iso
	cp build/nwdisketteos.img build/iso/nwdisketteos.img
	$(ISO_TOOL) -quiet -V NWOS10 -o build/nwdisketteos.iso \
		-b nwdisketteos.img -c boot.catalog \
		build/iso
	@echo "ISO: build/nwdisketteos.iso"

release: img
	@mkdir -p release
	@cp build/nwdisketteos.img release/NWdisketteOS-v1.0-floppy.img
	@echo "Release: release/NWdisketteOS-v1.0-floppy.img"
	@if [ -n "$(ISO_TOOL)" ]; then \
		$(MAKE) --no-print-directory iso; \
		cp build/nwdisketteos.iso release/NWdisketteOS-v1.0.iso; \
		echo "Release: release/NWdisketteOS-v1.0.iso"; \
	else \
		echo "WARN: genisoimage/mkisofs/xorrisofs not found, skipping ISO release artifact"; \
	fi
	@rm -rf build/release/linux build/release/windows
	@mkdir -p build/release/linux build/release/windows
	@cp build/nwdisketteos.img build/release/linux/nwdisketteos.img
	@cp build/nwdisketteos.img build/release/windows/nwdisketteos.img
	@printf '%s\n' \
		'NWdisketteOS v1.0 (New Year Edition)' \
		'' \
		'Quick start (Linux):' \
		'  1. Install QEMU: sudo apt install qemu-system-x86' \
		'  2. Run: ./run_linux.sh' \
		'' \
		'Manual run:' \
		'  qemu-system-i386 -fda nwdisketteos.img -m 512 -netdev user,id=n0 -device rtl8139,netdev=n0 -vga std' \
		'' \
		'Project: https://github.com/novik133/NWdisketteOS' \
		> build/release/linux/README.txt
	@printf '%s\n' \
		'#!/usr/bin/env bash' \
		'set -euo pipefail' \
		'cd "$(dirname "$0")"' \
		'exec qemu-system-i386 -fda nwdisketteos.img -m 512 -netdev user,id=n0 -device rtl8139,netdev=n0 -vga std' \
		> build/release/linux/run_linux.sh
	@chmod +x build/release/linux/run_linux.sh
	@printf '%s\n' \
		'NWdisketteOS v1.0 (New Year Edition)' \
		'' \
		'Quick start (Windows):' \
		'  1. Install QEMU for Windows (https://www.qemu.org/download/#windows)' \
		'  2. Make sure qemu-system-i386.exe is in PATH' \
		'  3. Run run_windows.bat' \
		'' \
		'Manual run:' \
		'  qemu-system-i386.exe -fda nwdisketteos.img -m 512 -netdev user,id=n0 -device rtl8139,netdev=n0 -vga std' \
		'' \
		'Project: https://github.com/novik133/NWdisketteOS' \
		> build/release/windows/README.txt
	@printf '%s\r\n' \
		'@echo off' \
		'cd /d "%~dp0"' \
		'where qemu-system-i386.exe >nul 2>nul' \
		'if errorlevel 1 (' \
		'  echo QEMU not found in PATH.' \
		'  echo Install QEMU from https://www.qemu.org/download/#windows and add it to PATH.' \
		'  pause' \
		'  exit /b 1' \
		')' \
		'qemu-system-i386.exe -fda nwdisketteos.img -m 512 -netdev user,id=n0 -device rtl8139,netdev=n0 -vga std' \
		> build/release/windows/run_windows.bat
	@tar -C build/release/linux -czf release/NWdisketteOS-v1.0-Linux.tar.gz nwdisketteos.img README.txt run_linux.sh
	@echo "Release: release/NWdisketteOS-v1.0-Linux.tar.gz"
	@(cd build/release/windows && zip -q -9 ../../../release/NWdisketteOS-v1.0-Windows.zip nwdisketteos.img README.txt run_windows.bat)
	@echo "Release: release/NWdisketteOS-v1.0-Windows.zip"
	@echo "All release artifacts are ready in release/"

run: all
	./run_vm.sh

clean:
	rm -rf build *.o *.bin *.elf