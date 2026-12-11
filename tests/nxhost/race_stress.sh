#!/bin/bash
# ============================================================
# race_stress.sh - гонки в паралельності nx (spawn, workerJoin, канали) і в лінивих таблицях lib/sys.
# race_stress.nx сам себе перевіряє; тут він запускається RUNS разів у свіжих процесах (гонка першого
# виклику таблиці буває лише раз за життя процесу), за різних поясів, частина - з NX_GC_STRESS=1.
# Провал - будь-який рядок «ПРОВАЛ», нема «кінець», падіння чи тайм-аут.
# Межа (аудит 11.12): ловить загублені пробудження, пошкодження купи й черг, падіння, витоки потоків. НЕ ловить
# слабкого порядку пам'яті ARM64 (на x86 і в qemu його нема) і подвійної побудови однакових таблиць - для лінивих
# таблиць lib/sys лишається читання коду (атомарні atomicLoad/atomicStore) і на справжньому ARM64 (CI linux-arm64,
# tests/a64/arm_run.sh) - системний 37_threads_stress (перший виклик таблиць із 8 потоків) без -O і з -O; сам
# race_stress.sh у CI йде лише на x86.
#
# Запуск:  NX_NEXT_NX=/шлях/до/nx [RUNS=30] bash tests/nxhost/race_stress.sh
#          (ARM64 у qemu: NX_RUN="qemu-aarch64" NX_NEXT_NX=.../nx-arm64)
# ============================================================
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
N="${NX_NEXT_NX:?NX_NEXT_NX - nx на Nyx}"
RUNS="${RUNS:-30}"
RUN="${NX_RUN:-}"
[ -x "$N" ] || { echo "Не знайдено: $N"; exit 1; }
export NX_NO_CACHE=1 NX_HEADLESS=1
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
cp "$HERE/race_stress.nx" "$W/race_stress.nx"

# маленький JPEG (4:2:0, з маркерами перезапуску) - якщо є Pillow
JPG=""
if python3 -c "import PIL" 2>/dev/null; then
    python3 - "$W/t.jpg" <<'PY'
import sys
from PIL import Image
im = Image.new("RGB", (37, 23))
for y in range(23):
    for x in range(37):
        im.putpixel((x, y), ((x * 7) % 256, (y * 11) % 256, ((x + y) * 5) % 256))
im.save(sys.argv[1], quality=85, subsampling=2)
PY
    JPG="$W/t.jpg"
else
    echo "  (без Pillow - частина з JPEG пропущена)"
fi

pass=0; fail=0
for r in $(seq 1 "$RUNS"); do
    case $((r % 3)) in 0) tz=UTC ;; 1) tz=Europe/Kyiv ;; 2) tz=America/New_York ;; esac
    gc=""
    [ $((r % 10)) -eq 0 ] && gc=1   # GC-стрес - близько хвилини на прогін
    D="$W/r$r"; mkdir -p "$D"
    (cd "$W" && env TZ=$tz ${gc:+NX_GC_STRESS=1} timeout 300 $RUN "$N" race_stress.nx "$D" "$JPG" >"$W/out" 2>&1; echo "[код $?]" >>"$W/out")
    if grep -q "^ПРОВАЛ" "$W/out" || ! grep -q "^кінець$" "$W/out" || ! grep -q "^\[код 0\]$" "$W/out"; then
        fail=$((fail+1)); echo "  ПРОВАЛ прогін $r (TZ=$tz${gc:+, GC-стрес})"; grep -v "^OK" "$W/out" | head -12 | cut -c1-400 | sed 's/^/        /'
    else
        pass=$((pass+1))
    fi
    rm -rf "$D"
done
echo "race_stress: $pass з $RUNS прогонів без гонок"
[ "$fail" -eq 0 ]
