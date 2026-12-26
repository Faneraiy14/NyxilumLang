#!/bin/bash
# tests/fuzz/fast/run.sh NX [КІЛЬКІСТЬ=200] [ПЕРШЕ_ЗЕРНО=1] - гарячі цикли машинним кодом (nyxvm-nx/fast.nx) дають те
# саме, що звичайна VM: tests/test_fast_loops.nx і випадкові програми (gen.py) - без машинного коду (NX_FAST=0), як завжди
# (1) і з ним одразу (2: перекладається все, що обернулось двічі). NX - nx або nyxvm.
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
    NX_FAST=$1 NX_FAST_STATS=1 timeout "${NX_TIMEOUT:-20}" "$NX" "$2" > "$3" 2> "$3.err" </dev/null
    echo "[код $?]" >> "$3"
    # лічильники - окремо, решту stderr - до порівняння
    grep -a '^fast:' "$3.err" > "$3.st"; grep -av '^fast:' "$3.err" >> "$3"
}

check() {   # check НАЗВА ПРОГРАМА РЕЖИМИ...
    local name="$1" prog="$2" m; shift 2
    run 0 "$prog" base
    if grep -qx '\[код 124\]' base; then slow=$((slow + 1)); return; fi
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

cp "$ROOT/tests/test_fast_loops.nx" table.nx
check test_fast_loops.nx table.nx 1 2
"$PY" "$HERE/gen.py" "$S" $((S + N)) . || exit 1
for ((k = S; k < S + N; k++)); do check "зерно $k" "$k.nx" 2; done
echo "гарячі цикли: однаково $same, різне $bad, задовгих $slow; машинним кодом - циклів $loops, обертів $turns"
if [ -z "${NX_FAST_ANY:-}" ] && [ "$turns" -lt 10000 ]; then echo "машинний код майже не працював - перевіряти було нічого"; exit 1; fi
[ $bad = 0 ]
