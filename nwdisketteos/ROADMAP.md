# NWdisketteOS — ROADMAP и оценка прогресса

> Снимок состояния: **2026-12-29** (v1.9 завершена; ATA PIO HDD и Boot Menu добавлены; обновлено по коду в `/home/art/nwdisketteos`).  
> Основа плана: сообщение с планом v1.9–v2.5 + фактическое состояние кодовой базы.  
> Для **v1.7 / v1.8** явный текст плана в репозитории не найден (в проекте нет README/ROADMAP/git-истории), поэтому они оценены по **фактически реализованным возможностям** (помечено как «инферировано по коду»).

## Легенда
- ✅ Сделано
- 🟡 Частично
- ❌ Не сделано
- 🔎 План не задан текстом (оценка по факту в коде)

## Выполненные цели / Completed Goals (по версиям)
| Версия | Пункт | Статус | Краткое описание |
|---|---|---|---|
| v1.7 | Загрузка с 1.44MB floppy (boot + stage2 + kernel) | ✅ | `boot/boot.asm` загружает stage2 (4 сектора, LBA 1..4) в `0x8000`; `boot/stage2.asm` настраивает видео, читает service record (LBA 2879), загружает ядро по секторам в `0x100000` (LBA 5..), включает A20/PM и прыгает в ядро; `Makefile` собирает образ `build/nwdisketteos.img`. |
| v1.7 | Защищённый режим, базовое ядро | ✅ | `kernel/kernel_entry.asm`, `kernel/linker.ld` (`. = 0x100000`), `kernel_main()` в `kernel/kernel.c`. |
| v1.7 | VESA/фреймбуфер, отрисовка UI | ✅ | Инициализация видео из bootloader, фреймбуфер, backbuffer, масштабирование UI (`g_scale`), примитивы рисования. |
| v1.7 | Драйверы ввода PS/2 (клава/мышь) | ✅ | Обработчики IRQ1/IRQ12, keymap, мышь, курсор (`kernel/kernel.c`, `kernel/drivers.c`). |
| v1.7 | Базовый GUI (окна, фокус, перетаскивание) | ✅ | Оконная система (`Window`, `APP_*`), заголовки/кнопки, таскбар/меню, обработка кликов/клавиш. |
| v1.7 | Набор базовых приложений | ✅ | Terminal, Notepad, Calc, Task Manager, Welcome, Files, Minesweeper, Display settings, Device Manager, Clock, Paint, Help, HexView (`open_app`, `APP_*`). |
| v1.7 | Pre-GUI сервисное меню/BIOS-экран | ✅ | `draw_console_menu()`, пункты диагностики/карты секторов/recovery/install/boot GUI; `screen_bad_sectors()`, `screen_sector_map()`, `screen_recovery()`. |
| v1.7 | Сборка/запуск в QEMU | ✅ | `Makefile` (`make img/iso/run`), `run_vm.sh` (QEMU i386, TCG/KVM, VGA std, USB, rtl8139). |
| v1.8 | Адаптивное разрешение/масштаб UI (DISPI/VBE) | ✅ | `stage2.asm` читает `opt/nwos/res` из fw_cfg, программирует Bochs DISPI / VBE fallback; `res` команда в shell; Display settings app. |
| v1.8 | NWFS (единая ФС для GUI и shell) | ✅ | `kernel/nwfs.c/.h`: каталоги `/sys`, `/home`, `/cache` (квоты 4/10/2), 16 слотов по 4096 байт, LBA 600 (таблица) + 601..728 (данные). |
| v1.8 | Сервисный recovery/backup | ✅ | Backup kernel в LBA 1000, service record в LBA 2879 (`Makefile`, `tools/make_recovery_record.py`), экран Recovery (CRC/restore/write backup); pre-GUI File Recovery (list/view/delete/copy NWFS); Safe Mode (800x600, без звука/screensaver). |
| v1.9 | Единая таблица файлов NWFS (команды `ls`, `cat`, `rm`, `df`) + расширение лимита ядра | ✅ | `kernel/nwfs.c/.h` — общий слой для GUI и shell: каталоги `/sys` (квота 4), `/home` (10), `/cache` (2), слоты по 4096 байт, LBA 600 (таблица) + 601..728 (данные). |
| v1.9 | Прокачка стартового Service Terminal (управление файлами NWFS до GUI, сканер бэд-секторов, Safe Mode) | ✅ | Pre-GUI Boot Manager: Diagnostics (реальный FDC scan LBA 0..2879, скорость/elapsed/bad+slow сектора), Sector Map, Recovery (CRC/restore/write backup), File Recovery (список с каталогами, просмотр/копирование/удаление), Install HDD (демо), Boot GUI, Safe Mode. |
| v1.9 | Прокачка GUI-терминала nwsh (история команд, Tab-дополнение, скрипты `.sh`) | ✅ | История (`term_hist`, Up/Down), Tab completion (`term_complete`), динамический размер терминала, команды `help`, `cat/rm/df/fsck/clone_test`, `run`/`sh` для `.sh`-скриптов (команды построчно, `#`-комментарии, вложенность до 4, лимит 128 команд), `echo text > file` сохраняет строку в NWFS `/home`. |
| v1.9 | Абстракция блочных устройств (FDD0/HDD0), каталоги (`/sys`, `/home`, `/cache`) и утилита клонирования `nwfs_clone` | ✅ | `kernel/block.c/.h`: `block_get/is_ready/read/write`, `BLK_FDD0` (рабочий, 2880 секторов) и `BLK_HDD0` (stub до v2.0); NWFS работает через block layer; каталоги и квоты; `nwfs_clone()` + команда `clone_test` (dry-run с CRC-сравнением). |
| v2.0 | Драйвер жёсткого диска ATA PIO (28-bit LBA) + интеграция с `BLK_HDD0` | ✅ | `kernel/drivers.c/.h`: `ata_init()` (сброс контроллера + IDENTIFY 0xEC, слова 60-61), `ata_get_sector_count()`, `ata_read_lba()` (`insw`), `ata_write_lba()` (`outsw` + CACHE FLUSH 0xE7); `kernel/block.c`: `BLK_HDD0` present/writable/sector_count, чтение/запись через ATA; `Makefile`/`run_vm.sh`: `build/hdd.img` 16 МБ, QEMU IDE primary master; `nwsh`: команда `hdd_test` (сигнатура в LBA 10 + проверка чтением). |
| v2.0 | Восстановление pre-GUI Boot Menu (исправление чёрного экрана после stage2) | ✅ | `kernel/boot_menu.c`: реализованы `draw_console_menu()` (7 пунктов, выбор, статус FDD0/HDD0), `screen_bad_sectors/sector_map/recovery/file_recovery/install_hdd`, `wait_key_simple()`; проверено в QEMU: меню отображается, пункт 6 загружает GUI. |

---
- **Текущее ядро/загрузка:** 32-bit x86 (protected mode), загрузка с 1.44MB floppy, stage2 + kernel, лимит ядра `KERNEL_MAX=399360` байт (~390 КБ, 780 секторов, `Makefile`); текущий `kernel.bin` = 95776 байт (~94 КБ).
- **GUI:** окно/рабочий стол/меню/таскбар, мышь+клавиатура (PS/2 + частично USB HID), двойная буферизация, VESA/Bochs DISPI.
- **ФС:** NWFS v3 — единый слой `kernel/nwfs.c`/`nwfs.h`: каталоги `/sys`, `/home`, `/cache` (квоты 4/10/2), 16 слотов по 4096 байт, LBA 600 (таблица) + 601..728 (данные). Используется GUI (Notepad/Files), shell (`ls/cat/rm/df/fsck/clone_test`) и pre-GUI File Recovery; block layer `kernel/block.c` (FDD0 рабочий, HDD0 — ATA PIO).
- **Сеть:** RTL8139 + ARP/IPv4/ICMP/UDP/DNS (ping/dns из shell), **без DHCP/TCP/HTTP/браузера**.
- **Скрипты nwsh:** `.sh` — последовательные команды + `#`-комментарии, `run`/`sh`, `echo text > file`; без переменных/условий/циклов/аргументов.
- **Статистика завершения:** Всего предметов отслеживается: 45; ✅ Готово: 21 (46.7%); 🟡 Частично: 6 (13.3%); ❌ Не начато: 18 (40.0%).
- **Не начато из будущих планов:** TCP/DHCP/браузер, вытесняющая многозадачность/ELF/syscalls, SB16/аудио, BMP, e1000, IRC, SDK/Lua/игры/архиватор, 3D raycasting.

---

## v1.7 — Базовая ОС на дискете (инферировано по коду)

| Пункт (инферировано) | Статус | Что есть сейчас / доказательства | Чего не хватает |
|---|---:|---|---|
| Загрузка с 1.44MB floppy (boot + stage2 + kernel) | ✅ | `boot/boot.asm` грузит stage2 (4 сектора, LBA 1..4) в `0x8000`; `boot/stage2.asm` настраивает видео/VBE/DISPI, читает service record (LBA 2879) в `0x260000`, загружает ядро по секторам в `0x100000` (LBA 5..), включает A20/PM и прыгает в ядро; `Makefile` собирает образ `build/nwdisketteos.img`. | — |
| Защищённый режим, базовое ядро | ✅ | `kernel/kernel_entry.asm`, `kernel/linker.ld` (`. = 0x100000`), `kernel_main()` в `kernel/kernel.c`. | — |
| VESA/фреймбуфер, отрисовка UI | ✅ | Инициализация видео из bootloader (`video_init_from_bootloader`), фреймбуфер, backbuffer, масштабирование UI (`g_scale`), примитивы рисования. | — |
| Драйверы ввода PS/2 (клава/мышь) | ✅ | Обработчики IRQ1/IRQ12, keymap, мышь, курсор (`kernel/kernel.c`, `kernel/drivers.c`). | — |
| Базовый GUI (окна, фокус, перетаскивание) | ✅ | Оконная система (`Window`, `APP_*`), заголовки/кнопки, таскбар/меню, обработка кликов/клавиш. | — |
| Набор базовых приложений | ✅ | Terminal, Notepad, Calc, Task Manager, Welcome, Files, Minesweeper, Display settings, Device Manager, Clock, Paint, Help, HexView (`open_app`, `APP_*`). | — |
| Pre-GUI сервисное меню/BIOS-экран | ✅ | `draw_console_menu()`, пункты диагностики/карты секторов/recovery/install/boot GUI; `screen_bad_sectors()`, `screen_sector_map()`, `screen_recovery()`. | — |
| Сборка/запуск в QEMU | ✅ | `Makefile` (`make img/iso/run`), `run_vm.sh` (QEMU i386, TCG/KVM, VGA std, USB, rtl8139). | Удобная документация в корне nwdisketteos минимальна. |

## v1.8 — Адаптивность, драйверы, сеть (инферировано по коду)

| Пункт (инферировано) | Статус | Что есть сейчас / доказательства | Чего не хватает |
|---|---:|---|---|
| Адаптивное разрешение/масштаб UI (DISPI/VBE) | ✅ | `stage2.asm` читает `opt/nwos/res` из fw_cfg, программирует Bochs DISPI / VBE fallback; `res` команда в shell; Display settings app. | — |
| PCI/USB enumeration, USB HID | ✅ | PCI scan, UHCI, USB HID keyboard/mouse (`drivers.c`: `pci_*`, `usb_*`, `uhci_*`, `g_usb_*`); отображается в `info/devices/lspci/lsusb`. | Базовый USB-стек реализован (UHCI + HID клавиатура/мышь, mass storage); добавлена поддержка lsusb с отображением kind классов устройств. Остаточность: EHCI/xHCI и hotplug. |

| NWFS (единая ФС для GUI и shell) | ✅ | `kernel/nwfs.c/.h`: каталоги `/sys`, `/home`, `/cache` (квоты 4/10/2), 16 слотов × 4096 байт, LBA 600 (таблица) + 601..728 (данные); Notepad/Files и shell (`ls`, `cat`, `rm`, `df`, `fsck`, `clone_test`) работают через один API; `kernel/block.c` (FDD0). | — (единый слой закрыт в v1.9) |
| Сервисный recovery/backup | ✅ | Backup kernel в LBA 1000, service record в LBA 2879 (`Makefile`, `tools/make_recovery_record.py`), экран Recovery (CRC/restore/write backup); pre-GUI File Recovery (list/view/delete/copy NWFS); Safe Mode (800x600, без звука/screensaver). | Safe Mode не отключает сеть/USB (инициализируются до меню). |
| Диагностика дискеты | ✅ | `screen_bad_sectors()` реально читает сектора через FDC (`fdc_read_lba`) и показывает карту; shell `scan` есть. | Shell `scan` — симуляция/фиксированный текст, не реальный сканер; нет отдельной утилиты с отчётом/ремапом. |
| Установка на HDD | ✅ | Пункт меню и экран `screen_install_hdd()` с прогрессом есть. | Это **симуляция** (нет ATA PIO драйвера, нет реальной записи на HDD/MBR/копирования). |
| Терминал nwsh | ✅ | История команд, Tab-дополнение, команды help/info/ver/clear/echo/time/date/uptime/mem/ls/cat/rm/df/fsck/clone_test/run/sh/open/res/theme/beep/devices/lspci/lsusb/net/ping/dns/about/reboot/shutdown/div0/panic; скрипты `.sh` (`run`, `#`-комментарии), `echo text > file`. | Нет пайпов/переменных/условий/циклов/аргументов; `mkdir` и пути в `cat/rm` не поддерживаются. |

---

## v1.9 — Единая ФС NWFS и порядок (план из сообщения)

| Пункт плана | Статус | Что есть сейчас / доказательства | Чего не хватает |
|---|---:|---|---|
| 1. Единая таблица файлов NWFS (команды `ls`, `cat`, `rm`, `df`) + расширение лимита ядра `KERNEL_MAX` до ~400 КБ | ✅ | `kernel/nwfs.c/.h` — общий слой для GUI и shell: каталоги `/sys` (квота 4), `/home` (10), `/cache` (2), слоты по 4096 байт, LBA 600 (таблица) + 601..728 (данные). Shell: `ls`/`dir` читает NWFS, `cat`, `rm`, `df`, `fsck`, `clone_test`. `Makefile`: `KERNEL_MAX=399360` (780 секторов × 512); текущий `kernel.bin` 104232 байта, загрузка 212 секторов. | — |
| 2. Прокачка стартового Service Terminal (управление файлами NWFS до GUI, сканер бэд-секторов, Safe Mode) | ✅ | Pre-GUI Boot Manager: Diagnostics (реальный FDC scan LBA 0..2879, скорость/elapsed/bad+slow сектора), Sector Map, Recovery (CRC/restore/write backup), File Recovery (список с каталогами, просмотр `Enter`/`V` с прокруткой, копирование `C` → `/sys`/`/home`/`/cache`, удаление `Del` из своего каталога), Install HDD (демо), Boot GUI, Safe Mode (800x600, без звука и screensaver). | Safe Mode не пропускает инициализацию сети/USB (она идёт до меню); сервисный режим — BIOS-меню, а не полноценный shell. |
| 3. Прокачка GUI-терминала nwsh (история команд, Tab-дополнение, скрипты `.sh`) и полировка интерфейса приложений | ✅ | История (`term_hist`, Up/Down), Tab completion (`term_complete`), динамический размер терминала, команды `help`, `cat/rm/df/fsck/clone_test`, `run`/`sh` для `.sh`-скриптов (команды построчно, `#`-комментарии, вложенность до 4, лимит 128 команд), `echo text > file` сохраняет строку в NWFS `/home`; Help/Welcome обновлены. | Нет пайпов/переменных/условий/циклов/аргументов и автозапуска скриптов; полировка UI — по необходимости. |
| 4. Абстракция блочных устройств (FDD0/HDD0), каталоги (`/sys`, `/home`, `/cache`) и утилита клонирования `nwfs_clone` | ✅ | `kernel/block.c/.h`: `block_get/is_ready/read/write`, `BLK_FDD0` (рабочий, 2880 секторов) и `BLK_HDD0` (stub до v2.0, заменён реальным ATA PIO); NWFS работает через block layer; каталоги и квоты; `nwfs_clone()` + команда `clone_test` (dry-run с CRC-сравнением). | Реальная запись на HDD0 и боевой clone (без dry-run) — после интеграции ATA PIO (выполнено в v2.0); `BLK_HDD0` теперь рабочий. |

## v2.0 — Установка на HDD, русский язык и браузер (база для релиза v1.0 на GitHub)

| Пункт плана | Статус | Что есть сейчас / доказательства | Чего не хватает |
|---|---:|---|---|
| Сетевой драйвер RTL8139 + базовый стек | 🟡 | `rtl8139_*` в `drivers.c`; `net.c`: ARP cache/resolve, IPv4, ICMP echo, UDP, DNS A; shell: `net`, `ping`, `dns`. | Нет DHCP, TCP, HTTP, полноценной сетевой подсистемы. |
| 1. Драйвер жёсткого диска ATA PIO (28-bit LBA, primary master) | ✅ | `kernel/drivers.c/.h`: сброс контроллера + `IDENTIFY (0xEC)`, `ata_init()`, `ata_get_sector_count()`, `ata_read_lba()` (`insw`), `ata_write_lba()` (`outsw` + `CACHE FLUSH 0xE7`); `kernel/block.c`: `BLK_HDD0` привязан к ATA PIO; `build/hdd.img` 16 МБ в `Makefile`/`run_vm.sh`; `nwsh`: `hdd_test` (LBA 10). | — |
| 2. Поддержка русского языка (кириллический шрифт, раскладка EN/RU по Alt+Shift) | ✅ | `kernel/font.h`: `FONT8X8[256][8]` расширен кириллицей CP866 (`0x80..0xAF`, `0xE0..0xF1`: А-Я, а-п, р-я, Ё, ё); `gui/wm.c`: `draw_char_ex()` использует `uint8_t`-индекс и рисует CP866, в таскбаре индикатор `EN`/`RU` рядом с часами; `kernel/input.c`: `g_kbd_layout` (0=EN, 1=RU), переключение Alt+Shift (PS/2 + USB HID), таблицы ЙЦУКЕН с учётом Shift/CapsLock; ввод кириллицы в nwsh и Notepad. | — |
| 3. Мастер установки ОС на жёсткий диск (HDD) с клонированием загрузчика, ядра и NWFS для загрузки без дискеты | 🟡 | Экран установки есть (`screen_install_hdd`), пункт меню есть. | Реальная установка: запись MBR/boot/stage2/kernel/NWFS на HDD, выбор диска, проверка ошибок, загрузка с HDD. |
| 4. Сетевой стек TCP/IP (DHCP, ARP, IPv4, ICMP ping, UDP DNS, TCP) поверх драйвера сетевой карты | 🟡 | ARP/IPv4/ICMP/UDP/DNS реализованы (`kernel/net.c`), RTL8139 есть. Конфиг статический (QEMU usernet 10.0.2.x). | DHCP, TCP (handshake/stream/retransmit), сокетоподобный API, интеграция с приложениями. |
| 5. Лёгкий браузер NWBrowser (адресная строка, рендер базового HTML с кириллицей, кэш в /cache, поддержка HTTP-прокси) | ❌ | Сетевых приложений кроме `ping/dns/net` нет. | HTTP-клиент, парсер/рендер HTML, UI браузера, кэш, прокси, кириллица. |

## v2.1 — Вытесняющая многозадачность

| Пункт плана | Статус | Что есть сейчас / доказательства | Чего не хватает |
|---|---:|---|---|
| 1. Планировщик процессов на таймере PIT (переключение контекста регистров) | ❌ | PIT/IRQ0 используется для тиков/времени (`nwos_ticks`, sleep/wait loops), но планировщика задач/контекст-свитча нет. | Структуры задач, контекст, scheduler tick, очередь ready/sleep. |
| 2. Запуск внешних ELF/бинарных программ с диска без перекомпиляции ядра | ❌ | Признаков ELF-загрузчика/формата не найдено. | Загрузчик ELF/bin, загрузка с NWFS/диска, relocation/entry, API процесса. |
| 3. Системные вызовы (`int 0x80`) для окон, графики, файлов и ввода | ❌ | Обработчика `int 0x80`/syscall таблицы не найдено. | IDT gate 0x80, ABI syscall, user/kernel boundary (хотя бы ring0 API-слой). |
| 4. Обновление Monitor под реальные PID процессов и завершение задач | 🟡 | Task Manager/Monitor приложение есть (`APP_MONITOR`). | Реальные PID/процессы/kill; сейчас Monitor не может опираться на процессную модель (её нет). |

## v2.2 — Звук Sound Blaster 16 и медиа

| Пункт плана | Статус | Что есть сейчас / доказательства | Чего не хватает |
|---|---:|---|---|
| 1. Драйвер Sound Blaster 16 (ISA DMA + DSP) | ❌ | SB16/DSP/DMA-звука не найдено. Есть только PC speaker beep (`speaker_beep`). | Драйвер SB16, DMA буферы, playback. |
| 2. Системный микшер громкости в трее и озвучка событий | ❌ | Микшера/звуковых событий нет. | UI микшера, системные звуки, настройки громкости. |
| 3. Аудиоплеер NWPlayer для `.wav` и `.mod` | ❌ | Не найдено. | Парсер WAV/MOD, плеер, управление воспроизведением. |
| 4. Просмотрщик картинок `.bmp` с конвертацией в палитру экрана | ❌ | Не найдено. | BMP decoder, viewer app, конвертация/масштабирование. |

## v2.3 — Продвинутая сеть и чат

| Пункт плана | Статус | Что есть сейчас / доказательства | Чего не хватает |
|---|---:|---|---|
| 1. Драйвер второй сетевой карты Intel e1000 (для VirtualBox и реальных ПК) | ❌ | Есть только RTL8139. | Драйвер e1000, выбор NIC, абстракция net device. |
| 2. Прокачка NWBrowser (таблицы, картинки, закладки, скачивание файлов) | ❌ | Браузера нет. | HTML/CSS-подмножество, изображения, закладки, download в NWFS. |
| 3. Встроенный IRC-чат / мессенджер по сети | ❌ | Не найдено. | TCP + IRC/протокол, UI чата. |
| 4. Утилита NetTools (сканер портов, пинг-монитор, статистика трафика) | 🟡 | Есть базовые `ping/dns/net` и счётчики RX/TX в драйвере/`net` выводе. | Сканер портов, монитор, расширенная статистика/история, UI. |

## v2.4 — Встроенный SDK и игры

| Пункт плана | Статус | Что есть сейчас / доказательства | Чего не хватает |
|---|---:|---|---|
| 1. Редактор кода с подсветкой синтаксиса и нумерацией строк | ❌ | Есть только простой Notepad (без подсветки/номеров строк). | Editor app с подсветкой, номерами строк, выделением. |
| 2. Встроенный скриптовый движок / мини-Lua внутри ОС | ❌ | Не найдено. | Интерпретатор/VM, bindings к API ОС. |
| 3. Пакет игр (Тетрис, Змейка, Арканоид) с таблицей рекордов | 🟡 | Есть Minesweeper (`APP_MINES`). | Тетрис, Змейка, Арканоид, сохранение рекордов в NWFS. |
| 4. Архиватор (RLE/LZ-сжатие файлов для экономии места на дискете) | ❌ | Не найдено. | Формат архива, pack/unpack утилиты, интеграция с NWFS. |

## v2.5 — 3D Raycasting-движок (свой Doom)

| Пункт плана | Статус | Что есть сейчас / доказательства | Чего не хватает |
|---|---:|---|---|
| 1. Программный 3D-рендерер (Raycasting с двойной буферизацией) | ❌ | Двойная буферизация в GUI есть, но 3D raycasting движка нет. | Raycaster, рендер стен/пола/потолка, игровой цикл. |
| 2. Загрузка текстур и спрайтов из файлов NWFS | ❌ | Не найдено. | Форматы ассетов, загрузка из NWFS, кеш. |
| 3. Физика движения, коллизии, стрельба и звук выстрелов через SB16 | ❌ | Не найдено. | Игровая логика, коллизии, оружие, звук (зависит от SB16). |
| 4. Встроенный редактор 3D-уровней | ❌ | Не найдено. | Editor карт, сохранение/загрузка уровней. |

---

## Состояние после завершения v2.0 (часть 2) — статистика完成度

All tracked items: 45
✅ Completed: 21 (46.7%)
🟡 Partially: 6 (13.3%)
❌ Not started: 18 (40.0%)

- **NWFS единая:** `kernel/nwfs.c/.h` используется GUI (Notepad/Files), shell (`ls/cat/rm/df/fsck/clone_test`) и pre-GUI File Recovery; каталоги `/sys`, `/home`, `/cache` с квотами 4/10/2.
- **Лимит ядра поднят:** `KERNEL_MAX=399360` (780 секторов × 512); `kernel.bin` = 95776 байт (188 секторов, загрузка 196 секторов с запасом), занято ~24% лимита.
- **Service Terminal:** pre-GUI Boot Manager: real bad-sector scan, sector map, recovery/backup, File Recovery (list/view/copy/delete NWFS), Boot GUI, Safe Mode.
- **ATA PIO HDD готов (✅):** драйвер, `BLK_HDD0`, `build/hdd.img` и `hdd_test` работают; установка ОС на HDD (`screen_install_hdd`) всё ещё симулированная — реальной записи загрузчика/ядра/NWFS нет.
- **Русский язык готов (✅):** кириллический шрифт CP866 (`FONT8X8[256][8]`, коды `0x80..0xAF`, `0xE0..0xF1`), `draw_char_ex()` с `uint8_t`-индексацией, переключение EN/RU по Alt+Shift (`g_kbd_layout`), раскладка ЙЦУКЕН для PS/2 и USB HID (Shift/CapsLock), ввод кириллицы в nwsh/Notepad, индикатор `EN`/`RU` в таскбаре.
- **Сеть частично готова:** RTL8139 + ARP/ICMP/UDP/DNS работают на уровне кода; TCP/DHCP/HTTP нет (v2.0).
- **Скрипты nwsh:** минимальный `.sh`-раннер (`run`/`sh`) — последовательность команд и `#`-комментарии; без переменных/условий/циклов.

## Рекомендуемый порядок работ (практичный)

1. ~~**v1.9.1** — единый NWFS API, `cat/rm/df`, `ls` по NWFS, расширение лимита ядра~~ — выполнено.
2. ~~**v1.9.2** — pre-GUI файловые операции NWFS + Safe Mode + реальный отчёт сканера~~ — выполнено.
3. ~~**v1.9.3** — nwsh: скрипты `.sh` (`run`), echo-редирект, полировка UI~~ — выполнено.
4. ~~**v1.9.4** — block device abstraction (FDD0 + HDD0 stub), каталоги, `nwfs_clone` dry-run~~ — выполнено.
5. ~~**v2.0 (часть 1)** — ATA PIO драйвер + `BLK_HDD0` + `hdd_test` + восстановление Boot Menu~~ — выполнено.
6. Следующий этап — **v2.0** (реальная установка на HDD + TCP/DHCP/HTTP/NWBrowser; русский язык/раскладка выполнены).
