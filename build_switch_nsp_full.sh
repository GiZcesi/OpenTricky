#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# OpenTricky for the Nintendo Switch -- a self-contained application NSP.
#
#   ./build_switch_nsp_full.sh path/to/prod.keys path/to/cover.png path/to/game
#
# Unlike build_switch_nsp.sh (the small nx-hbloader forwarder), this packs the
# game itself as ExeFS `main` (an NSO) and puts the extracted disc in the
# program-NCA RomFS.  The result is a normal application: no NRO and no `game/`
# directory on the SD card are needed.  Build it from your own disc; it contains
# game data and translated code and must not be uploaded.
#
# `game` is the extracted disc: game/default.xbe and game/data/... (extract the
# USA Xbox ISO with extract-xiso, or use the `game` folder build_switch.sh
# already uses).  Build the game first with build_switch.sh, so that
# port/build-switch/ssx_tricky.elf and port/build-switch/romfs/res exist.
#
# Needs devkitPro's tools (elf2nso, npdmtool, nacptool: set DEVKITPRO or put
# them on PATH), hacBrewPack (HACBREWPACK, GPL-2.0, not shipped here), Python 3
# with Pillow, and about 9 GiB of free disk space.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$ROOT"

KEYS="${1:-}"; COVER="${2:-}"; GAME_DIR="${3:-}"
if [ -z "$KEYS" ] || [ -z "$COVER" ] || [ -z "$GAME_DIR" ]; then
    echo "usage: ./build_switch_nsp_full.sh path/to/prod.keys path/to/cover.png path/to/game"
    exit 2
fi
[ -f "$KEYS" ] || { echo "no key file at $KEYS"; exit 1; }
[ -f "$COVER" ] || { echo "no picture at $COVER"; exit 1; }
[ -f "$GAME_DIR/default.xbe" ] || { echo "no $GAME_DIR/default.xbe: pass the extracted disc folder"; exit 1; }

ELF="${ELF:-$ROOT/port/build-switch/ssx_tricky.elf}"
RES="${RES:-$ROOT/port/build-switch/romfs/res}"
[ -f "$ELF" ] || { echo "no $ELF: run ./build_switch.sh first"; exit 1; }
[ -d "$RES" ] || { echo "no $RES: run ./build_switch.sh first"; exit 1; }

tool() {
    if [ -n "${DEVKITPRO:-}" ] && [ -x "$DEVKITPRO/tools/bin/$1" ]; then
        echo "$DEVKITPRO/tools/bin/$1"
    else
        command -v "$1"
    fi
}
ELF2NSO="$(tool elf2nso)" || { echo "elf2nso not found (set DEVKITPRO)"; exit 1; }
NPDMTOOL="$(tool npdmtool)" || { echo "npdmtool not found (set DEVKITPRO)"; exit 1; }
NACPTOOL="$(tool nacptool)" || { echo "nacptool not found (set DEVKITPRO)"; exit 1; }
HACBREWPACK="${HACBREWPACK:-$(command -v hacbrewpack || true)}"
[ -n "$HACBREWPACK" ] && [ -x "$HACBREWPACK" ] || {
    echo "hacbrewpack not found: set HACBREWPACK=/path/to/hacbrewpack (GPL-2.0)"; exit 1;
}
command -v python3 >/dev/null 2>&1 || { echo "Python 3 is needed"; exit 1; }
python3 -c "import PIL" </dev/null 2>/dev/null || { echo "Python needs Pillow"; exit 1; }

VERSION="$(
    sed -n 's/^#define OT_VERSION_MAJOR //p' port/src/version.h | tr -d '\r' | head -1
).$(
    sed -n 's/^#define OT_VERSION_MINOR //p' port/src/version.h | tr -d '\r' | head -1
).$(
    sed -n 's/^#define OT_VERSION_PATCH //p' port/src/version.h | tr -d '\r' | head -1
)"
TITLE_ID=0500535358540000
STAGE="$ROOT/build/nsp-full"
rm -rf "$STAGE"
mkdir -p "$STAGE"/{exefs,control,romfs/out,tmp}

echo "== [1/4] the game as an NSO"
"$ELF2NSO" "$ELF" "$STAGE/exefs/main"
"$NPDMTOOL" port/switch/nsp/application-npdm.json "$STAGE/exefs/main.npdm"

echo "== [2/4] control data (version $VERSION)"
"$NACPTOOL" --create "SSX Tricky" "OpenTricky" "$VERSION" \
    "$STAGE/control/control.nacp" --titleid="$TITLE_ID"
python3 - "$COVER" "$STAGE/control/icon_AmericanEnglish.dat" <<'PY'
from PIL import Image
import sys
img = Image.open(sys.argv[1]).convert("RGB")
img = img.resize((256, 256), Image.LANCZOS)
img.save(sys.argv[2], "JPEG", quality=95, optimize=True)
PY

echo "== [3/4] the program RomFS (game/ + res/)"
mkdir -p "$STAGE/romfs/game"
cp -R "$GAME_DIR"/. "$STAGE/romfs/game/"
cp -R "$RES"/. "$STAGE/romfs/res/"

echo "== [4/4] hacBrewPack"
(
    cd "$STAGE"
    "$HACBREWPACK" -k "$KEYS" \
        --exefsdir   exefs \
        --romfsdir   romfs \
        --controldir control \
        --tempdir    tmp/temp \
        --ncadir     tmp/nca \
        --backupdir  tmp/backup \
        --nspdir     out \
        --nologo
)
NSP="$(find "$STAGE/out" -maxdepth 1 -name '*.nsp' -print -quit)"
[ -n "$NSP" ] || { echo "hacBrewPack made no NSP"; exit 1; }

mkdir -p dist/switch
cp "$NSP" "$ROOT/dist/switch/SSX Tricky.nsp"
python3 port/tools/switch/inspect_nsp.py "$ROOT/dist/switch/SSX Tricky.nsp"
if command -v sha256sum >/dev/null 2>&1; then
    sha256sum "$ROOT/dist/switch/SSX Tricky.nsp" > "$ROOT/dist/switch/SSX Tricky.nsp.sha256"
else
    shasum -a 256 "$ROOT/dist/switch/SSX Tricky.nsp" > "$ROOT/dist/switch/SSX Tricky.nsp.sha256"
fi
rm -rf "$STAGE/tmp"

echo
echo "Done: dist/switch/SSX Tricky.nsp ($VERSION)."
echo "Install it with Sphaira/DBI/Tinfoil on CFW with signature patches."
echo "It contains your game: keep it to yourself."
