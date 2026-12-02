#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# OpenTricky -- quick rebuild (build-changes.bat runs this in MSYS2 UCRT64).
# The game is translated again only when the hooks into it changed; otherwise
# only the changed files are compiled.
set -euo pipefail
cd "$(dirname "$0")"
# (hooks marked "indirect only" are reached through vtables: no translation needed)
H="$(grep -h 'xbox_va == 0x.*return hook_' port/src/*.c | grep -v 'indirect only' | sha1sum | cut -c1-40)"
if [ "$(cat port/build/.hooks 2>/dev/null || true)" != "$H" ]; then
    echo "== the game hooks changed: translating the game again (about 3 minutes)"
    PYTHON=python bash port/tools/fork_regen.sh
    echo "$H" > port/build/.hooks
fi
echo "== compiling the changes"
cmake --build port/build -j "$(nproc)"
if [ -f port/build-launcher/CMakeCache.txt ]; then
    cmake --build port/build-launcher -j "$(nproc)"
    cp port/build-launcher/OpenTricky.exe dist/OpenTricky/
fi
cp "port/build/SSX Tricky.exe" dist/OpenTricky/
echo
echo "Done: dist/OpenTricky/SSX Tricky.exe updated."
