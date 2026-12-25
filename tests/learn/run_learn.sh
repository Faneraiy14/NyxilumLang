#!/bin/bash
# Курс `nx learn`: кожне завдання на старті НЕ проходить перевірку, а з розв'язком (tests/learn/NN_*.nx) - проходить.
#   NX=шлях/до/nx (з tools/ поруч) bash tests/learn/run_learn.sh [NN_завдання ...]
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
NX="${NX:?NX=шлях до nx}"; ROOT="$(cd ../.. && pwd)"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
fail=0; pass=0
bad() { echo "❌ $1"; printf '%s\n' "$2" | tail -6 | sed 's/^/    /'; fail=$((fail + 1)); }
one() {
    export NX_LEARN_DIR="$W/$1"
    local out n=$((10#${1:0:2}))
    "$NX" learn go "$n" >/dev/null || { bad "$1" "nx learn go $n"; return; }
    if out=$("$NX" learn check 2>&1); then bad "$1: заготовка вже проходить" "$out"; return; fi
    [[ "$out" == *"✗ "* ]] || { bad "$1: перевірка впала" "$out"; return; }
    cp "$1.nx" "$NX_LEARN_DIR/$1.nx"
    if ! out=$("$NX" learn check 2>&1) || [[ "$out" != *"✓ Правильно"* ]]; then bad "$1: розв'язок не проходить" "$out"; return; fi
    pass=$((pass + 1))
}
L=("$@"); [ $# = 0 ] && for f in "$ROOT"/tools/learn/[0-9]*.txt; do L+=("$(basename "${f%.txt}")"); done
for t in "${L[@]}"; do one "$t"; done
[ $# = 0 ] && [ "$(ls [0-9]*.nx | wc -l)" != "${#L[@]}" ] && bad "розв'язків і завдань не порівну" "$(ls [0-9]*.nx | wc -l) і ${#L[@]}"
# nx native і sys/input: ввід дочитано не до кінця - --check не каже про витік; хибне число - питає ще раз
if [ $# = 0 ]; then
    printf 'import "sys/input"\nfunc main() {\n    var s = inputLine()\n    print(s)\n    free(s)\n    print(askInt("? "))\n}\n' > "$W/in.nx"
    out=$(printf 'їжак\r\nабв\n 99999999999999999999\n-77\nще\n' | XDG_CACHE_HOME="$W/cache" "$NX" native "$W/in.nx" 2>&1; echo "код $?")
    want=$'їжак\n? Це не ціле число - спробуй ще раз\n? Це не ціле число - спробуй ще раз\n? -77\nкод 0'
    if [ "$out" = "$want" ]; then pass=$((pass + 1)); else bad "sys/input" "$out"; fi
    # форматувач бачить коментар і після літерала '"'
    printf "var q = '\"'\n// коментар\nprint(q)\n" > "$W/f.nx"
    if "$NX" format "$W/f.nx" 2>/dev/null | grep -q '// коментар'; then pass=$((pass + 1)); else bad "nx format: коментар після '\"'" ""; fi
fi
echo "nx learn: $pass пройшло, $fail ні"
[ $fail = 0 ]
