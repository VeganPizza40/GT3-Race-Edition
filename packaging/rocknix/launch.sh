#!/bin/sh
# GT3: Race Edition on a ROCKNIX handheld (aarch64). Runs from wherever it is unpacked; config, saves and logs
# stay in data/ beside it.
#   GT3_DISC=<image>  the Gran Turismo 3 disc image (default: the first "Gran Turismo 3*" in the PS2 roms folder)
[ -f /etc/profile ] && . /etc/profile >/dev/null 2>&1
APP=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
LOG=$APP/logs/launch.log
mkdir -p "$APP/logs" "$APP/data"
echo "===== $(date -u +%FT%TZ) launch $(cat "$APP/VERSION" 2>/dev/null)" >> "$LOG"
[ -f "$APP/data/config.ini" ] || cp "$APP/config.default.ini" "$APP/data/config.ini"

# SDL3 names its driver variables differently from the SDL2 ones ROCKNIX's profile sets.
export SDL_VIDEO_DRIVER=wayland SDL_AUDIO_DRIVER=pulseaudio
export WAYLAND_DISPLAY="${WAYLAND_DISPLAY:-wayland-1}" XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/var/run/0-runtime-dir}"
export GT3R_DATA_DIR="$APP/data"
# Adreno (Turnip): draw without tiled rendering, about 13% faster on an Adreno 650. (It does not stop the GPU hangs seen there.)
export TU_DEBUG="${TU_DEBUG:+$TU_DEBUG,}sysmem"

if [ -z "$GT3_DISC" ]; then
  for f in "/storage/roms/ps2/Gran Turismo 3"*.chd "/storage/roms/ps2/Gran Turismo 3"*.iso; do
    [ -f "$f" ] && { GT3_DISC=$f; break; }
  done
fi
# The quit hotkey (L1 + Select + Start) ends the process named here.
type set_kill >/dev/null 2>&1 && set_kill set "gt3r"

cd "$APP" || exit 1
# Without a disc image the game opens on its own setup page. The Home button goes back to EmulationStation.
exec ./gt3r ${GT3_DISC:+"$GT3_DISC"} --guide-quits "$@" >> "$LOG" 2>&1
