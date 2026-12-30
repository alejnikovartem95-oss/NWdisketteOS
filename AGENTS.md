# AGENTS.md

## Project
- Hobby 32-bit x86 OS (NWdisketteOS v1.0): freestanding C + NASM, boots from a 1.44 MB floppy image, single kernel linked together with GUI.
- No libc, no automated tests, no CI. Verification = clean build + manual boot in QEMU.
- Docs are bilingual RU/EN; `ROADMAP.md` / `FEATURES.md` can lag behind code (e.g. network features). Trust `Makefile`, `run_vm.sh`, and source.

## Build & run
- Dependencies: `nasm gcc-multilib binutils make python3 qemu-system-x86 genisoimage zip` (plus `tar`).
- `make img` — build `build/nwdisketteos.img` (also `build/hdd.img` 16 MB if missing). Prefer this for quick checks.
- `make` / `make iso` — floppy + El Torito ISO; **fails if `genisoimage`/`mkisofs`/`xorrisofs` is missing**.
- `make release` — builds `release/` floppy, ISO, Linux `.tar.gz`, Windows `.zip`.
- `make size` — top kernel symbols and `kernel.bin` size.
- `./run_vm.sh` — QEMU i386 (KVM if accessible, else TCG), 512 MB, `-vga std`, RTL8139 user networking, floppy + `build/hdd.img`. Env: `NWOS_RES=WxH`, `NWOS_FULLSCREEN=1`, `NWOS_HDD=...`. Passes resolution via QEMU `fw_cfg name=opt/nwos/res`, read by `boot/stage2.asm`.
- Full clean rebuild: `make clean && make img` (needed after toolchain/flag changes; Makefile has no header dependency tracking).

## Toolchain constraints
- `CFLAGS` are freestanding: `-m32 -ffreestanding -fno-builtin -nostdlib -fno-pie -mno-sse -mno-mmx -mno-80387 -msoft-float -Os -Wall -ffunction-sections -fdata-sections`. Do not introduce libc, floating point, SSE/MMX, or exceptions.
- Include paths are only `-Iinclude -Ikernel -Igui`; headers exist in both root `include/` and `kernel/`/`gui/` with some duplicated names (`nwfs.h`, `ui_types.h`, `shell.h`, `wm.h`, `apps.h`). Keep includes consistent with the file's directory.
- `Makefile` wildcard-compiles every `kernel/*.c` and `gui/*.c` into `build/*.o`; new `.c` files are picked up automatically, but all files share one flat `build/` namespace (no duplicate basenames).
- `kernel/linker.ld` links at `0x100000`. `kernel.bin` is `objcopy` of `.text/.rodata/.data` only; `.bss` is zeroed in `kernel_main` via `__bss_start/__bss_end`. Raw binary must stay under `KERNEL_MAX` (399360 bytes); `make img` enforces it and patches `KERNEL_SECT` into stage2.

## On-disk image layout (keep in sync)
- LBA 0: `boot/boot.asm` (must fit 512 bytes; loads stage2).
- LBA 1..4: `boot/stage2.asm` (4 sectors max; loads kernel, sets VBE/DISPI, enters PM).
- LBA 5..: kernel raw binary loaded at `0x100000`.
- LBA 1000: backup kernel copy; LBA 600+: NWFS table/data; LBA 2879: recovery service record (`tools/make_recovery_record.py`).
- Changing any of these requires updating `Makefile`, `boot/stage2.asm`, and recovery/NWFS constants together.

## Codegen & repo quirks
- `tools/gen_lang.py` generates `kernel/lang_ru.c` from `tools/lang_ru.tsv` (CP866 strings for `nw_tr`); the generated file is not currently in the tree — run the script only if localization is needed, do not hand-edit generated output.
- `nwdisketteos/` is a stale, tracked duplicate of an older project tree. Do not edit, build, or copy from it; the real tree is the repo root.
- `build/` contains tracked binary artifacts even though `.gitignore` lists it; any rebuild dirties many `build/*.o`, `kernel.bin`, `.img`, `.iso` files. Commit source/doc changes intentionally, don't blindly `git add -A`.
- Input quirk: Boot Menu is keyboard-only and IRQ12 (PS/2 mouse) stays masked until GUI entry; i8042/PS/2 port I/O belongs in `kernel/ps2.c` (see its header comments). Boot Menu item 6 = normal GUI, item 7 = Safe Mode.
- `TASK_1.8_YELLOW.md` tracks partial PCI/USB work (UHCI+HID exist, mass storage is a stub, no EHCI/hotplug).
