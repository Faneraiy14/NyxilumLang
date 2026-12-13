#!/bin/bash
# x11_check.sh - вікно X11 нового nx (nxhost-nx/hostx11.nx) на справжньому X-сервері (Xvfb, свій
# дисплей, без жодного вікна на екрані): x11_win.nx малює й показує кадр, x11_probe.nx (окремий
# клієнт) знімає пікселі вікна і шле події - клавіші (Ctrl, Shift), рух, клік, колесо, resize,
# WM_DELETE_WINDOW. Пікселі вікна мусять дорівнювати полотну, події - еталону нижче (такий самий
# вивід дає C#-nx, звірено 02.12.2026).
# Запуск: NX_NEXT_NX=/шлях/nx bash tests/nxhost/x11_check.sh   (без Xvfb - пропуск)
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
NB="${NX_NEXT_NX:?NX_NEXT_NX}"
command -v Xvfb >/dev/null || { echo "x11: Xvfb нема - пропущено"; exit 0; }
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
W="$(mktemp -d)"
XPID=""
APID=""
cleanup() {
    [ -n "$APID" ] && kill "$APID" 2>/dev/null
    if [ -n "$XPID" ]; then kill "$XPID" 2>/dev/null; wait "$XPID" 2>/dev/null; fi
    rm -rf "$W"
}
trap cleanup EXIT
"$NXC" "$HERE/x11_probe.nx" -o "$W/probe" --elf >/dev/null || { echo "x11: зонд не зібрався"; exit 1; }
# вільний дисплей вибирає сам Xvfb (-displayfd): дві копії тесту не зіткнуться на одному номері
mkfifo "$W/dfd"
Xvfb -displayfd 3 -screen 0 640x480x24 -nolisten tcp 3>"$W/dfd" >/dev/null 2>&1 &
XPID=$!
n=$(timeout 10 head -1 "$W/dfd")
[ -n "$n" ] && kill -0 "$XPID" 2>/dev/null || { echo "x11: Xvfb не запустився"; exit 1; }
export DISPLAY=":$n" XAUTHORITY="$W/немає" NX_NO_CACHE=1
unset NX_HEADLESS
cd "$HERE"
"$NB" x11_win.nx > "$W/out" 2>&1 &
APID=$!
for _ in $(seq 1 100); do grep -q "^ready\|Error" "$W/out" 2>/dev/null && break; sleep 0.1; done
fail=0
wid=0
for _ in $(seq 1 50); do wid=$(timeout 10 "$W/probe" find); [ "$wid" != 0 ] && [ -n "$wid" ] && break; sleep 0.1; done
[ "$wid" != 0 ] && [ -n "$wid" ] || { echo "x11: вікно не з'явилося"; cat "$W/out"; exit 1; }
P() { timeout 10 "$W/probe" "$wid" "$@"; }
# чекати, поки програма надрукує рядок із префіксом $1 (до 10 с)
waitline() { for _ in $(seq 1 100); do grep -q "^$1" "$W/out" && return 0; sleep 0.1; done; return 1; }
want=$(sed -n 's/^ready //p' "$W/out")
got=$(P hash 160 100)
[ "$want" = "$got" ] || { echo "x11: пікселі вікна ($got) != полотно ($want)"; fail=1; }
P key 38 0; P key 38 4; P key 54 4; P key 9 0; P key 38 1
P move 33 44; P btn 1 50 60
waitline "mouseup 1 50,60"
clicked=$(P hash 160 100)
P btn 4 50 60
P resize 200 120
waitline "resize 200x120"
resized=$(P hash 200 120)
P close
for _ in $(seq 1 100); do kill -0 "$APID" 2>/dev/null || break; sleep 0.1; done
kill -0 "$APID" 2>/dev/null && { echo "x11: програма не завершилась після close"; fail=1; }
APID=""
# хеші, які надрукувала сама програма після кліку й resize, - мусять дорівнювати знятим з вікна
pclick=$(sed -n 's/^mousedown 1 50,60 //p' "$W/out")
presize=$(sed -n 's/^resize 200x120 //p' "$W/out")
sed -i -e 's/ [0-9]*:[0-9]*$/ H/' "$W/out"
cat > "$W/want" <<'WANT'
ready H
key a ctrl=False shift=False
text a ctrl=False shift=False alt=False
keyup a ctrl=False shift=False
key a ctrl=True shift=False
keyup a ctrl=True shift=False
key c ctrl=True shift=False
keyup c ctrl=True shift=False
key Escape ctrl=False shift=False
keyup Escape ctrl=False shift=False
key a ctrl=False shift=True
text A ctrl=False shift=True alt=False
keyup a ctrl=False shift=True
mousemove 33,44
mousedown 1 50,60 H
mouseup 1 50,60
wheel dy=-1
resize 200x120 H
close
кінець keyA=False open=False
WANT
if ! diff "$W/want" "$W/out" >/dev/null; then echo "x11: події не як в еталоні:"; diff "$W/want" "$W/out" | head -20; fail=1; fi
[ -n "$clicked" ] && [ "$clicked" = "$pclick" ] && [ "$clicked" != "$got" ] || { echo "x11: після кліку вікно ($clicked) != полотно ($pclick)"; fail=1; }
[ -n "$resized" ] && [ "$resized" = "$presize" ] || { echo "x11: після resize вікно ($resized) != полотно ($presize)"; fail=1; }
[ $fail = 0 ] && echo "x11: вікно, пікселі й події - як очікувано"
exit $fail
