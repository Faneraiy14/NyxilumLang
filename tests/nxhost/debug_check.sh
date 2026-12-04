#!/bin/bash
# debug_check.sh - налагоджувач нового nx (NX_DEBUG=1, nyxvm-nx/debug.nx): рукостискання, кроки
# s/n/o/c (корутина - без зупинок), точки зупинки (b, зокрема з хибними частинами), q, кінець вводу, розрізана сурогатна пара; події \x01NXDBG у stderr
# мають збігатися з C#-nx байт у байт (еталон - debug_expected.txt, знято з C#-nx 02.12.2026).
# Запуск: NX_NEXT_NX=/шлях/nx bash tests/nxhost/debug_check.sh
#         NX_DEBUG_WRITE=1 NX_NEXT_NX=/шлях/C#-Nx ... - переписати еталон
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
NB="${NX_NEXT_NX:?NX_NEXT_NX}"
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
cd "$HERE"
s16=$(printf 's\n%.0s' $(seq 1 16))
n13=$(printf 'n\n%.0s' $(seq 1 13))
k=0
for cmds in "b 24
${s16}c" "b 25, 11
c
n
o
c
c
c" "s
${n13}q" "
c" "b x, 12 ,+25,-1
c
c
c
c" "b 28, 39
c
$(printf 's\n%.0s' $(seq 1 10))c
c"; do
    k=$((k + 1))
    echo "== сценарій $k" >> "$W/out"
    printf '%s\n' "$cmds" | NX_DEBUG=1 timeout 60 "$NB" debug_prog.nx 2> "$W/err" > "$W/o"
    echo "код $?" >> "$W/o"
    tr -d '\r' < "$W/o" >> "$W/out"
    tr -d '\r' < "$W/err" | tr '\001' '#' >> "$W/out"
done
if [ -n "$NX_DEBUG_WRITE" ]; then cp "$W/out" debug_expected.txt; echo "еталон записано"; exit 0; fi
if cmp -s "$W/out" debug_expected.txt; then echo "debug: налагоджувач - як у C# (6 сценаріїв)"; exit 0; fi
echo "debug: не те"; diff debug_expected.txt "$W/out" | head -10 | cut -c1-300; exit 1
