#!/bin/bash
# win32_wine_check.sh - вікно Win32 нового nx (nxhost-nx/hostwin32.nx) під wine на своєму Xvfb
# (жодного вікна на екрані): x11_win.nx у nx.exe малює й показує кадр; x11_probe.nx знімає пікселі
# вікна і шле СПРАВЖНЄ введення через XTEST (wine ігнорує синтетичні SendEvent) - Shift, Ctrl,
# Escape, текст, рух, кліки, колесо; закриття - WM_DELETE_WINDOW. Resize ззовні без менеджера вікон
# wine не приймає - тут не перевіряється. На справжній Windows - tests/nxhost/win32_smoke.nx у CI.
# Запуск: NX_WIN=/шлях/nx.exe bash tests/nxhost/win32_wine_check.sh   (без wine чи Xvfb - пропуск)
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
EXE="${NX_WIN:?NX_WIN}"
command -v Xvfb >/dev/null && command -v wine >/dev/null && command -v xwininfo >/dev/null || { echo "win32: wine, Xvfb чи xwininfo нема - пропущено"; exit 0; }
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
W="$(mktemp -d)"
XPID=""
APID=""
OURPFX=""
cleanup() {
    [ -n "$APID" ] && kill "$APID" 2>/dev/null
    # свій префікс - свій wineserver: зупинити лише його (без клієнтів він і так виходить за ~3 с)
    if [ -n "$OURPFX" ]; then
        ws=$(command -v wineserver || ls /usr/lib/*/wine/wineserver /usr/lib/wine/wineserver 2>/dev/null | head -1)
        [ -n "$ws" ] && "$ws" -k 2>/dev/null
    fi
    if [ -n "$XPID" ]; then kill "$XPID" 2>/dev/null; wait "$XPID" 2>/dev/null; fi
    rm -rf "$W"
}
trap cleanup EXIT
"$NXC" "$HERE/x11_probe.nx" -o "$W/probe" --elf >/dev/null || { echo "win32: зонд не зібрався"; exit 1; }
mkfifo "$W/dfd"
Xvfb -displayfd 3 -screen 0 640x480x24 -nolisten tcp 3>"$W/dfd" >/dev/null 2>&1 &
XPID=$!
n=$(timeout 10 head -1 "$W/dfd")
[ -n "$n" ] && kill -0 "$XPID" 2>/dev/null || { echo "win32: Xvfb не запустився"; exit 1; }
# окремий префікс wine (кеш між запусками): чужий wineserver з іншим DISPLAY не заважає
export WINEPREFIX="${NX_CACHE}/wine-gui" WINEDEBUG=-all DISPLAY=":$n" XAUTHORITY="$W/немає" NX_NO_CACHE=1
mkdir -p "$WINEPREFIX"
OURPFX="$WINEPREFIX"
unset NX_HEADLESS
cd "$HERE"
wine "$EXE" x11_win.nx > "$W/out" 2>"$W/err" &
APID=$!
for _ in $(seq 1 1200); do grep -q "^ready\|Error\|Помилка" "$W/out" 2>/dev/null && break; sleep 0.1; done
wid=$(DISPLAY=":$n" xwininfo -root -tree 2>/dev/null | grep '"Вікно ґ"' | awk '{print $1}')
[ -n "$wid" ] || { echo "win32: вікно не з'явилося"; cat "$W/out"; exit 1; }
wid=$((wid))
fail=0
P() { timeout 10 "$W/probe" "$wid" "$@"; }
waitline() { for _ in $(seq 1 100); do grep -q "^$1" "$W/out" && return 0; sleep 0.1; done; return 1; }
want=$(sed -n 's/^ready //p' "$W/out" | tr -d '\r')   # файл не чіпати (sed -i): wine ще пише в нього
got=$(P hash 160 100)
[ "$want" = "$got" ] || { echo "win32: пікселі вікна ($got) != полотно ($want)"; fail=1; }
P xt key 38 50; P xt key 54 37; P xt key 9; P xt key 38
P xt move 33 44; P xt btn 1 50 60
waitline "mouseup 1 50,60"
clicked=$(P hash 160 100)
P xt btn 4 50 60; P xt btn 3 10 10
waitline "mouseup 3 10,10"
P xt move 400 300          # за межі вікна 160x100
waitline "mouseleave"
# тягнення за межі: вихід - лише після відпускання; далі виходи помічаються, як і раніше
P xt move 20 20; P xt down 1; sleep 0.3; P xt move 300 250; sleep 0.3; P xt move 310 260; sleep 0.3; P xt up 1
waitline "mouseup 1 310,260"
P xt move 30 30; sleep 0.3; P xt move 400 300; sleep 0.5
P close
for _ in $(seq 1 100); do kill -0 "$APID" 2>/dev/null || break; sleep 0.1; done
kill -0 "$APID" 2>/dev/null && { echo "win32: програма не завершилась після close"; fail=1; }
APID=""
sed -i 's/\r$//' "$W/out"
pclick=$(sed -n 's/^mousedown 1 50,60 //p' "$W/out")
[ -n "$pclick" ] && [ "$pclick" = "$clicked" ] || { echo "win32: після кліку вікно ($clicked) != полотно ($pclick)"; fail=1; }
# рух курсора до першої клавіші (поява вікна під курсором) - не порівнюється
sed -e 's/ [0-9]*:[0-9]*$/ H/' -e '/^ready/d' "$W/out" | sed -n '/^key /,$p' > "$W/got"
cat > "$W/want" <<'WANT'
key Shift ctrl=False shift=True
key a ctrl=False shift=True
text A ctrl=False shift=True alt=False
keyup a ctrl=False shift=True
keyup Shift ctrl=False shift=False
key Control ctrl=True shift=False
key c ctrl=True shift=False
keyup c ctrl=True shift=False
keyup Control ctrl=False shift=False
key Escape ctrl=False shift=False
keyup Escape ctrl=False shift=False
key a ctrl=False shift=False
text a ctrl=False shift=False alt=False
keyup a ctrl=False shift=False
mousemove 33,44
mousemove 50,60
mousedown 1 50,60 H
mouseup 1 50,60
wheel dy=-1
mousemove 10,10
mousedown 3 10,10 H
mouseup 3 10,10
mouseleave
mousemove 20,20
mousedown 1 20,20 H
mousemove 300,250
mousemove 310,260
mouseup 1 310,260
mouseleave
mousemove 30,30
mouseleave
close
кінець keyA=False open=False
WANT
diff "$W/want" "$W/got" >/dev/null || { echo "win32: події не ті"; diff "$W/want" "$W/got" | head -20; fail=1; }
[ $fail = 0 ] && echo "win32: вікно, пікселі й події - як очікувано"
exit $fail
