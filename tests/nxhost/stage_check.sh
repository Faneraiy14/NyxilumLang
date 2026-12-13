#!/bin/bash
# stage_check.sh - сцена Nx IDE (NX_STAGE_DIR), surfaceDrawFrame і буфер обміну нового nx
# (nxhost-nx/hoststage.nx, hostclip.nx). stage_prog.nx пише кадр у <тека>/frame.raw і читає події,
# дописані в <тека>/input.txt (зокрема CRLF, незавершений рядок, сміття); stage_ide.nx вписує кадр
# у прямокутник. Еталон - вивід і кадр C#-nx (звірено 02.12.2026). Буфер обміну - без утиліт
# (PATH без xclip/wl-copy, без DISPLAY) - внутрішній буфер процесу, справжній буфер не чіпається.
# Непрочитаний рух миші зливається з наступним (Surface.Post у C#): move 3 4 стає 0.7 0.1.
# Запуск: NX_NEXT_NX=/шлях/nx bash tests/nxhost/stage_check.sh
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
NB="${NX_NEXT_NX:?NX_NEXT_NX}"
W="$(mktemp -d)"
APID=""
cleanup() { [ -n "$APID" ] && kill "$APID" 2>/dev/null; rm -rf "$W"; }
trap cleanup EXIT
cd "$HERE"
D="$W/сцена"
mkdir -p "$D"
printf 'key old\n' > "$D/input.txt"          # записане до старту - не подія програми
env -u NX_HEADLESS NX_STAGE_DIR="$D" "$NB" stage_prog.nx > "$W/out" 2>&1 &
APID=$!
for _ in $(seq 1 100); do [ -f "$D/frame.raw" ] && break; sleep 0.1; done
sleep 0.3
printf 'key a\ntext ґ\nkeyup a\nmove 3 4\r\ndown 7 8 1\nbad\nup 7.5 -2 1\nmove 0.7 0.1\nmove 9' >> "$D/input.txt"
sleep 0.5
printf ' 9\n' >> "$D/input.txt"
for _ in $(seq 1 100); do kill -0 "$APID" 2>/dev/null || break; sleep 0.1; done
APID=""
fail=0
cat > "$W/want" <<'WANT'
key a False
text ґ ctrl=False
keyup a False
mousemove 0.7,0.1 0
mousedown 1 7,8
mouseup 1 7.5,-2
mousemove 9,9 9
mouseDown=False keyA=False
WANT
diff "$W/want" "$W/out" > /dev/null || { echo "stage: події не ті"; diff "$W/want" "$W/out" | head; fail=1; }
sum=$(md5sum < "$D/frame.raw" | cut -d' ' -f1)
[ "$sum" = 95f042b6a84c88471cb86fd8fa55c5a6 ] || { echo "stage: frame.raw не такий, як у C# ($sum)"; fail=1; }
[ -e "$D/frame.tmp" ] && { echo "stage: лишився frame.tmp"; fail=1; }
env -u WAYLAND_DISPLAY -u DISPLAY NX_HEADLESS=1 PATH=/nonexist /usr/bin/timeout 30 "$NB" stage_ide.nx "$D/frame.raw" stage_prog.nx > "$W/ide" 2>&1
cat > "$W/want2" <<'WANT'
[40, 30]
[40, 30]


[40, 30]
hash -668118465
порожній шлях: рядок 17: The value cannot be an empty string. (Parameter 'path')
кадр 17
кадр 34
кадр 51
[Привіт ґ
рядок 2]
[42]
WANT
diff "$W/want2" "$W/ide" > /dev/null || { echo "stage: surfaceDrawFrame/буфер обміну не ті"; diff "$W/want2" "$W/ide" | head; fail=1; }
[ $fail = 0 ] && echo "stage: сцена IDE, surfaceDrawFrame і буфер обміну - як у C#"
exit $fail
