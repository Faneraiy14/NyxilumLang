#!/bin/bash
# Q1 (SELFHOST_ROADMAP): базовий замір швидкості. Кожен tests/bench/q1/*.nx
# збирається C#-компілятором у .nxb і виконується C#-VM і nyxvm (той самий
# .nxb, тож компіляція не входить), плюс нативно (nx compile-native), якщо
# програма компілюється. Час - найкращий з REPEAT запусків (стінний годинник).
# Вивід трьох шляхів звіряється; таблиця - у stdout.
#   NYXVM=шлях/nyxvm bash tests/bench/q1/run_bench.sh > tests/bench/q1/baseline.txt
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
NX="${NX_EXE:-$ROOT/src/NyxilumLang/bin/Release/net10.0/Nx}"
VM="${NYXVM:?вкажіть NYXVM=шлях до nyxvm}"
REPEAT="${REPEAT:-5}"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
export NX_NO_CACHE=1

best() {   # best "команда..." -> секунди (найкращий з REPEAT), вивід у $W/out
    local b="" t s e
    for ((k = 0; k < REPEAT; k++)); do
        s=$(date +%s%N); "$@" > "$W/out" 2>&1; e=$(date +%s%N)
        t=$(( (e - s) / 1000000 ))
        [ -z "$b" ] || [ "$t" -lt "$b" ] && b=$t
    done
    printf "%d.%03d" $((b / 1000)) $((b % 1000))
}

echo "# Q1 базова лінія: $(date +%F), коміт $(git -C "$ROOT" rev-parse --short HEAD)"
echo "# $(grep -m1 'model name' /proc/cpuinfo | sed 's/.*: //'), $(nproc) потоків; $(uname -sr)"
echo "# $("$NX" --version 2>/dev/null | head -1); nyxvm: ${NYXVM_DESC:-$(basename "$VM")}; найкращий з $REPEAT, секунди"
printf "%-20s %9s %9s %16s  %s\n" "бенчмарк" "C#-VM" "nyxvm" "нативно" "C#/nyxvm"
for f in "$ROOT"/tests/bench/q1/*.nx; do
    n=$(basename "$f" .nx)
    "$NX" build --bytecode "$f" -o "$W/$n.nxb" > /dev/null 2>&1
    tc=$(best "$NX" "$W/$n.nxb"); cp "$W/out" "$W/$n.c"
    tv=$(best "$VM" "$W/$n.nxb"); cp "$W/out" "$W/$n.v"
    cmp -s "$W/$n.c" "$W/$n.v" || tv="РІЗНЕ"
    tn="-"
    if "$NX" compile-native "$f" -o "$W/$n.bin" > /dev/null 2>&1; then
        tn=$(best "$W/$n.bin"); cmp -s "$W/$n.c" "$W/out" || tn="РІЗНЕ"
    fi
    ratio=$(awk -v a="$tc" -v b="$tv" 'BEGIN { if (b + 0 > 0) printf "%.2f", a / b; else print "-" }')
    printf "%-12s %9s %9s %9s  %s\n" "$n" "$tc" "$tv" "$tn" "$ratio"
done
