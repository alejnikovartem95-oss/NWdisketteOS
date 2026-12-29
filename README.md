# NWdisketteOS

**Релиз: v1.0 (завершён)**

Маленькая 32-bit ОС с нуля на **C + NASM**, которая загружается с образа дискеты **1.44 MB** и запускается в QEMU.

## Что есть сейчас
- Загрузчик: `boot/boot.asm` + `boot/stage2.asm` (VBE/Bochs DISPI, выбор разрешения).
- Ядро 32-bit protected mode (`kernel/`), GUI (`gui/`), драйверы (`kernel/drivers.c`), базовый сетевой стек (`kernel/net.c`).
- Приложения: Terminal (nwsh), Notepad, Files, Paint, Calc, Minesweeper, HexView, Monitor, Device Manager, Clock, Help, Display settings.
- NWFS (`kernel/nwfs.c`): единая ФС для GUI и shell (`ls`, `cat`, `rm`, `df`, `fsck`, `clone_test`), каталоги `/sys`, `/home`, `/cache`.
- nwsh: история, `Tab`-дополнение, скрипты `.sh` (`run <file.sh>`), `echo text > file` сохраняет строку в NWFS.
- Pre-GUI сервисное меню: диагностика дискеты, карта секторов, recovery/backup ядра, просмотр/копирование/удаление файлов NWFS, установка (экран), Safe Mode, запуск GUI.
- Сеть (QEMU usernet): RTL8139 + ARP/IPv4/ICMP/UDP/DNS (`ping`, `dns`, `net` в терминале).

> Текущие планы развития: `ROADMAP.md`  
> Идеи/предложения: `IDEAS.md`

## Зависимости

### Для сборки
- `nasm`
- `gcc` (поддержка 32-bit, `-m32`)
- `ld` (binutils)
- `make`
- `dd` (coreutils)
- `python3`

Для ISO дополнительно нужен один из:
- `genisoimage` / `mkisofs` / `xorrisofs`

### Для запуска
- `qemu-system-i386`

Пример (Debian/Ubuntu):
```bash
sudo apt install nasm gcc-multilib binutils make python3 qemu-system-x86
# для ISO (опционально):
sudo apt install genisoimage
```

## Сборка

Из корня проекта:

```bash
make
```

Что делает `make`:
- собирает `build/boot.bin`, `build/stage2.bin`, `build/kernel.bin`
- проверяет лимит размера ядра (`KERNEL_MAX=399360 (780 sectors, ~400 KB)` байт)
- создаёт образ дискеты `build/nwdisketteos.img` (1.44 MB)
- собирает ISO `build/nwdisketteos.iso`

Отдельные цели:
```bash
make img    # только floppy-образ
make iso    # образ + ISO
make clean  # очистить build/*
```

## Запуск

Рекомендуемый способ:
```bash
./run_vm.sh
```

`run_vm.sh`:
- соберёт образ, если его нет;
- запустит `qemu-system-i386`;
- использует KVM, если доступен, иначе TCG;
- по умолчанию запускает в окне (не fullscreen) с подходящим разрешением.

Полезные переменные окружения:
```bash
NWOS_RES=1024x576 ./run_vm.sh      # задать разрешение гостя
NWOS_FULLSCREEN=1 ./run_vm.sh       # запуск в fullscreen (нативное разрешение хоста)
```

Ручной запуск QEMU (минимально):
```bash
qemu-system-i386 -m 512M -vga std \
  -drive file=build/nwdisketteos.img,format=raw,if=floppy \
  -boot a
```

## Управление

### В QEMU
- `Ctrl+Alt+G` — отпустить/захватить мышь
- `Ctrl+Alt+F` — переключить fullscreen
- Закрыть окно QEMU — выйти из эмулятора

### В pre-GUI меню (BIOS/Service)
- `1`–`7` или стрелки + `Enter` — выбор пункта
- `1` — диагностика дискеты (сканер секторов)
- `2` — карта секторов / информация о диске
- `3` — Recovery (проверка/восстановление ядра из backup)
- `4` — File Recovery: просмотр (`Enter`/`V`), копирование (`C`), удаление (`Del`) файлов NWFS
- `5` — экран установки на HDD (пока демонстрационный)
- `6` — загрузка NWdisketteOS GUI
- `7` — Safe Mode (800x600, без звука и screensaver)

### В GUI
- Мышь: окна, кнопки, меню Пуск/Start
- Terminal (nwsh): команды `help`, `ls`, `cat`, `rm`, `df`, `fsck`, `run FILE.SH`, `open ...`, `net`, `ping`, `dns`, `mem`, `time`, `reboot`, `shutdown` и др.
- Notepad: кнопки `Save`/`Load`/`Browse`/`New` (сохранение/загрузка по имени файла в выбранный каталог NWFS)
- Files: `Enter` открыть, `Del` удалить сохранённую запись NWFS
- HexView: стрелки / `PgUp` / `PgDn` / `Home` / `End` для навигации по секторам

## Структура проекта

```text
boot/       загрузчик и stage2
kernel/     ядро, драйверы, сеть, память
gui/        приложения и NWFS-утилиты на стороне GUI
tools/      вспомогательные скрипты (recovery record)
build/      артефакты сборки
run_vm.sh   запуск в QEMU
Makefile    сборка образа/ISO
```

## Ограничения (важно)
- Это учебный/экспериментальный проект, не production-ОС.
- Размер ядра ограничен текущей схемой загрузки (`KERNEL_MAX=399360 (780 sectors, ~400 KB)`).
- NWFS сейчас простой (ограниченное число файлов/слотов, фиксированная раскладка на дискете).
- Установка на HDD в меню сейчас демонстрационная (без реального ATA PIO записи).
- Сеть рассчитана в первую очередь на QEMU usernet (статическая конфигурация).

## Быстрая проверка после сборки
1. `make` проходит без ошибок.
2. `./run_vm.sh` открывает QEMU.
3. В меню работает пункт `1` (scan) и `5` (boot GUI).
4. В GUI открывается Terminal и команда `help` выводит список команд.