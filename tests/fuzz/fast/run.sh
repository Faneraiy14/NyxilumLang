#!/bin/bash
# tests/fuzz/fast/run.sh NX [КІЛЬКІСТЬ=200] [ПЕРШЕ_ЗЕРНО=1] - гарячі цикли машинним кодом (nyxvm-nx/fast.nx) дають те
# саме, що звичайна VM: tests/test_fast_{loops,objects,nulls,maps,lambdas}.nx і випадкові програми (gen.py - числа, gen_obj.py -
# рядки, структури, методи, gen_null.py - дерева й ланцюжки, де буває null, gen_map.py - мапи,
# gen_lam.py - лямбди й виклики назад) - без машинного коду
# (NX_FAST=0), як завжди (1) і з ним одразу (2: перекладається все, що обернулось двічі). NX - nx або nyxvm; з nyxvm
# можна й NX_GC_STRESS=3: збирач працює весь час.
#   NX_FAST_ANY=1 - не вимагати, щоб машинний код справді працював (процесор, для якого його ще нема)
# Повторити одну: run.sh NX 1 ЗЕРНО
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"; ROOT="$(cd "$HERE/../../.." && pwd)"
[ -f "${1:-}" ] || { echo "run.sh ШЛЯХ_ДО_NX [КІЛЬКІСТЬ] [ПЕРШЕ]"; exit 2; }
NX="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"; N="${2:-200}"; S="${3:-1}"
PY="$(command -v python3 || command -v python)"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
ulimit -c 0 2>/dev/null
export NX_NO_CACHE=1 NX_HEADLESS=1 PYTHONUTF8=1
cd "$W" || exit 1
bad=0; same=0; slow=0; loops=0; turns=0

run() {   # run РЕЖИМ ПРОГРАМА -> ВИВІД (у файл) і код
    NX_GC_STRESS=$([ "$1" = 0 ] || echo "${NX_GC_STRESS:-}") NX_FAST=$1 NX_FAST_STATS=1 timeout "${NX_TIMEOUT:-20}" "$NX" "$2" > "$3" 2> "$3.err" </dev/null
    echo "[код $?]" >> "$3"
    # лічильники - окремо, решту stderr - до порівняння
    grep -a '^fast:' "$3.err" > "$3.st"; grep -av '^fast:' "$3.err" >> "$3"
}

check() {   # check НАЗВА ПРОГРАМА РЕЖИМИ...
    local name="$1" prog="$2" m; shift 2
    run 0 "$prog" base
    # 142 - той самий тайм-аут на macOS (perl alarm замість timeout)
    if grep -qxE '\[код (124|142)\]' base; then slow=$((slow + 1)); return; fi
    for m in "$@"; do
        run "$m" "$prog" got
        if ! cmp -s base got; then
            bad=$((bad + 1)); echo "РІЗНЕ: $name, NX_FAST=$m"; diff base got | head -6
            return
        fi
        set -- $(tr -dc '0-9 \n' < got.st)
        loops=$((loops + ${1:-0})); turns=$((turns + ${4:-0}))
    done
    same=$((same + 1))
}

for t in test_fast_loops test_fast_objects test_fast_nulls test_fast_maps test_fast_lambdas; do
    cp "$ROOT/tests/$t.nx" table.nx
    check $t.nx table.nx 1 2
done
for g in gen gen_obj gen_null gen_map gen_lam; do
    "$PY" "$HERE/$g.py" "$S" $((S + N)) . || exit 1
    for ((k = S; k < S + N; k++)); do check "$g.py, зерно $k" "$k.nx" 2; done
done
# Швидкість, а не лише відповідь: на листі дерева й у кінці ланцюжка (null) машинний код не має виходити у VM.
# Входів у нього тут 21, обертів - 80 786; якби кожен null виганяв - 669 входів, а без перекладу - жодного оберту
cat > trees.nx <<'NX'
struct Node { v: f64  left: f64  right: f64 }
func grow(d, v) {
    if d == 0 { return null }
    return Node { v: v, left: grow(d - 1, v * 2), right: grow(d - 1, v * 2 + 1) }
}
func total(n) {
    if n == null { return 0 }
    return n.v + total(n.left) + total(n.right)
}
var root = grow(9, 1)
var s = 0
for i in 0..200 { s = s + total(root) }
print(s)
var head = null
for i in 0..400 { head = Node { v: i, left: head, right: null } }
for k in 0..200 {
    var c = head
    while c != null {
        s = s + c.v
        c = c.left
    }
}
print(s)
NX
if [ -z "${NX_FAST_ANY:-}" ]; then
    set -- $(NX_GC_STRESS= NX_FAST=2 NX_FAST_STATS=1 timeout "${NX_TIMEOUT:-20}" "$NX" trees.nx 2>&1 </dev/null | tr -d '\r' | tr '\n' ' ')
    if [ "${1:-} ${2:-}" != "26163200 42123200" ]; then bad=$((bad + 1)); echo "РІЗНЕ: дерево й ланцюжок: $*"
    else
        f="$(tr -dc '0-9' <<< "${7:-}")"; e="$(tr -dc '0-9' <<< "${9:-}")"; t="$(tr -dc '0-9' <<< "${11:-}")"
        if [ "${f:-0}" -lt 2 ] || [ "${e:-999}" -gt 100 ] || [ "${t:-0}" -lt 40000 ]; then
            bad=$((bad + 1)); echo "ПОВІЛЬНО: дерево з null не йде машинним кодом або виходить з нього: $*"
        fi
    fi
fi
# Те саме посеред позначення збирача: запис старого рядка чи масиву (a[i] = v, поле, append, у функції) у вже
# переглянутий об'єкт не має виганяти з машинного коду щоразу - інакше цикл назавжди лишається без нього (аудит 26.12:
# 0,18 с -> 2,3 с). Входів тут ~27 050, обертів 6 547 000; з тією хибою обертів 556 318, а коли виганяє кожен
# запис - 466 000 входів
cat > marks.nx <<'NX'
struct Box { v: f64 }
var live = []
for i in 0..120000 { append(live, [i]) }
var words = []
for i in 0..64 { append(words, "слово" + i) }
var rows = [[1], null, [2, 3], null]
var a = []
var b = []
for i in 0..1000 {
    append(a, "x")
    append(b, null)
}
b[0] = rows[0]
var box = Box { v: "x" }
func put(i, v) {
    a[i] = v
    return i + 1
}
var n = 0
for r in 0..1500 {
    var t = []
    for i in 0..100 { append(t, [i]) }
    for i in 0..1000 { a[i] = words[i % 64] }
    for i in 0..1000 { b[i] = rows[i % 4] }
    for i in 0..1000 { box.v = words[(i + r) % 64] }
    for i in 0..1000 { n = n + put(i, words[(i + 7) % 64]) }
    var c = []
    for i in 0..200 { append(c, words[i % 64]) }
    n = n + len(c)
}
print(n)
print(a[999] + " " + box.v + " " + toJson(b[998]))
NX
if [ -z "${NX_FAST_ANY:-}" ]; then
    got=$(NX_GC_STRESS= NX_FAST=2 NX_FAST_STATS=1 timeout "${NX_TIMEOUT:-20}" "$NX" marks.nx 2>&1 </dev/null | tr -d '\r')
    t=$(sed -n 's/^fast:.*обертів \([0-9]*\).*/\1/p' <<< "$got")
    e=$(sed -n 's/^fast:.*входів \([0-9]*\).*/\1/p' <<< "$got")
    if [ "$(head -2 <<< "$got" | tr '\n' ' ')" != "751050000 слово46 слово2 [2,3] " ]; then bad=$((bad + 1)); echo "РІЗНЕ: записи посеред позначення: $got"
    elif [ "${t:-0}" -lt 6000000 ] || [ "${e:-999999}" -gt 100000 ]; then bad=$((bad + 1)); echo "ПОВІЛЬНО: запис посеред позначення виганяє з машинного коду: $got"
    fi
fi
# А цикл і функція, що виходять на кожному оберті (тут - не той тип), мають вимкнутись і посеред позначення: збирач крокує
# лише після нових об'єктів, тож без них воно «застигає» до кінця програми. Бюджет кроку малий, щоб позначення не встигло
# закінчитись і на швидкій машині. Входів ~850, з тією хибою - по 2 000 000
cat > stuck.nx <<'NX'
var live = []
for i in 0..120000 { append(live, [i]) }
var xs = [1]
for i in 1..1000 { append(xs, "a") }
func get(i) { return xs[i] }
var c = 0
var w = get(0) + get(0) + get(0)
for r in 0..1000 {
    for i in 1..1000 {
        var x = xs[i]
        c = c + 1
    }
}
for r in 0..1000 {
    for i in 1..1000 {
        var y = get(i)
        c = c + 1
    }
}
print(c)
NX
if [ -z "${NX_FAST_ANY:-}" ]; then
    got=$(NX_GC_STRESS= NX_GC_BUDGET_US=50 NX_FAST=1 NX_FAST_STATS=1 timeout "${NX_TIMEOUT:-20}" "$NX" stuck.nx 2>&1 </dev/null | tr -d '\r')
    e=$(sed -n 's/^fast:.*входів \([0-9]*\).*/\1/p' <<< "$got")
    if [ "$(head -1 <<< "$got")" != "1998000" ]; then bad=$((bad + 1)); echo "РІЗНЕ: виходи посеред позначення: $got"
    elif [ "${e:-999999}" -gt 20000 ]; then bad=$((bad + 1)); echo "ПОВІЛЬНО: невигідний переклад не вимикається посеред позначення: $got"
    fi
fi
# Обхід рівного дерева: зразок, за яким видно типи, часто саме листок (поля - null). Тоді переклад відкладають, а не
# відкидають назавжди: із загубленою позначкою count на глибинах 6, 11 і 12 лишався без машинного коду (втричі довше)
if [ -z "${NX_FAST_ANY:-}" ]; then
    for d in 6 8 11 12; do
        cat > leaf.nx <<NX
struct Node { l: any  r: any }
func make(d) {
    if d == 0 { return Node { l: null, r: null } }
    return Node { l: make(d - 1), r: make(d - 1) }
}
func count(t) {
    if t.l == null { return 1 }
    return 1 + count(t.l) + count(t.r)
}
print(count(make($d)) + count(make($d)))
NX
        got=$(NX_GC_STRESS= NX_FAST=1 NX_FAST_STATS=1 timeout "${NX_TIMEOUT:-20}" "$NX" leaf.nx 2>&1 </dev/null | tr -d '\r')
        f=$(sed -n 's/^fast:.*функцій \([0-9]*\).*/\1/p' <<< "$got")
        if [ "$(head -1 <<< "$got")" != "$(((4 << d) - 2))" ]; then bad=$((bad + 1)); echo "РІЗНЕ: обхід рівного дерева: $got"
        elif [ "${f:-0}" -lt 2 ]; then bad=$((bad + 1)); echo "ПОВІЛЬНО: обхід рівного дерева (глибина $d) лишився без машинного коду: $got"
        fi
    done
fi
echo "гарячі цикли: однаково $same, різне $bad, задовгих $slow; машинним кодом - циклів $loops, обертів $turns"
if [ -z "${NX_FAST_ANY:-}" ] && [ "$turns" -lt 10000 ]; then echo "машинний код майже не працював - перевіряти було нічого"; exit 1; fi
[ $bad = 0 ]
