#!/bin/bash
# win_tray_check.sh - трей і notify нового nx на Windows (nxhost-nx/hosttray.nx, Shell_NotifyIconW): win_item.nx у nx.exe
# відкриває значок з меню, показує повідомлення; win_poke.exe замість провідника шле вікну трею ті самі повідомлення
# (кліки, клік по повідомленню, TaskbarCreated) і клавіші у відкрите меню. Локально - під wine на своєму Xvfb з
# робочим столом wine (там є трей), без жодного вікна на екрані; у CI - на справжній Windows.
# Запуск: NX_WIN=/шлях/nx.exe NX_POKE=/шлях/win_poke.exe bash tests/tray/win_tray_check.sh
#   (win_poke.exe: nxc tests/tray/win_poke.nx -o win_poke.exe --pe --target windows-x64)
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
EXE="${NX_WIN:?NX_WIN}"
POKE="${NX_POKE:?NX_POKE}"
W="$(mktemp -d)"
XPID=""
APID=""
RUN=""
cleanup() {
    [ -n "$APID" ] && kill "$APID" 2>/dev/null
    if [ -n "$RUN" ]; then
        ws=$(command -v wineserver || ls /usr/lib/*/wine/wineserver /usr/lib/wine/wineserver 2>/dev/null | head -1)
        [ -n "$ws" ] && "$ws" -k 2>/dev/null
    fi
    if [ -n "$XPID" ]; then kill "$XPID" 2>/dev/null; wait "$XPID" 2>/dev/null; fi
    rm -rf "$W"
}
trap cleanup EXIT
LIB="$ROOT/lib"
if [ "${OS:-}" = Windows_NT ]; then
    command -v cygpath >/dev/null && LIB="$(cygpath -m "$LIB")"
else
    command -v Xvfb >/dev/null && command -v wine >/dev/null || { echo "трей Windows: wine чи Xvfb нема - пропущено"; exit 0; }
    mkfifo "$W/dfd"
    Xvfb -displayfd 3 -screen 0 800x600x24 -nolisten tcp 3>"$W/dfd" >/dev/null 2>&1 &
    XPID=$!
    n=$(timeout 10 head -1 "$W/dfd")
    [ -n "$n" ] && kill -0 "$XPID" 2>/dev/null || { echo "трей Windows: Xvfb не запустився"; exit 1; }
    . "$ROOT/tests/common.sh"
    export WINEPREFIX="${NX_CACHE}/wine-gui" WINEDEBUG=-all DISPLAY=":$n"
    mkdir -p "$WINEPREFIX"
    RUN=wine
    LIB="Z:$LIB"
    wine explorer /desktop=shell,800x600 >/dev/null 2>&1 &   # робочий стіл wine з треєм
    sleep 4
fi
export NX_NO_CACHE=1 NX_PATH="$LIB"
unset NX_HEADLESS
cd "$HERE"
$RUN "$EXE" win_item.nx > "$W/out" 2>"$W/err" &
APID=$!
P() { r=$($RUN "$POKE" "$@" 2>&1 | tr -d "\r"); case "$r" in ok*) ;; *) echo "poke $*: $r";; esac; }
# вивід nx буферизується до виходу - чекати не рядок, а саме вікно трею (з'являється в trayOpen)
P wait
sleep 1
P ev 1 514; P ev 1 520; P ev 1 1029; P tbc; sleep 1   # tbc - значки додаються знову, подій немає
P ev 1 517; sleep 1; P key 40; P key 13; sleep 1     # меню: перший пункт "Відкрити"
P ev 1 517; sleep 1; P key 38; P key 13              # меню: останній пункт "Вийти"
for _ in $(seq 1 300); do kill -0 "$APID" 2>/dev/null || break; sleep 0.1; done
got=$(tr -d '\r' < "$W/out" | sed 's/, x: -\?[0-9]*, y: -\?[0-9]*//')
want=$(printf '%s\n' OPEN "NOTIFY 1 null" SET "EV {type: activate}" "EV {type: secondary}" "EV {type: notification}" \
    "EV {type: menu, id: open}" "EV {type: menu, id: quit}" BYE)
if [ "$got" = "$want" ]; then
    echo "трей Windows: значок, підказка, повідомлення, кліки, меню, TaskbarCreated - OK"
    exit 0
fi
echo "трей Windows: ПРОВАЛ"
diff <(echo "$want") <(echo "$got")
cat "$W/err" | head -5
exit 1
