#!/bin/bash
# S9/S10: sys/dyn на Windows під wine (win_dyn.nx; вікон нема) і sys/win (win_reg.nx: реєстр, служби). Вивід кожної програми порівнюється з tests/systems/<ім'я>.expected.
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
for b in win_dyn_thread win_exit_thread win_reg; do
    "$NXC" tests/systems/$b.nx -o "$W/$b.exe" --pe --target windows-x64 || { echo "❌ $b не зібрався"; exit 1; }
done
wr() {   # wr ім'я очікуваний-код: вивід має збігатися з tests/systems/ім'я.expected
    (cd "$W" && env -u DISPLAY -u WAYLAND_DISPLAY WINEPREFIX="${WINEPREFIX:-$W/pfx}" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winealsa.drv,winepulse.drv=d" timeout 300 wine "$1.exe" >"$1.out" 2>/dev/null); code=$?
    tr -d '\r' < "$W/$1.out" > "$W/$1.txt"
    if [ "$code" != "$2" ]; then echo "❌ $1: код виходу $code, очікувався $2"; cat "$W/$1.txt"; exit 1; fi
    if ! cmp -s "$W/$1.txt" "tests/systems/$1.expected"; then echo "❌ $1: вивід інший"; cat "$W/$1.txt"; exit 1; fi
}
wr win_dyn 0
wr win_dyn_thread 1
wr win_exit_thread 3
wr win_reg 0
echo "✅ win_dyn"
