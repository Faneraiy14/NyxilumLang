#!/bin/bash
# pty_check.sh - ptyStart/ptyRead/ptyWrite/ptyResize/ptyIsRunning/ptyExitCode/ptyKill нового nx на
# Linux (nxhost-nx/hostpty.nx). Еталон - вивід C#-nx (звірено 02.12.2026).
# Запуск: NX_NEXT_NX=/шлях/nx bash tests/nxhost/pty_check.sh   (без /dev/ptmx - пропуск)
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
NB="${NX_NEXT_NX:?NX_NEXT_NX}"
[ -c /dev/ptmx ] || { echo "pty: /dev/ptmx нема - пропущено"; exit 0; }
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
cd "$HERE"
timeout 60 "$NB" pty_check.nx > "$W/out" 2>&1
cat > "$W/want" <<'WANT'
7 50\r
TTY\r
xterm-256color значення ґ\r
/tmp\r
ґESC[1mBESC[0m\r

running True code null
привіт\r
got:привіт\r

running False code 7
killed code 129
ctrl-c code 130
помилка: рядок 43: Не вдалося запустити '/немає/такої' (помилка 2)
помилка: рядок 46: ptyStart: теки '/немає' нема
помилка: рядок 47: ptyStart: порожня команда
WANT
if diff "$W/want" "$W/out" > /dev/null; then echo "pty: псевдотермінал - як у C#"; exit 0; fi
echo "pty: не те"; diff "$W/want" "$W/out" | head -20; exit 1
