#!/bin/bash
# S9/S10: sys/dyn на Windows під wine (win_dyn.nx; вікон нема). Вивід порівнюється з win_dyn.expected.
#   bash tests/systems/win_dyn.sh      (NXC=... - інший nxc; WINEPREFIX - інакше тимчасовий)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
cd "$ROOT" || exit 1   # nxc шукає selfhost/prelude відносно теки запуску
export NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}" NX_NO_CACHE=1
command -v wine >/dev/null || { echo "win_dyn: нема wine - пропущено"; exit 0; }
WS=wineserver; [ -x /usr/lib/x86_64-linux-gnu/wine/wineserver ] && WS=/usr/lib/x86_64-linux-gnu/wine/wineserver
W="$(mktemp -d)"; trap 'WINEPREFIX="${WINEPREFIX:-$W/pfx}" $WS -k 2>/dev/null; rm -rf "$W"' EXIT
"$NXC" tests/systems/win_dyn.nx -o "$W/win_dyn.exe" --pe --target windows-x64 || { echo "❌ win_dyn не зібрався"; exit 1; }
out=$(cd "$W" && env -u DISPLAY -u WAYLAND_DISPLAY WINEPREFIX="${WINEPREFIX:-$W/pfx}" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=" timeout 300 wine win_dyn.exe 2>/dev/null | tr -d '\r'); code=$?
if [ "$out" == "$(cat tests/systems/win_dyn.expected)" ]; then echo "✅ win_dyn"; else echo "❌ win_dyn: вивід інший"; echo "$out"; exit 1; fi
