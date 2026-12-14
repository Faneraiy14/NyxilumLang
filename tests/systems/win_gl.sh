#!/bin/bash
# S9/S10: вікно Win32 + WGL (opengl32.dll) через sys/dyn на Windows під wine у ВІРТУАЛЬНОМУ екрані Xvfb
# (wine перекладає WGL на GLX Mesa llvmpipe). Вікна на справжньому екрані не відкриваються.
#   bash tests/systems/win_gl.sh      (NXC=... - інший nxc)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
cd "$ROOT" || exit 1   # nxc шукає selfhost/prelude відносно теки запуску
export NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}" NX_NO_CACHE=1
command -v wine >/dev/null || { echo "win_gl: нема wine - пропущено"; exit 0; }
command -v xvfb-run >/dev/null || { echo "win_gl: нема xvfb-run - пропущено"; exit 0; }
WS=wineserver; [ -x /usr/lib/x86_64-linux-gnu/wine/wineserver ] && WS=/usr/lib/x86_64-linux-gnu/wine/wineserver
W="$(mktemp -d)"; trap 'WINEPREFIX="${WINEPREFIX:-$W/pfx}" $WS -k 2>/dev/null; rm -rf "$W"' EXIT
"$NXC" tests/systems/win_gl.nx -o "$W/win_gl.exe" --pe --target windows-x64 || { echo "❌ win_gl не зібрався"; exit 1; }
out=$(cd "$W" && NX_GL_XVFB=1 LIBGL_ALWAYS_SOFTWARE=1 WINEPREFIX="${WINEPREFIX:-$W/pfx}" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=" \
    xvfb-run -a -s "-screen 0 640x480x24" env -u WAYLAND_DISPLAY timeout 300 wine win_gl.exe 2>/dev/null | tr -d '\r'); code=$?
echo "$out"
if [ "$(echo "$out" | tail -1)" = OK ]; then echo "✅ win_gl"; else echo "❌ win_gl"; exit 1; fi
