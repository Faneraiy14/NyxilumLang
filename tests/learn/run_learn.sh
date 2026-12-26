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
# хитрощі, які знайшов аудит, не проходять (no), а правильне в іншому стилі - проходить (yes)
try() {   # yes|no завдання "частина повідомлення" - код зі stdin
    export NX_LEARN_DIR="$W/try"; local out rc id; id=$(basename "$ROOT"/tools/learn/"$2"_*.txt .txt)
    "$NX" learn go "$2" >/dev/null; cat > "$W/try/$id.nx"
    out=$("$NX" learn check 2>&1 </dev/null); rc=$?
    if { [ "$1" = yes ] && [ $rc = 0 ]; } || { [ "$1" = no ] && [ $rc != 0 ] && [[ "$out" == *"✗ "*"$3"* ]]; }; then pass=$((pass + 1)); else bad "$1 $2 ($3)" "$out"; fi
}
if [ $# = 0 ]; then
    try no 03 "готове 42" <<< 'func main() { var x = 0
print(42) }'
    try no 04 "Порахуй" <<< 'func main() {
    print(7.0 / 2.0)
}'
    try no 05 "Встав" <<< 'func main() { print("3 по 25 грн = 75 грн") }'
    try no 10 "цикл" <<< '/* for while */ func main() { for i in 0..1 { print("#")
print("##")
print("###")
print("####")
print("#####") } }'
    try yes 10 "" <<< 'func line(n: int64) { for i in 0..n { put("#") }
print("") }
func main() { for r in 1..6 { line(r) } }'
    try no 07 "вийшла раніше" <<< 'func sumTo(n: int64) -> int64 { exit(0)
for i in 0..n { }
return 0 }
func main() { }'
    try no 07 "звір із заготовкою" <<< 'func sumTo(n: int64) { }
func main() { }'
    try no 07 "sumTo(1) дає 0" <<< 'func sumTo(n: int64) -> int64 { put("s=0")
for i in 0..n { }
return 0 }
func main() { }'
    try no 01 "main()" <<< 'func hello() { }'
    try no 41 "for b in all" <<< "$(sed 's/for b in all {/for i in 0..all.len { var b = all.get(i)/' 41_for_in.nx)"
    # типові помилки: переплутані x та y, обрізання лише за номером, колір одним числом
    try no 38 "наступний рядок" <<< "$(sed 's/if x >= 0 .*{/if y * w + x >= 0 \&\& y * w + x < w * h {/' 38_picture.nx)"
    try no 39 "піксель" <<< "$(sed 's/x - cx/x - cy/; s/y - cy/y - cx/' 39_disc.nx)"
    try no 39 "" <<< "$(sed 's/px\[y \* w + x\]/px[x * w + y]/' 39_disc.nx)"
    try no 40 "окремо" <<< 'func mix(a: uint32, b: uint32, t: int64) -> uint32 { return uint32((int64(a) * (255 - t) + int64(b) * t) / 255) }
func main() { }'
    try no 41 "піксель" <<< "$(sed 's/x - b.x/x - b.y/; s/y - b.y/y - b.x/' 41_for_in.nx)"
    try no 38 "наступний рядок" <<< "$(sed 's/if x >= 0 .*{/if true {/' 38_picture.nx)"
    # чекає вводу, якого в завданні нема: одразу кінець вводу, а не 10 секунд мовчання
    try no 01 "" <<< 'import "sys/input"
func main() { free(inputLine())
print("не те") }'
    # паралельні перевірки не ламають поступ; обірваний запис - теж
    export NX_LEARN_DIR="$W/par"; "$NX" learn go 5 >/dev/null
    for i in 1 2 3 4 5 6; do "$NX" learn hint > "$W/par$i" 2>&1 & done; wait
    if grep -q "Error\|зіпсовано\|не записався" "$W"/par[1-6]; then bad "паралельні nx learn" "$(cat "$W"/par[1-6])"; else pass=$((pass + 1)); fi
    mv "$W/par/progress.json" "$W/par/progress.json.new"
    if "$NX" learn | grep -q "Завдання 5 з"; then pass=$((pass + 1)); else bad "обірваний запис поступу" ""; fi
fi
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
