#!/bin/bash
# regex_diff.sh - диференційний тест regex-функцій господаря: C-версія (nxhost/regex.c, nx-next)
# проти nx на мові (nxhost-nx/hostregex.nx -> lib/sys/regex.nx): вивід має бути ПОБАЙТОВО однаковий.
# Випадки: tests/nxhost/regex_fuzz_gen.py (синтаксис, помилки шаблонів, Юнікод/сурогати) + ручні.
#   NX_NEXT_C=/tmp/rx-c/nx-next NX_NEXT_NX=/tmp/rx-out/nx bash tests/nxhost/regex_diff.sh
#   SEEDS="syntax:1:300 ..." (режим:зерно:кількість); кожен випадок - regexTest/Match/FindAll/Replace.
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
: "${NX_NEXT_NX:?шлях до nx на мові}"
# Етап 4: без C nx (nxhost/) його вивід - золото tests/golden/cref/regex (лише для типових SEEDS)
C="${NX_NEXT_C:-$ROOT/nxhost/build/nx-next}"; CREF_TEST=regex; . "$ROOT/tests/nxhost/cref.sh"
SEEDS="${SEEDS:-syntax:1:400 syntax:2:400 errors:11:600 unicode:21:400 unicode:22:400}"
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
: > "$TMP/cases.txt"
for s in $SEEDS; do
    IFS=: read -r mode seed n <<< "$s"
    python3 "$HERE/regex_fuzz_gen.py" "$mode" "$seed" "$n" >> "$TMP/cases.txt" || exit 1
done
# ручні: заміни, іменовані групи, зворотні посилання, lookaround, опції, сурогатні пари
python3 - >> "$TMP/cases.txt" <<'PY'
import sys
sys.path.insert(0, '.')
def enc(s):
    b = s.encode('utf-16-le', 'surrogatepass')
    return ''.join('%04X' % (b[i] | (b[i + 1] << 8)) for i in range(0, len(b), 2))
rows = [
 (r'(?<рік>\d{4})-(\d\d)', 'дата 2026-11 і 2027-01', '${рік}/$2 $$ $& $` $\' $+ $_ ${x} $9 $'),
 (r'(a)|(b)', 'abab', '[$1|$2|$+]'), (r'(?<n>a)\k<n>', 'aaa', '$1'), (r'(\w)\1', 'hello aabb', '<$0>'),
 (r'(?<=a)b', 'abab cb', 'X'), (r'(?<!a)b', 'abab cb', 'X'), (r'a(?=b)', 'abac', 'X'), (r'a(?!b)', 'abac', 'X'),
 (r'(?i)straße', 'STRASSE Straße', 'x'), (r'(?x) a b # c', 'ab', '!'), (r'(?s).+', 'a\nb', '<$0>'), (r'(?m)^\w', 'a\nb', '#'),
 (r'.', '\U0001F600a', '<$0>'), (r'\p{L}+', 'Привіт мир 😀 hello', '[$0]'), (r'^$', '', 'x'), (r'', 'abc', '-'),
 (r'x*', 'abxc', '-'), (r'(?>a+)b', 'aaab', 'X'), (r'a+?', 'aaa', 'X'), (r'(a+)+$', 'aaaaaaaaaaaaaaaaaaaaaaaaaaaa!', 'X'),
 (r'(', 'a', 'x'), (r'[z-a]', 'a', 'x'), (r'\p{Foo}', 'a', 'x'), (r'(?<1a>x)', 'a', 'x'), (r'a{2,1}', 'a', 'x'),
 (r'(?(1)a|b)', 'a', 'x'), (r'\G\d', '12a3', '#'), (r'\bфа\b', 'фа фаф', '#'), (r'[\p{Lu}-[A-Z]]', 'aБA', '#'),
]
for p, s, r in rows:
    print(enc(p) + '\t' + enc(s) + '\t' + enc(r))
PY
python3 "$HERE/regex_diff_gen.py" "$TMP/cases.txt" > "$TMP/diff.nx" || exit 1
if have_c; then "$C" "$TMP/diff.nx" > "$TMP/c.out" 2>&1; echo "C: код $?"; else echo "C: золото"; fi
cref "out-$(printf %s "$SEEDS" | cksum | cut -d' ' -f1)" "$TMP/c.out"
"$NX_NEXT_NX" "$TMP/diff.nx" > "$TMP/nx.out" 2>&1; echo "nx: код $?"
echo "випадків: $(wc -l < "$TMP/cases.txt"), рядків виводу: $(wc -l < "$TMP/c.out")"
if cmp -s "$TMP/c.out" "$TMP/nx.out"; then echo "✅ regex_diff: вивід C і nx побайтово однаковий"; else
    echo "❌ regex_diff: розбіжності"; diff "$TMP/c.out" "$TMP/nx.out" | head -20; exit 1; fi
