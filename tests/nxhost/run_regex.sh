#!/bin/bash
# ============================================================
# run_regex.sh — Фаза H3 (SELFHOST_ROADMAP.md): регулярні вирази nx-next
# (nxhost/regex.c) проти C#-реалізації (RegexModule.cs, тобто .NET Regex).
#
#  1. regex.c збирається з -Wall -Wextra -Wpedantic -Werror.
#  2. tests/nxhost/regex_test.nx: вивід C#-VM (nx) і тестового драйвера
#     (nyxvm + regex.c) має збігатися ПОБАЙТОВО (stdout+stderr і код
#     виходу) - і з .nx (вшитий компілятор), і з .nxb від nxc. Еталон - C# наживо, якщо
#     C#-nx є, інакше золото tests/golden/regex/ (H8; tests/common.sh: golden).
#  3. regex_limit_test.nx (ліміт кроків від катастрофічного бектрекінгу -
#     лише nx-next) порівнюється з regex_limit_test.expected.
#
# Запуск:  bash tests/nxhost/run_regex.sh
#   NX_EXE     — шлях до C#-nx (типово Release-збірка net10.0, якщо є)
#   CC         — компілятор C (типово cc)
#   SANITIZE=1 — драйвер з -fsanitize=address,undefined (GCC/Clang)
# ============================================================

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
. "$ROOT/tests/common.sh"
CC="${CC:-cc}"

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

FLAGS="-std=c11 -O2"
SAN=""
if [ "${SANITIZE:-}" = 1 ]; then
    FLAGS="-std=c11 -O1 -g -fno-omit-frame-pointer"
    SAN="-fsanitize=address,undefined -fno-sanitize-recover=undefined"
fi

"$CC" $FLAGS $SAN -Wall -Wextra -Wpedantic -Werror -c "$ROOT/nxhost/regex.c" -o "$TMP/regex.o" \
    || { echo "❌ nxhost/regex.c не зібрався без попереджень"; exit 1; }
"$CC" $FLAGS $SAN -Wall -Wextra -Wpedantic -Werror -c "$HERE/regex_driver.c" -o "$TMP/regex_driver.o" \
    || { echo "❌ regex_driver.c не зібрався"; exit 1; }
"$CC" $FLAGS $SAN -o "$TMP/regex_driver" "$TMP/regex.o" "$TMP/regex_driver.o" "$ROOT"/nyxvm/src/*.c -lm \
    || { echo "❌ драйвер не злінкувався"; exit 1; }
DRV="$TMP/regex_driver"
echo "✅ regex.c зібрано ($CC, -Werror${SAN:+, санітайзери})"

export NX_HEADLESS=1 NX_NO_CACHE=1
T=${NX_TIMEOUT:-60}
fail=0

run_drv() { (cd "$HERE" && timeout $T "$DRV" "$1" 2>&1 </dev/null; echo "[код $?]"); }

if out_cs=$(cd "$HERE" && golden regex/regex_test timeout $T "$NX" regex_test.nx); then
    for src in regex_test.nx regex_test.nxb; do
        if [ "$src" = regex_test.nxb ]; then
            if ! (cd "$HERE" && nxb regex_test.nx "$TMP/regex_test.nxb" >"$TMP/build.log" 2>&1); then
                echo "❌ regex_test.nx не скомпілювався в .nxb: $(head -c 300 "$TMP/build.log")"
                fail=$((fail+1)); continue
            fi
            out=$(run_drv "$TMP/regex_test.nxb")
        else
            out=$(run_drv regex_test.nx)
        fi
        if [ "$out_cs" == "$out" ]; then
            echo "✅ $src: nx-next = C# ($(echo "$out" | wc -l) рядків)"
        else
            echo "❌ $src: вивід різний (< C#, > nx-next):"
            diff <(echo "$out_cs") <(echo "$out") | head -20
            fail=$((fail+1))
        fi
    done
else
    echo "❌ $out_cs"; fail=$((fail+1))
fi

out=$(run_drv regex_limit_test.nx)
exp=$(cat "$HERE/regex_limit_test.expected"; echo "[код 0]")
if [ "$out" == "$exp" ]; then
    echo "✅ regex_limit_test.nx: ліміт кроків"
else
    echo "❌ regex_limit_test.nx: вивід різний (< очікувано, > nx-next):"
    diff <(echo "$exp") <(echo "$out") | head -20
    fail=$((fail+1))
fi

[ $fail -eq 0 ] || { echo "regex: провалено $fail"; exit 1; }
echo "regex: усе гаразд"
