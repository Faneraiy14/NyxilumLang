#!/bin/bash
# Фазинг nyxvm libFuzzer'ом (SELFHOST_ROADMAP Q3). Потрібен clang.
#   bash tests/fuzz/run_fuzz.sh [секунд на ціль, типово 60]
# Цілі: fuzz_nxb (байти .nxb -> завантаження й виконання) і fuzz_source
# (текст .nx -> вшитий компілятор -> виконання). Насіння - tests/*.nx і їхні
# .nxb. Знахідки (crash-*, timeout-*, oom-*) лишаються в робочій теці й
# друкуються; код виходу 1.
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SECS="${1:-60}"
W="${FUZZ_WORK:-$(mktemp -d)}"
mkdir -p "$W"
NX="${NX_EXE:-$ROOT/src/NyxilumLang/bin/Release/net10.0/Nx}"
CFLAGS="-g -O1 -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined -I$ROOT/nyxvm/include"
set -e
for t in fuzz_nxb fuzz_source; do
    clang $CFLAGS -o "$W/$t" "$ROOT"/nyxvm/src/*.c "$ROOT/tests/fuzz/$t.c" -lm
done
mkdir -p "$W/seed_nx" "$W/seed_nxb" "$W/corp_nx" "$W/corp_nxb"
cp "$ROOT"/tests/*.nx "$W/seed_nx/"
cp "$ROOT"/tests/fuzz/regress/nxb-* "$W/seed_nxb/" 2>/dev/null   # колишні знахідки - щоразу
if [ -x "$NX" ] || [ -x "$NX.exe" ]; then
    for f in $(grep -v '^#' "$ROOT/tests/nyxvm/tests.txt" | tr -d '\r'); do
        [ -n "$f" ] || continue
        NX_NO_CACHE=1 "$NX" build --bytecode "$ROOT/tests/$f" -o "$W/seed_nxb/$(basename "$f").nxb" >/dev/null 2>&1 || true
    done
fi
set +e
bad=0
cd "$W"
for t in fuzz_nxb fuzz_source; do
    case $t in fuzz_nxb) c=corp_nxb s=seed_nxb;; *) c=corp_nx s=seed_nx;; esac
    echo "== $t ($SECS с)"
    ASAN_OPTIONS=detect_leaks=1:quarantine_size_mb=64 ./$t -max_total_time="$SECS" -timeout=20 -rss_limit_mb=2048 -close_fd_mask=1 -print_final_stats=1 "$c" "$s" 2>&1 | grep -E "^#[0-9]+ +DONE|stat::number_of_executed_units|ERROR|SUMMARY|Test unit written|==[0-9]+==" | head -20
    [ "${PIPESTATUS[0]}" = 0 ] || bad=1
done
ls crash-* timeout-* oom-* leak-* 2>/dev/null && bad=1
echo "робоча тека: $W"
exit $bad
