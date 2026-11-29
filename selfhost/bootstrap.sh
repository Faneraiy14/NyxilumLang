#!/bin/sh
# H1 (SELFHOST_ROADMAP): збірка компілятора nxc без .NET - лише насінням.
#   sh selfhost/bootstrap.sh [насіння] [тека-виходу]
# Насіння - готовий nxc (Linux x86-64): шлях до файлу, або, якщо не вказано,
# завантажується з релізу за selfhost/SEED (адреса + sha256, перевіряється).
# Кроки: насіння збирає selfhost/nxc.nx -> стадія 1, вона себе -> стадія 2,
# та -> стадія 3; стадії 2 і 3 мають бути побайтово однакові. Потім стадія 3
# збирає й запускає tests/systems/*.nx (крім тих, що лінкуються з C) і звіряє
# вивід і код виходу з .expected. Потрібні лише sh, coreutils (cmp, sha256sum)
# і curl або wget - ні .NET, ні as/ld, ні Python.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${2:-$(mktemp -d)}"; mkdir -p "$OUT"
PRE="$ROOT/src/NyxilumLang/Native/X64Prelude.nx"
SEED="${1:-}"
if [ -z "$SEED" ]; then
    url=$(sed -n 's/^url: //p' "$ROOT/selfhost/SEED"); sum=$(sed -n 's/^sha256: //p' "$ROOT/selfhost/SEED")
    SEED="$OUT/nxc-seed"
    if command -v curl >/dev/null; then curl -fsSL -o "$SEED" "$url"; else wget -q -O "$SEED" "$url"; fi || { echo "не вдалося завантажити насіння: $url"; exit 1; }
    echo "$sum  $SEED" | sha256sum -c - >/dev/null || { echo "sha256 насіння не збігається з selfhost/SEED"; exit 1; }
    chmod +x "$SEED"
fi
cd "$ROOT/selfhost" || exit 1
"$SEED" nxc.nx -o "$OUT/nxc1" --elf --prelude "$PRE" || { echo "насіння не зібрало nxc.nx"; exit 1; }
"$OUT/nxc1" nxc.nx -o "$OUT/nxc2" --elf --prelude "$PRE" || { echo "стадія 1 не зібрала nxc.nx"; exit 1; }
"$OUT/nxc2" nxc.nx -o "$OUT/nxc3" --elf --prelude "$PRE" || { echo "стадія 2 не зібрала nxc.nx"; exit 1; }
cmp -s "$OUT/nxc2" "$OUT/nxc3" || { echo "❌ стадії 2 і 3 різняться"; exit 1; }
echo "✅ розкрутка: стадія 2 == стадія 3 ($(wc -c < "$OUT/nxc3") байт)"
cmp -s "$SEED" "$OUT/nxc3" && echo "   (і == насінню: компілятор не змінювався з часу насіння)"

cd "$ROOT/tests/systems" || exit 1
pass=0; fail=0
for f in [0-9]*.nx; do
    n="${f%.nx}"
    [ -f "c/$n.c" ] && continue            # лінкується з C - потрібен gcc
    [ -f "$n.expected" ] || continue
    mkdir -p "$OUT/run_$n"
    if ! "$OUT/nxc3" "$f" -o "$OUT/t_$n" --elf --prelude "$PRE" --lib "$ROOT/lib" >/dev/null 2>&1; then
        echo "❌ $n: не скомпілювався"; fail=$((fail + 1)); continue
    fi
    (cd "$OUT/run_$n" && NX_TEST_VAR=значення "$OUT/t_$n" "перший аргумент" two) > "$OUT/t_$n.out" 2>&1; code=$?
    want=$(sed -n 's|^// expect-exit: \([0-9]*\).*|\1|p' "$f"); want=${want:-0}
    if cmp -s "$n.expected" "$OUT/t_$n.out" && [ "$code" = "$want" ]; then pass=$((pass + 1))
    else echo "❌ $n (код $code, очікувався $want)"; fail=$((fail + 1)); fi
done
echo "тести tests/systems стадією 3: пройдено $pass, провалено $fail"
[ "$fail" = 0 ]
