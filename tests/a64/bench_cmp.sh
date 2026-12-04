#!/bin/bash
# bench_cmp.sh NX_BENCH [CC] - швидкість на цій машині: tests/bench/static/bench.nx (зібраний nxc, переданий
# першим аргументом) проти того самого bench.c, зібраного місцевим компілятором (-O2). Кожен - 3 запуски,
# найкращий час; друкує таблицю мс і відношення Nx / C. Лише для інформації - код виходу завжди 0
# (CI jobs linux-arm64, macos-arm64; крок 3.24 - швидкість перекладу ARM64).
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
NB="${1:?бінарник bench.nx}"; CC="${2:-cc}"
W="$(mktemp -d)"
chmod +x "$NB" 2>/dev/null
if ! "$CC" -O2 -o "$W/cb" "$ROOT/tests/bench/static/bench.c" 2>"$W/cc.log"; then
    echo "bench_cmp: $CC не зібрав bench.c"; head -5 "$W/cc.log"; rm -rf "$W"; exit 0
fi
for r in 1 2 3; do "$NB" > "$W/n$r" 2>&1; "$W/cb" > "$W/c$r" 2>&1; done
if ! diff <(grep " = " "$W/n1") <(grep " = " "$W/c1") > /dev/null; then
    echo "bench_cmp: ❌ контрольні суми Nx і C різні"; diff <(grep " = " "$W/n1") <(grep " = " "$W/c1") | head
fi
best() { grep -h "^$2 мс" "$W/$1"[123] | awk '{print $3}' | sort -n | head -1; }
echo "bench_cmp ($(uname -m), $("$CC" --version 2>&1 | head -1)): мс, найкращий з 3"
printf "  %-8s %8s %8s %8s\n" задача Nx C Nx/C
for b in fib sieve mandel fnv sort; do
    n=$(best n "$b"); c=$(best c "$b")
    printf "  %-8s %8s %8s %8s\n" "$b" "$n" "$c" "$(awk -v n="$n" -v c="$c" 'BEGIN { if (c > 0) printf "%.1f", n / c; else print "-" }')"
done
rm -rf "$W"
exit 0
