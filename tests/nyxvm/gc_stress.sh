#!/bin/bash
# ============================================================
# gc_stress.sh — Фаза E3 (EMBED_ROADMAP.md): збирач nyxvm під безперервними
# виділеннями. Короткий прогін (ITER_SHORT кроків) звіряється з C#-VM
# побайтово (наживо, якщо C#-nx є; інакше золото tests/golden/gc_stress/ - для
# типового ITER_SHORT); довгий (ITER_LONG) — лише nyxvm. .nxb робить nxc
# (tests/common.sh; H8: .NET не потрібен). Критерії:
#   1) пам'ять стала: купа після кожного циклу (NX_GC_TRACE) у другій
#      половині прогону в середньому не більша, ніж у першій (+10%), і
#      пік довгого прогону <= 2 x пік короткого. Саме тренд, а не разовий
#      пік: максимум за годину майже завжди більший, ніж за 30 секунд
#      (проба 29.11.2026: пік 1.53x при спадній купі - бо паралельне
#      навантаження на машині зменшує роботу кроку, обмеженого часом);
#   2) жодного циклу, доробленого без бюджету (fallbacks = 0);
#   3) кроків, довших за бюджет, <= 1% (решта — шум ОС: переривання,
#      витіснення; жорсткої гарантії на звичайній ОС не дасть жоден збирач).
# Змінні: NX_EXE, NYXVM (як у run_nyxvm.sh), ITER_SHORT, ITER_LONG,
#         NX_GC_BUDGET_US (бюджет кроку, типово 1000).
# GC_LOAD=N — прогін під штучним навантаженням CPU: N процесів крутять
# порожній цикл (як програма-господар, що завжди зайнята). Бюджет часу тоді не встигає -
# пам'ять тримає допомога збирачу (борг роботи за виділення, gc.c). Пауза
# за годинником під навантаженням включає витіснення ОС, тож критерій 3)
# не перевіряється - лише 1) і 2).
# Години: ITER_LONG=1000000000 bash tests/nyxvm/gc_stress.sh
# ============================================================
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
. "$ROOT/tests/common.sh"
SHORT=${ITER_SHORT:-200000}
LONG=${ITER_LONG:-5000000}
export NX_GC_BUDGET_US=${NX_GC_BUDGET_US:-1000}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
if [ -z "$NYXVM" ]; then
    NYXVM="$TMP/nyxvm"
    "${CC:-cc}" -std=c11 -O2 -o "$NYXVM" "$ROOT"/nyxvm/src/*.c "$ROOT"/nyxvm/tools/nyxvm_main.c -lm || exit 1
fi

build() {   # $1 - кроків, $2 - вихідний .nxb
    sed "s/^var ITERATIONS = .*/var ITERATIONS = $1/" "$HERE/gc_stress.nx" > "$TMP/s.nx"
    nxb "$TMP/s.nx" "$2" >/dev/null || exit 1
}
stat() { grep -o "$1 [0-9.]*" "$2" | head -1 | awk '{print $NF}'; }

build "$SHORT" "$TMP/short.nxb"
build "$LONG" "$TMP/long.nxb"

ref=$(golden "gc_stress/short_$SHORT" "$NX" "$TMP/short.nxb")
got=$(NX_GC_STATS=1 "$NYXVM" "$TMP/short.nxb" 2>"$TMP/short.gc" </dev/null; echo "[код $?]")
echo "короткий ($SHORT): $(cat "$TMP/short.gc")"
fail=0
[ "$ref" == "$got" ] || { echo "❌ вивід nyxvm != C#-VM: '$got' / '$ref'"; fail=1; }

load_pids=""
if [ "${GC_LOAD:-0}" -gt 0 ]; then
    for _ in $(seq "$GC_LOAD"); do (while :; do :; done) & load_pids="$load_pids $!"; done
    trap 'kill $load_pids 2>/dev/null; rm -rf "$TMP"' EXIT
    echo "навантаження: $GC_LOAD процесів, бюджет кроку $NX_GC_BUDGET_US мкс"
fi
start=$(date +%s)
NX_GC_TRACE=1 NX_GC_STATS=1 "$NYXVM" "$TMP/long.nxb" >"$TMP/long.out" 2>"$TMP/long.trace" || { echo "❌ довгий прогін упав"; cat "$TMP/long.out"; fail=1; }
[ -n "$load_pids" ] && { kill $load_pids 2>/dev/null; wait $load_pids 2>/dev/null; }
grep -v "^\[gc-cycle\]" "$TMP/long.trace" > "$TMP/long.gc"
echo "довгий ($LONG, $(( $(date +%s) - start )) с): $(cat "$TMP/long.gc")"
# тренд: середня купа після циклу в першій і другій половині (без першої десятої)
trend=$(grep "^\[gc-cycle\]" "$TMP/long.trace" | awk '{ v[NR] = $3 } END {
    s = int(NR / 10); h = int((NR - s) / 2); a = 0; b = 0
    for (i = s + 1; i <= s + h; i++) a += v[i]
    for (i = s + h + 1; i <= s + 2 * h; i++) b += v[i]
    if (h == 0) { print "0 0 0"; exit }
    printf "%d %d %d\n", a / h, b / h, NR }')
read t1 t2 tc <<< "$trend"
echo "тренд купи після циклу ($tc циклів): перша половина $t1 Б, друга $t2 Б"

p1=$(stat "пік" "$TMP/short.gc"); p2=$(stat "пік" "$TMP/long.gc")
fb=$(stat "без бюджету" "$TMP/long.gc"); st=$(stat "кроків" "$TMP/long.gc")
ob=$(grep -o "за бюджет: [0-9]*" "$TMP/long.gc" | awk '{print $NF}')
awk -v a="$t1" -v b="$t2" 'BEGIN { exit !(b <= a * 1.1) }' || { echo "❌ пам'ять росте: купа після циклу $t1 -> $t2 Б"; fail=1; }
awk -v a="$p1" -v b="$p2" 'BEGIN { exit !(b <= a * 2) }' || { echo "❌ пік купи завеликий: $p1 -> $p2"; fail=1; }
[ "$fb" == "0" ] || { echo "❌ циклів без бюджету: $fb"; fail=1; }
if [ "${GC_LOAD:-0}" -eq 0 ]; then
    awk -v o="$ob" -v s="$st" 'BEGIN { exit !(o * 100 <= s) }' || { echo "❌ кроків понад бюджет: $ob з $st"; fail=1; }
fi
[ $fail -eq 0 ] && echo "✅ пам'ять стала (купа після циклу $t1 -> $t2 Б, пік $p1 -> $p2 Б), без бюджету 0, понад бюджет $ob з $st кроків"
exit $fail
