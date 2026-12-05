#!/bin/bash
# ============================================================
# regex_cross.sh - перехресна перевірка sys/regex (системний режим, lib/sys/regex.nx, H4.2).
#
#  1. Таблиці Юнікоду в regex.nx = таблиці nxhost/regex.c (а ті - зняті з .NET).
#  2. Проти C#-nx (regexTest/regexMatch/regexFindAll/regexReplace динамічної мови, тобто .NET Regex):
#     - усі виклики з tests/nxhost/regex_test.nx (його копія з журналом аргументів, без args());
#     - випадкові шаблони tests/nxhost/regex_fuzz_gen.py (усі три режими);
#     вивід (bool, перший збіг, усі збіги, заміна або текст помилки) має збігатися побайтово.
#     Не рахуються (як у regex_fuzz.sh): конструкції, яких nx-next свідомо не має (помилка з
#     "nx-next"), випадки з самотніми сурогатами (у UTF-8 їх не записати) і випадки, де сам
#     .NET упав з OutOfMemoryException (купа C# обмежена 1,5 ГБ - див. нижче).
#  3. Проти nxhost/regex.c (tests/nxhost/regex_fuzz.c, потрібен cc): позиції всіх збігів і груп,
#     заміна, тексти помилок - на тих самих випадках у UTF-16 (з самотніми сурогатами) і на
#     вичерпних випадках таблиць (кожен блок \p{Is..}, кожна категорія на всьому BMP, кожен клас (?i)).
#  4. Ліміт кроків (катастрофічний бектрекінг) - як tests/nxhost/regex_limit_test.nx.
#
# Запуск:  bash tests/systems/regex_cross.sh        (потрібні python3, cc)
#   H8: драйвери збирає nxc (tests/common.sh); C#-сторона п.2 - наживо, якщо C#-nx є (NX=...),
#   інакше золото tests/golden/regex_cross/ (для типових SEEDS; NX_GOLDEN_WRITE=1 - перезаписати).
#          bash tests/systems/regex_cross.sh --gen  - перегенерувати таблиці в lib/sys/regex.nx
#   SEEDS="syntax:1:3000 ..." - свої набори режим:зерно:кількість
# ============================================================
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
. "$ROOT/tests/common.sh"
CC="${CC:-cc}"
SEEDS="${SEEDS:-syntax:1:3000 syntax:2:5000 syntax:3:5000 errors:11:8000 errors:12:8000 unicode:21:8000 unicode:22:8000}"
export NX_LIB="$ROOT/lib"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
pass=0; fail=0
ok() { echo "✅ $1"; pass=$((pass + 1)); }
bad() { echo "❌ $1"; [ -n "$2" ] && printf '%s\n' "$2" | head -12 | sed 's/^/    /'; fail=$((fail + 1)); }

# ---- таблиці: з GENERATED-блоку nxhost/regex.c у рядки-літерали regex.nx ----
gen_tables() {
python3 - "$ROOT/nxhost/regex.c" <<'PY'
import re, sys
src = open(sys.argv[1], encoding='utf-8').read()
g = src[src.index('GENERATED-BEGIN'):src.index('GENERATED-END')]
def arr(name):
    m = re.search(name + r'\[[^\]]*\] = \{(.*?)\n\};', g, re.S)
    return [int(x, 0) for x in re.findall(r'0x[0-9A-Fa-f]+|\d+', m.group(1))]
A = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'
def enc(vals):
    out = []
    for v in vals:
        while v >= 32:
            out.append(A[32 | (v & 31)]); v >>= 5
        out.append(A[v])
    return ''.join(out)
def zz(d): return d * 2 if d >= 0 else -d * 2 - 1
def deltas(vals):
    r, prev = [], 0
    for v in vals:
        r.append(zz(v - prev)); prev = v
    return r
runs, cats = arr('uc_run_start'), arr('uc_run_cat')
fch, fcl, fm = arr('uc_fold_char'), arr('uc_fold_class'), arr('uc_fold_members')
blocks = re.findall(r'\{ "([^"]+)", 0x([0-9A-F]+), 0x([0-9A-F]+) \}', g)
assert len(cats) == len(runs) and len(fcl) == len(fch) and blocks
def lit(name, s, w=100):
    return 'var %s: ptr<uint8> = "%s"\n' % (name, '\n'.join(s[i:i + w] for i in range(0, len(s), w)))
def words(name, ws, w=100):
    lines, cur = [], ''
    for x in ws:
        if cur and len(cur) + 1 + len(x) > w:
            lines.append(cur); cur = x
        else:
            cur = (cur + ' ' + x) if cur else x
    lines.append(cur)
    return 'var %s: ptr<uint8> = "%s"\n' % (name, '\n'.join(lines))
sys.stdout.write(''.join([
    '// Згенеровано tests/systems/regex_cross.sh --gen з таблиць nxhost/regex.c (а ті - з .NET) - не редагувати руками.\n',
    '// Числа - varint по 5 бітів на символ (A-Za-z0-9+/, біт 32 - "далі ще"); дельти - зигзаг.\n',
    'var _RE_NRUNS: int64 = %d\n' % len(runs), 'var _RE_NFOLD: int64 = %d\n' % len(fch),
    'var _RE_NMEMB: int64 = %d\n' % len(fm), 'var _RE_NBLOCKS: int64 = %d\n' % len(blocks),
    lit('_RE_T_RUNS', enc(deltas(runs))), lit('_RE_T_CATS', enc(cats)),
    lit('_RE_T_FCHAR', enc(deltas(fch))), lit('_RE_T_FCLASS', enc(deltas(fcl))),
    lit('_RE_T_FMEMB', enc(deltas(fm))),
    words('_RE_T_BLOCKS', ['%s=%s-%s' % b for b in blocks])]))
PY
}
REGEX_NX="$ROOT/lib/sys/regex.nx"
# Етап 4: без nxhost/regex.c (NX_NO_C=1 або файлу нема) джерело таблиць - сам regex.nx; вичерпні випадки
# таблиць - із золота tests/golden/cref/regex_sys/tables_cases.in.gz
RC=1; { [ -n "${NX_NO_C:-}" ] || [ ! -f "$ROOT/nxhost/regex.c" ]; } && RC=0
if [ $RC = 1 ]; then
gen_tables > "$W/tables.nx" || { echo "❌ генератор таблиць упав"; exit 1; }
if [ "${1:-}" = "--gen" ]; then
    python3 - "$REGEX_NX" "$W/tables.nx" <<'PY'
import sys
p, t = sys.argv[1], open(sys.argv[2], encoding='utf-8').read()
s = open(p, encoding='utf-8').read()
a = s.index('// GENERATED-BEGIN\n') + len('// GENERATED-BEGIN\n')
b = s.index('// GENERATED-END')
open(p, 'w', encoding='utf-8').write(s[:a] + t + s[b:])
PY
    echo "таблиці в lib/sys/regex.nx оновлено"; exit 0
fi
sed -n '/^\/\/ GENERATED-BEGIN$/,/^\/\/ GENERATED-END$/p' "$REGEX_NX" | sed '1d;$d' > "$W/tables_in.nx"
if cmp -s "$W/tables.nx" "$W/tables_in.nx"; then ok "таблиці Юнікоду = nxhost/regex.c"
else bad "таблиці Юнікоду в regex.nx застарі" "bash tests/systems/regex_cross.sh --gen"; fi
else echo "  (без nxhost/regex.c: перевірку таблиць пропущено - їхнє джерело тепер regex.nx)"; fi

nxc_elf regex_cross.nx "$W/drv" >"$W/build.log" 2>&1 || { cat "$W/build.log"; echo "❌ regex_cross.nx не скомпілювався"; exit 1; }

# ---- випадки ----
for s in $SEEDS; do
    IFS=: read -r mode seed n <<< "$s"
    python3 "$ROOT/tests/nxhost/regex_fuzz_gen.py" "$mode" "$seed" "$n" > "$W/fz_$mode$seed.txt" || exit 1
done
# вичерпні випадки таблиць (UTF-16 hex, формат regex_fuzz_gen.py)
TCG="$ROOT/tests/golden/cref/regex_sys/tables_cases.in.gz"
if [ $RC = 1 ]; then
python3 - "$ROOT/nxhost/regex.c" > "$W/tables_cases.txt" <<'PY'
import re, sys
src = open(sys.argv[1], encoding='utf-8').read()
g = src[src.index('GENERATED-BEGIN'):src.index('GENERATED-END')]
def arr(name):
    m = re.search(name + r'\[[^\]]*\] = \{(.*?)\n\};', g, re.S)
    return [int(x, 0) for x in re.findall(r'0x[0-9A-Fa-f]+|\d+', m.group(1))]
def enc(units): return ''.join('%04X' % u for u in units)
def e(s): return enc([ord(c) for c in s])
out = []
for name, lo, hi in re.findall(r'\{ "([^"]+)", 0x([0-9A-F]+), 0x([0-9A-F]+) \}', g):
    lo, hi = int(lo, 16), int(hi, 16)
    inp = [max(lo - 1, 0), lo, (lo + hi) // 2, hi, min(hi + 1, 0xFFFF), 0x41]
    for p in ('\\p{%s}' % name, '[^\\P{%s}x]' % name, '(?i)\\P{%s}+' % name):
        out.append((e(p), enc(inp), e('<$0>')))
cats = 'L Lu Ll Lt Lm Lo M Mn Mc Me N Nd Nl No Z Zs Zl Zp C Cc Cf Cs Co Cn P Pc Pd Ps Pe Pi Pf Po S Sm Sc Sk So'.split()
for k in range(0, 0x10000, 2048):
    chunk = list(range(k, k + 2048))
    for c in cats:
        out.append((e('\\p{%s}+' % c), enc(chunk), ''))
    for p in ('\\w+', '\\d+', '\\s+', '\\b', '(?i)[\\p{Lu}]+', '(?i)\\p{Ll}+'):
        out.append((e(p), enc(chunk), ''))
fch, fcl, fm = arr('uc_fold_char'), arr('uc_fold_class'), arr('uc_fold_members')
for c, k in zip(fch, fcl):
    mem = fm[k + 1:k + 1 + fm[k]]
    inp = sorted(set(mem + [max(c - 1, 0), min(c + 1, 0xFFFF)]))
    out.append((e('(?i)\\u%04X' % c), enc(inp), e('<$0>')))
    out.append((e('(?i)[\\u%04X-\\u%04X]' % (c, c)), enc(inp), e('<$0>')))
    out.append((e('(?i)(\\u%04X)\\1' % c), enc([c] + mem), e('<$0>')))
for a, b in [(0x41, 0x5A), (0x400, 0x4FF), (0x1E00, 0x1FFF), (0x10A0, 0x10FF), (0xFF00, 0xFFEF), (0x24B6, 0x24E9)]:
    inp = list(range(max(a - 64, 0), min(b + 64, 0xFFFF)))
    out.append((e('(?i)[\\u%04X-\\u%04X]+' % (a, b)), enc(inp), ''))
    out.append((e('(?i)[^\\u%04X-\\u%04X]+' % (a, b)), enc(inp), ''))
for p, i, r in out:
    print(p + '\t' + i + '\t' + r)
PY
[ -n "${NX_GOLDEN_WRITE:-}" ] && { mkdir -p "$(dirname "$TCG")"; gzip -9n < "$W/tables_cases.txt" > "$TCG"; }
else gzip -dc "$TCG" > "$W/tables_cases.txt" || { echo "❌ нема золота $TCG"; exit 1; }
fi

# ---- 2. проти C#-nx ----
# журнал аргументів усіх викликів regex* з tests/nxhost/regex_test.nx (args() - про типи аргументів
# динамічної мови, не про шаблони - пропускається)
python3 - "$ROOT/tests/nxhost/regex_test.nx" > "$W/log_test.nx" <<'PY'
import re, sys
s = open(sys.argv[1], encoding='utf-8').read()
s = re.sub(r'\bregex(Test|Match|FindAll|Replace)\(', lambda m: '_log' + m.group(1) + '(', s)
s = s.replace('    args()\n', '')
s += '''
func _logOne(a, b, c) {
    if typeOf(a) == "string" && typeOf(b) == "string" && typeOf(c) == "string" {
        print(toJson([b, a, c]))
    }
}
func _logTest(a, b) {
    _logOne(a, b, "<$0|$1>")
    return regexTest(a, b)
}
func _logMatch(a, b) {
    _logOne(a, b, "<$0|$1>")
    return regexMatch(a, b)
}
func _logFindAll(a, b) {
    _logOne(a, b, "<$0|$1>")
    return regexFindAll(a, b)
}
func _logReplace(a, b, c) {
    _logOne(a, b, c)
    return regexReplace(a, b, c)
}
'''
print(s)
PY
golden_gz regex_cross/log_cases "$W/js_regex_test.txt" bash -c 'cd "$1/tests/nxhost" && "$2" "$3" 2>&1 | grep "^\[\"" | awk "!seen[\$0]++"' _ "$ROOT" "$NX" "$W/log_test.nx" ||
    bad "C#: журнал викликів regex_test.nx (або нема золота)"
# випадки фазингу - у JSON (без самотніх сурогатів)
for f in "$W"/fz_*.txt; do
    b=$(basename "$f" .txt)
    python3 - "$f" > "$W/js_$b.txt" <<'PY'
import json, sys
def dec(h):
    return bytes.fromhex(''.join(h[i + 2:i + 4] + h[i:i + 2] for i in range(0, len(h), 4))).decode('utf-16-le', 'surrogatepass')
for line in open(sys.argv[1]):
    f = line.rstrip('\n').split('\t')
    t = [dec(x) for x in f]
    try:
        for x in t:
            x.encode('utf-8')
    except UnicodeEncodeError:
        continue
    print(json.dumps(t))
PY
done
for f in "$W"/js_*.txt; do
    b=$(basename "$f" .txt); b=${b#js_}
    n=$(wc -l < "$f")
    "$W/drv" json "$f" > "$W/ours.txt" 2>&1 || { bad "C#: $b - наш драйвер упав" "$(tail -3 "$W/ours.txt")"; continue; }
    # Ліміт купи .NET: на деяких випадкових шаблонах (порожні збіги в циклах, напр. \G* у {1,3})
    # сам .NET Regex їсть пам'ять без меж - 29.11.2026 він з'їв 11 ГБ, і OOM-killer убив сесію разом
    # з терміналом. З лімітом .NET кидає OutOfMemoryException на цьому випадку і йде далі.
    DOTNET_GCHeapHardLimit=0x60000000 golden_gz "regex_cross/cs_$b" "$W/cs.txt" bash -c '"$1" regex_cross_cs.nx "$2" 2>&1' _ "$NX" "$f" ||
        { bad "C#: $b - C# упав (або нема золота)" "$(tail -3 "$W/cs.txt")"; continue; }
    r=$(python3 - "$f" "$W/ours.txt" "$W/cs.txt" <<'PY'
import re, sys
cases = open(sys.argv[1], encoding='utf-8').read().split('\n')
a = open(sys.argv[2], 'rb').read().split(b'#=#=#\n')
b = re.sub(rb'E:\xd1\x80\xd1\x8f\xd0\xb4\xd0\xbe\xd0\xba \d+: ', b'E:', open(sys.argv[3], 'rb').read()).split(b'#=#=#\n')
bad = skipped = 0
for i, (x, y) in enumerate(zip(a, b)):
    if x == y:
        continue
    if b'System.OutOfMemoryException' in y:   # впав сам еталон (.NET) - порівнювати нема з чим
        skipped += 1
        continue
    if 'nx-next'.encode() in x:
        skipped += 1
        continue
    bad += 1
    if bad <= 4:
        print('випадок', cases[i][:300])
        print('  наш:', x[:300].decode('utf-8', 'replace'))
        print('  C#: ', y[:300].decode('utf-8', 'replace'))
if len(a) != len(b):
    bad += 1
    print('різна кількість випадків', len(a), len(b))
print('BAD' if bad else 'OK', bad, skipped)
PY
)
    last=$(printf '%s\n' "$r" | tail -1)
    if [ "${last%% *}" = OK ]; then ok "= C#: $b ($n випадків, пропущено (nx-next або .NET без пам'яті): $(echo "$last" | cut -d' ' -f3))"
    else bad "!= C#: $b" "$r"; fi
done

# ---- 3. проти nxhost/regex.c ----
# Етап 4: без C (NX_NO_C=1 або нема nxhost/regex.c) вивід regex.c - золото tests/golden/cref/regex_sys/
G3="$ROOT/tests/golden/cref/regex_sys"
if [ -z "${NX_NO_C:-}" ] && [ -f "$ROOT/nxhost/regex.c" ]; then
    if "$CC" -std=c11 -O2 -o "$W/cfuzz" "$ROOT/tests/nxhost/regex_fuzz.c" "$ROOT/nxhost/regex.c" "$ROOT"/nyxvm/src/*.c -lm 2>"$W/cc.log"; then
        HAVE_CF=1
    else HAVE_CF=0; bad "regex_fuzz.c не зібрався" "$(head -5 "$W/cc.log")"; fi
else HAVE_CF=2; fi
if [ $HAVE_CF != 0 ]; then
    for f in "$W"/fz_*.txt "$W/tables_cases.txt"; do
        b=$(basename "$f" .txt); b=${b#fz_}
        if [ $HAVE_CF = 1 ]; then
            "$W/cfuzz" "$f" > "$W/c.out" 2>&1
            [ -n "${NX_GOLDEN_WRITE:-}" ] && { mkdir -p "$G3"; gzip -9n < "$W/c.out" > "$G3/$b.out.gz"; }
        elif [ -f "$G3/$b.out.gz" ]; then gzip -dc "$G3/$b.out.gz" > "$W/c.out"
        else echo "[нема золота tests/golden/cref/regex_sys/$b.out.gz]" > "$W/c.out"; fi
        "$W/drv" hex "$f" > "$W/n.out" 2>&1
        if cmp -s "$W/c.out" "$W/n.out"; then ok "= regex.c$([ $HAVE_CF = 2 ] && echo ' (золото)'): $b ($(wc -l < "$f") випадків: позиції груп, заміни, помилки)"
        else bad "!= regex.c: $b" "$(diff "$W/c.out" "$W/n.out" | head -6 | cut -c1-300)"; fi
    done
fi

# ---- 4. ліміт кроків ----
cat > "$W/limit.nx" <<'NX'
import "sys/regex"
func main() -> int32 {
    var err = new(RegexError)
    var s = strBufNew()
    for i in 0..40 {
        s.add("a")
    }
    s.add("!")
    var re = regexCompile("^(a+)+$", err)
    print(regexTest(re, s.data, err))
    print(err.msg)
    regexFree(re)
    re = regexCompile("(a|aa)*b", err)
    var r = regexReplace(re, s.data, "x", err)
    print(r == null)
    print(err.msg)
    regexFree(re)
    re = regexCompile("^a+!$", err)
    print(regexTest(re, s.data, err))
    regexFree(re)
    re = regexCompile("(a|aa)*!", err)
    print(regexMatch(re, s.data, err))
    return 0
}
NX
printf '%s\n' -1 "regex: шаблон '^(a+)+\$' потребує забагато кроків пошуку (катастрофічний бектрекінг) - спростіть шаблон" \
    True "regex: шаблон '(a|aa)*b' потребує забагато кроків пошуку (катастрофічний бектрекінг) - спростіть шаблон" \
    1 'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa!' > "$W/limit.expected"
if nxc_elf "$W/limit.nx" "$W/limit" >/dev/null 2>&1; then
    t0=$(date +%s.%N); "$W/limit" > "$W/limit.out" 2>&1; t1=$(date +%s.%N)
    if cmp -s "$W/limit.expected" "$W/limit.out"; then ok "ліміт кроків як у regex_limit_test ($(python3 -c "print('%.1f' % ($t1 - $t0))") с)"
    else bad "ліміт кроків" "$(diff "$W/limit.expected" "$W/limit.out")"; fi
else bad "ліміт кроків: не скомпілювалось"; fi

echo "regex_cross: пройдено $pass, провалено $fail"
[ $fail -eq 0 ]
