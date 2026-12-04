#!/bin/bash
# Перевірка гарячого перезавантаження (EMBED_ROADMAP.md, Фаза E7, «Готово,
# коли: зміна скрипта під час роботи прикладу видна за секунду»).
# Куб працює ~5 с; через 2.5 с скрипт перезбирається з іншим кольором фону;
# за секунду програма має його підхопити, а останній кадр - мати новий фон.
#   CUBE=build/cube [XVFB=1] bash reload_check.sh   (XVFB=1 - без дисплея)
# .nxb робить nxc (tests/common.sh, H8); не на Linux - C#-nx (NX=шлях/до/nx).
set -u
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$HERE" || exit 1
ROOT="$(cd ../.. && pwd)"; . "$ROOT/tests/common.sh"
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
cp кубик.nx "$W/кубик.nx"
NX_PATH=api nxb "$W/кубик.nx" "$W/cube.nxb" >/dev/null || { echo "❌ не зібрався"; exit 1; }
run=()
[ "${XVFB:-}" = 1 ] && run=(xvfb-run -a -s "-screen 0 800x600x24")
"${run[@]}" "$CUBE" --frames 300 --ppm "$W/last.ppm" "$W/cube.nxb" > "$W/out.txt" 2> "$W/err.txt" &
pid=$!
sleep 2.5   # xvfb-run і старт куба бувають довші за 1.5 с (тоді куб одразу бере новий скрипт)
# новий колір фону: rgb(16, 24, 32) -> rgb(200, 40, 40)
sed -i 's/var фон = rgb(16, 24, 32)/var фон = rgb(200, 40, 40)/' "$W/кубик.nx"
NX_PATH=api nxb "$W/кубик.nx" "$W/cube.nxb" >/dev/null
t0=$(date +%s.%N)
ok=""
for _ in $(seq 20); do
    grep -q "скрипт перезавантажено" "$W/out.txt" && { ok=1; break; }
    sleep 0.05
done
t1=$(date +%s.%N)
wait $pid; code=$?
dt=$(awk "BEGIN { printf \"%.2f\", $t1 - $t0 }")
# перший піксель останнього кадру (P6: 3 рядки заголовка, далі RGB)
px=$(tail -c +$(( $(head -3 "$W/last.ppm" | wc -c) + 1 )) "$W/last.ppm" | head -c 3 | od -An -tu1 | tr -s ' ' | sed 's/^ //')
cat "$W/out.txt"
if [ -n "$ok" ] && [ "$code" = 0 ] && [ "$px" = "200 40 40" ]; then
    echo "✅ гаряче перезавантаження: підхоплено за ${dt} с, фон останнього кадру $px"
else
    echo "❌ гаряче перезавантаження: підхоплено=${ok:-ні} (${dt} с), код $code, фон '$px'"
    cat "$W/err.txt"
    exit 1
fi
