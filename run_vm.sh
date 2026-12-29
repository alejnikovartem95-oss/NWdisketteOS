#!/usr/bin/env bash
# Launch NWdisketteOS in QEMU.
# Default: a normal window at 1:1 pixel scale (no fullscreen, no stretching).
#   NWOS_RES=WxH         force guest resolution (e.g. NWOS_RES=1024x576)
#   NWOS_FULLSCREEN=1    start fullscreen at the host resolution (opt-in)
# Exit: close the QEMU window, or Start > Shut Down inside the OS, or Ctrl+C.
# QEMU keys: Ctrl+Alt+F toggles fullscreen, Ctrl+Alt+G releases the mouse.
set -e
cd "$(dirname "$(readlink -f "$0")")"
IMG=build/nwdisketteos.img
HDD_IMG="${NWOS_HDD:-build/hdd.img}"
if [ ! -f "$IMG" ]; then
    make
fi
if [ ! -f "$HDD_IMG" ]; then
    mkdir -p "$(dirname "$HDD_IMG")"
    dd if=/dev/zero of="$HDD_IMG" bs=1M count=16 status=none
fi

ACCEL=(-accel tcg -cpu pentium3)
if [ -r /dev/kvm ] && [ -w /dev/kvm ]; then
    ACCEL=(-accel kvm -cpu host)
fi

FULLSCREEN=0
if [ "${NWOS_FULLSCREEN:-0}" = "1" ]; then
    FULLSCREEN=1
fi

# --- detect host resolution -------------------------------------------------
HOST_RES=""
if [ -n "${DISPLAY:-}" ] && command -v xrandr >/dev/null 2>&1; then
    HOST_RES=$(xrandr --query 2>/dev/null | awk '
        / connected primary/ { for (i=1;i<=NF;i++) if ($i ~ /^[0-9]+x[0-9]+\+/) { split($i,a,"+"); print a[1]; exit } }')
    if [ -z "$HOST_RES" ]; then
        HOST_RES=$(xrandr --query 2>/dev/null | awk '
            / connected/ { for (i=1;i<=NF;i++) if ($i ~ /^[0-9]+x[0-9]+\+/) { split($i,a,"+"); print a[1]; exit } }')
    fi
    if [ -z "$HOST_RES" ]; then
        HOST_RES=$(xrandr --current 2>/dev/null | sed -n 's/.*current \([0-9][0-9]*\) x \([0-9][0-9]*\).*/\1x\2/p' | head -n1)
    fi
fi
if [ -z "$HOST_RES" ] && [ -n "${DISPLAY:-}" ] && command -v xdotool >/dev/null 2>&1; then
    HOST_RES=$(xdotool getdisplaygeometry 2>/dev/null | awk '{print $1"x"$2}')
fi
if [ -z "$HOST_RES" ] && [ -n "${DISPLAY:-}" ] && command -v xdpyinfo >/dev/null 2>&1; then
    HOST_RES=$(xdpyinfo 2>/dev/null | awk '/dimensions:/ {print $2; exit}')
fi
if ! printf '%s' "$HOST_RES" | grep -qE '^[0-9]{3,5}x[0-9]{3,5}$'; then
    HOST_RES=""
fi

# --- choose guest resolution ------------------------------------------------
RES="${NWOS_RES:-}"
if [ -n "$RES" ] && ! printf '%s' "$RES" | grep -qE '^[0-9]{3,5}x[0-9]{3,5}$'; then
    echo "NWdisketteOS: ignoring invalid NWOS_RES='$RES' (expected WxH, e.g. 1280x720)" >&2
    RES=""
fi

if [ -z "$RES" ]; then
    if [ "$FULLSCREEN" = "1" ]; then
        # native fullscreen: guest mode == host mode, 1:1 pixels, no scaling
        RES="$HOST_RES"
    elif [ -n "$HOST_RES" ]; then
        hw=${HOST_RES%x*}; hh=${HOST_RES#*x}
        # windowed: largest 16:9 desktop that fits the monitor with room for window chrome
        for cand in 1280x720 1024x576 960x540 800x500; do
            cw=${cand%x*}; ch=${cand#*x}
            if [ "$cw" -le $((hw - 120)) ] && [ "$ch" -le $((hh - 150)) ]; then
                RES="$cand"
                break
            fi
        done
        if [ -z "$RES" ]; then RES="800x500"; fi
    fi
fi
# with no display info at all RES stays empty -> guest falls back to 800x600

FWCFG=()
if [ -n "$RES" ]; then
    FWCFG=(-fw_cfg "name=opt/nwos/res,string=$RES")
fi

DISPLAY_ARGS=()
QEMU_FULL=()
if [ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]; then
    # zoom-to-fit=off: QEMU never stretches/upscales the guest image
    DISPLAY_ARGS=(-display gtk,zoom-to-fit=off)
    if [ "$FULLSCREEN" = "1" ]; then
        QEMU_FULL=(-full-screen)
    fi
fi

if [ "$FULLSCREEN" = "1" ]; then
    echo "NWdisketteOS: fullscreen ${RES:-800x600} (native pixels)"
else
    echo "NWdisketteOS: window ${RES:-800x600} (1:1 pixels, resizable)"
fi
echo "  Exit: close the QEMU window, or Start > Shut Down inside the OS (or Ctrl+C here)."
echo "  QEMU keys: Ctrl+Alt+F toggles fullscreen, Ctrl+Alt+G releases the mouse."

exec qemu-system-i386 "${ACCEL[@]}" \
    -m 512M -vga std -global VGA.vgamem_mb=128 \
    "${DISPLAY_ARGS[@]}" "${QEMU_FULL[@]}" "${FWCFG[@]}" \
    -drive file="$IMG",format=raw,if=floppy \
    -drive file="$HDD_IMG",format=raw,if=ide,index=0 \
    -boot a \
    -rtc base=localtime \
    -usb \
    -device rtl8139,netdev=n0 \
    -netdev user,id=n0 \
    -name "NWdisketteOS v1.0" \
    "$@"
