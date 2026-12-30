# NWdisketteOS v1.0 (New Year Edition)

**RU / EN**

---

## Описание (RU)

**NWdisketteOS** — это хобби-операционная система для архитектуры **x86 (32-bit)**, написанная на **C и NASM**.  
Система загружается с образа дискеты **1.44 МБ**, ядро занимает примерно **~150 КБ**, работает в защищённом режиме и рассчитана на **512 МБ ОЗУ**.

### Ключевые возможности
- **Настоящий POST-экран** перед GUI (PIT/heap/видео/PS-2/FDC/NWFS/ATA/PCI/NIC/USB) и загрузочное меню.
- **Варианты Blue Screen of Death** с кодом, исключением/EIP/регистрами и подсказкой по восстановлению (`EXCEPTION`, `PANIC`, `MEMORY`, `STORAGE`, `BOOT`, `NETWORK`, `GUI`, `UNKNOWN`).
- **Экран входа пользователя** (профили/вход перед рабочим столом).
- **VESA-графический интерфейс** (800x600..1280x720+) с зимним оформлением (снежинки, гирлянда, тематические элементы).
- Собственная файловая система **NWFS v2.1** (работа с FDD/HDD).
- Командная оболочка **`nwsh`** (команды для работы с файлами, системой и сетью).
- Сетевой стек: **RTL8139 + DHCP + DNS + TCP/HTTP**.
- Графический браузер **NWBrowser**.
- Набор GUI-приложений: Terminal, Notepad, Files, Paint, Calculator, Minesweeper, HexView, Monitor, Device Manager, Clock, Settings/Display, Help и др.

### Быстрый запуск

#### QEMU (рекомендуется)
```bash
qemu-system-i386 -fda build/nwdisketteos.img -m 512 -netdev user,id=n0 -device rtl8139,netdev=n0 -vga std
```

Или через скрипт проекта:
```bash
./run_vm.sh
```

#### VirtualBox
1. Создайте VM типа **Other/Unknown (32-bit)**, память **512 MB**.
2. Видео: **VMSVGA/VBoxVGA**, включите VESA-совместимый режим (по возможности).
3. Подключите `NWdisketteOS-v1.0-floppy.img` как **Floppy** (или используйте ISO для CD/USB-загрузки).
4. Сеть: адаптер на базе **PCnet/совместимого режима** или настройте сеть в соответствии с поддерживаемым устройством (в QEMU штатно используется RTL8139).

#### Bochs
- Используйте образ дискеты `build/nwdisketteos.img` (или релизный `NWdisketteOS-v1.0-floppy.img`) как boot floppy.
- Включите VGA-совместимую видеокарту и достаточный объём RAM (512 MB).

#### Реальный ПК (дискета / флешка)
- **Дискета 1.44 МБ:** запишите `NWdisketteOS-v1.0-floppy.img` на дискету в raw-режиме и загрузитесь с FDD.
- **Флешка/CD:** используйте `NWdisketteOS-v1.0.iso` (El Torito floppy emulation). Запишите ISO на USB/CD и загрузитесь в режиме Legacy BIOS/CSM.
- Требования: x86-совместимый ПК, Legacy BIOS (не UEFI-only), желательно PS/2 или совместимый контроллер ввода.

### Сборка из исходников

Зависимости (Debian/Ubuntu):
```bash
sudo apt install nasm gcc-multilib binutils make python3 qemu-system-x86 genisoimage zip
```

Сборка:
```bash
make          # собрать floppy-образ (и ISO, если доступен genisoimage/mkisofs/xorrisofs)
make img      # только образ дискеты
make iso      # floppy + ISO
make release  # собрать релизные пакеты в release/
make clean    # очистить build/
```

Артефакты сборки:
- `build/nwdisketteos.img` — загрузочная дискета 1.44 MB
- `build/nwdisketteos.iso` — загрузочный ISO (El Torito)
- `release/` — готовые пакеты релиза (после `make release`)

---

## Description (EN)

**NWdisketteOS** is a hobby **32-bit x86** operating system written in **C and NASM**.  
It boots from a **1.44 MB floppy image**, has a kernel of about **~150 KB**, runs in protected mode, and is designed for **512 MB RAM**.

### Key features
- **Real POST screen** before the GUI (PIT/heap/video/PS-2/FDC/NWFS/ATA/PCI/NIC/USB) and a boot menu.
- **Blue Screen of Death variants** with code, exception/EIP/registers and recovery hint (`EXCEPTION`, `PANIC`, `MEMORY`, `STORAGE`, `BOOT`, `NETWORK`, `GUI`, `UNKNOWN`).
- **User login screen** before entering the desktop.
- **VESA GUI** (800x600..1280x720+) with winter/New Year styling (snowflakes, garland, themed UI).
- Custom **NWFS v2.1** filesystem (FDD/HDD support).
- **`nwsh`** shell for file/system/network commands.
- Network stack: **RTL8139 + DHCP + DNS + TCP/HTTP**.
- Graphical **NWBrowser**.
- Built-in GUI apps: Terminal, Notepad, Files, Paint, Calculator, Minesweeper, HexView, Monitor, Device Manager, Clock, Settings/Display, Help, etc.

### Quick start

#### QEMU (recommended)
```bash
qemu-system-i386 -fda build/nwdisketteos.img -m 512 -netdev user,id=n0 -device rtl8139,netdev=n0 -vga std
```

Or use the project script:
```bash
./run_vm.sh
```

#### VirtualBox
1. Create a VM: **Other/Unknown (32-bit)**, **512 MB** RAM.
2. Graphics: **VMSVGA/VBoxVGA** with VESA compatibility where possible.
3. Attach `NWdisketteOS-v1.0-floppy.img` as a **Floppy** (or use the ISO for CD/USB boot).
4. Networking depends on the emulated device; QEMU uses **RTL8139** by default in project scripts.

#### Bochs
- Boot from `build/nwdisketteos.img` (or release `NWdisketteOS-v1.0-floppy.img`) as a floppy image.
- Use a VGA-compatible adapter and 512 MB RAM.

#### Real hardware (floppy / USB)
- **1.44 MB floppy:** write `NWdisketteOS-v1.0-floppy.img` in raw mode to a floppy disk and boot from FDD.
- **USB/CD:** use `NWdisketteOS-v1.0.iso` (El Torito floppy emulation). Write the ISO to USB/CD and boot in Legacy BIOS/CSM mode.
- Requirements: x86-compatible PC, Legacy BIOS (not UEFI-only), PS/2 or compatible input controller recommended.

### Build from source

Dependencies (Debian/Ubuntu):
```bash
sudo apt install nasm gcc-multilib binutils make python3 qemu-system-x86 genisoimage zip
```

Build:
```bash
make          # build floppy image (and ISO if genisoimage/mkisofs/xorrisofs is available)
make img      # floppy image only
make iso      # floppy + ISO
make release  # create release packages in release/
make clean    # clean build/
```

Build artifacts:
- `build/nwdisketteos.img` — bootable 1.44 MB floppy image
- `build/nwdisketteos.iso` — bootable ISO (El Torito)
- `release/` — ready-to-publish release packages (after `make release`)

## Release packages (`make release`)
- `release/NWdisketteOS-v1.0-floppy.img` — floppy image
- `release/NWdisketteOS-v1.0.iso` — bootable CD/USB ISO
- `release/NWdisketteOS-v1.0-Linux.tar.gz` — Linux package (`nwdisketteos.img`, `run_linux.sh`, `README.txt`)
- `release/NWdisketteOS-v1.0-Windows.zip` — Windows package (`nwdisketteos.img`, `run_windows.bat`, `README.txt`)

## Project structure

```text
boot/       bootloader and stage2
kernel/     kernel, drivers, network, memory, FS
gui/        GUI, window manager, apps
tools/      helper scripts
build/      build artifacts
release/    release packages (generated)
```

## Notes
- Run QEMU/VirtualBox/Bochs on real hardware host; do not run emulators inside nested/limited environments where KVM/GUI is unavailable.
- This is a hobby/educational OS project (v1.0).
