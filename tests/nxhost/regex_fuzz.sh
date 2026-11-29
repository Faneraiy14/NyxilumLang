#!/bin/bash
# ============================================================
# regex_fuzz.sh — диференційний фазинг (SELFHOST_ROADMAP.md, Q3):
# випадкові шаблони, входи й заміни (regex_fuzz_gen.py) виконуються на
# .NET (regex_fuzz.cs) і на nxhost/regex.c (regex_fuzz.c, з ASan/UBSan, якщо
# компілятор уміє); результати мають збігатися.
#
# Зерна фіксовані: на них розбіжностей нема (перевірено), тож прогін
# детермінований. Не рахуються як розбіжність: тайм-аут .NET (2 с) і
# конструкції, яких nx-next свідомо не має (умовні й балансувальні групи -
# помилка з "nx-next").
#
# Запуск:  bash tests/nxhost/regex_fuzz.sh   (потрібні dotnet і python3)
#   SEEDS="syntax:1:3000 ..." - свої набори режим:зерно:кількість
# ============================================================

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
CC="${CC:-cc}"
SEEDS="${SEEDS:-syntax:1:3000 syntax:2:5000 syntax:3:5000 errors:11:8000 errors:12:8000 unicode:21:8000 unicode:22:8000}"

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

SAN="-fsanitize=address,undefined -fno-sanitize-recover=undefined"
"$CC" -std=c11 -O1 -g $SAN -o "$TMP/regex_fuzz" "$HERE/regex_fuzz.c" "$ROOT/nxhost/regex.c" "$ROOT"/nyxvm/src/*.c -lm 2>/dev/null \
    || "$CC" -std=c11 -O2 -o "$TMP/regex_fuzz" "$HERE/regex_fuzz.c" "$ROOT/nxhost/regex.c" "$ROOT"/nyxvm/src/*.c -lm \
    || { echo "❌ regex_fuzz.c не зібрався"; exit 1; }

total=0; bad=0
for s in $SEEDS; do
    IFS=: read -r mode seed n <<< "$s"
    python3 "$HERE/regex_fuzz_gen.py" "$mode" "$seed" "$n" > "$TMP/cases.txt" || exit 1
    dotnet run "$HERE/regex_fuzz.cs" "$TMP/cases.txt" > "$TMP/cs.out" 2>"$TMP/cs.err" \
        || { echo "❌ dotnet: $(tail -3 "$TMP/cs.err")"; exit 1; }
    ASAN_OPTIONS=detect_leaks=1 "$TMP/regex_fuzz" "$TMP/cases.txt" > "$TMP/c.out" 2>"$TMP/c.err" \
        || { echo "❌ regex_fuzz впав ($mode $seed): $(head -c 600 "$TMP/c.err")"; exit 1; }
    r=$(python3 - "$TMP/cases.txt" "$TMP/cs.out" "$TMP/c.out" <<'PY'
import sys
cases = open(sys.argv[1]).read().split('\n')
a = open(sys.argv[2]).read().split('\n')
b = open(sys.argv[3]).read().split('\n')
def dec(h):
    return bytes.fromhex(''.join(h[i + 2:i + 4] + h[i:i + 2] for i in range(0, len(h), 4))).decode('utf-16-le', 'surrogatepass')
bad = 0
for i, (x, y) in enumerate(zip(a, b)):
    if x == y or 'TIMEOUT' in x or 'nx-next' in y:
        continue
    bad += 1
    if bad <= 5:
        f = cases[i].split('\t')
        print('   ', repr(dec(f[0])), repr(dec(f[1])), repr(dec(f[2])), file=sys.stderr)
        print('     .NET:    ', x[:200], file=sys.stderr)
        print('     nx-next: ', y[:200], file=sys.stderr)
if len(a) != len(b):
    bad += 1
    print('    різна кількість рядків', len(a), len(b), file=sys.stderr)
print(bad)
PY
)
    total=$((total+n))
    if [ "$r" = 0 ]; then echo "✅ $mode $seed: $n випадків"; else echo "❌ $mode $seed: розбіжностей $r"; bad=$((bad+r)); fi
done
echo "regex-фазинг: випадків $total, розбіжностей $bad"
[ $bad -eq 0 ]
