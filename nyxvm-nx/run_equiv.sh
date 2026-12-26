#!/bin/bash
# ============================================================
# run_equiv.sh — H6 (SELFHOST_ROADMAP.md): nyxvm на Nyx = nyxvm на C.
# Кожен тест зі списку tests/nyxvm/tests.txt (ті, що вміє C nyxvm)
# компілюється в .nxb (nx build --bytecode), виконується C nyxvm і
# nyxvm-nx; вивід (stdout+stderr) і код виходу мають збігатися побайтово.
# Підсумок: «збіглось N з M».
#
# Запуск:  bash nyxvm-nx/run_equiv.sh
#   (H8: .NET не потрібен - .nxb і nyxvm-nx робить nxc з tests/common.sh)
#   NXC      — готовий nxc (без нього - з насіння, кешується)
#   NX       — C#-nx; потрібен лише для BUILD=cs і COMPILER=1
#   NYXVM_C  — готова C nyxvm (без неї збирається ${CC:-cc})
#   NYXVM_NX — готова nyxvm-nx (без неї збирається nxc --elf)
#   BUILD=cs — зібрати nyxvm-nx C#-компілятором (compile-native), як до H8
#   ALL=1    — замість tests.txt усі tests/*.nx, які C nyxvm виконує без
#              «недоступна в nyxvm» і без помилки збирання
#   T        — тайм-аут одного запуску, с (типово 30)
#   COMPILER=1 — ще й компілятор мови (compiler/, Фаза E8) у nyxvm-nx:
#              compiler/test_e2e.sh на tests/ compiler/ selfhost/ lib/ - байти
#              .nxb мають збігтися з `nx build --bytecode`
#   VMOPTS   — параметри обом VM (напр. "--sandbox" чи "--max-insn 100000")
#   SOURCE=1 — обидві VM запускають сам .nx (вшитий компілятор, Фаза E8), а не .nxb
#              від nx; з ALL=1 - і ті, що не компілюються (текст помилки збірки)
#   PROFILE=1 — ще `--profile` на тестах tests.txt: у таблиці (stderr) ті самі функції з тими
#              самими кількостями викликів (час і порядок рядків - не порівнюються)
#   BUILDS=1 — ще `nyxvm --build f.nx -o f.nxb` на всіх .nx tests/ compiler/ selfhost/
#              lib/: вивід, код і байти .nxb однакові в обох VM
#   Завжди: вшитий компілятор nyxvm-nx свіжий (gen_compiler_blob.py --check)
#   GEN=N    — ще N випадкових програм tests/fuzz/gen_program.py (зерна 1..N)
#   MUTATE=N — ще N зіпсованих .nxb (mutate_nxb.py): обидві VM мають дати той
#              самий вивід і код; nyxvm-nx не сміє впасти (сигнал); тайм-аут в
#              обох (нескінченний цикл у зіпсованому коді) - рахується як збіг
# ============================================================
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
export NX_NO_CACHE=1 NX_HEADLESS=1 NX_LIB="$ROOT/lib"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
T=${T:-30}

# Етап 4 (SELFHOST_ROADMAP): NX_NO_C=1 - без C nyxvm; її вивід - відбитки (sha256) у золоті
# tests/golden/cref/nyxvm_equiv.txt («ключ відбиток»). NX_GOLDEN_WRITE=1 з C nyxvm - оновити відбитки.
GOLD="$ROOT/tests/golden/cref/nyxvm_equiv.txt"
declare -A GH NEWG
[ -f "$GOLD" ] && while IFS=' ' read -r k v; do GH[$k]=$v; done < "$GOLD"
HAVE_C=1; [ -n "${NX_NO_C:-}" ] && HAVE_C=0
if [ $HAVE_C = 1 ] && [ -z "$NYXVM_C" ]; then
    NYXVM_C="$W/nyxvm-c"
    "${CC:-cc}" -std=c11 -O2 -o "$NYXVM_C" "$ROOT"/nyxvm/src/*.c "$ROOT"/nyxvm/tools/nyxvm_main.c -lm || { echo "C nyxvm не зібралась"; exit 1; }
fi
hsh() { printf '%s' "$1" | sha256sum | cut -c1-20; }
MK="${ALL:+all}${SOURCE:+src}v$(printf %s "${VMOPTS:-}" | cksum | cut -d' ' -f1)"
# cvm КЛЮЧ команда... - вивід C nyxvm у out1 (з C) або «@відбиток» із золота; same "$out2" - чи збіглось
cvm() {
    CK="$1"; shift
    if [ $HAVE_C = 1 ]; then out1=$("$@" 2>&1 </dev/null; echo "[код $?]")
    else out1="@${GH[$CK]:-нема-золота}"; fi
}
cvm_skip() {   # ALL=1: тест, якого C nyxvm не вміє (або тайм-аут) - пропуск; пам'ятаємо як SKIP
    if [ $HAVE_C = 1 ]; then
        if printf '%s' "$out1" | grep -q "недоступна в nyxvm\|\[код 124\]"; then NEWG[$CK]=SKIP; return 0; fi
        return 1
    fi
    [ "${GH[$CK]:-}" = SKIP ]
}
same() {
    if [ $HAVE_C = 1 ]; then NEWG[$CK]=$(hsh "$out1"); [ "$out1" == "$1" ]
    else [ "${out1#@}" = "$(hsh "$1")" ]; fi
}
if [ -z "$NYXVM_NX" ]; then
    NYXVM_NX="$W/nyxvm-nx"
    if [ "${BUILD:-}" = cs ]; then
        nx_have_cs || { echo "BUILD=cs: нема C#-nx"; exit 1; }
        (cd "$ROOT" && "$NX" compile-native nyxvm-nx/nyxvm.nx -o "$NYXVM_NX" --target linux-x64 >/dev/null) || { echo "nyxvm-nx не зібралась (C#)"; exit 1; }
    else
        (cd "$ROOT" && nxc_elf nyxvm-nx/nyxvm.nx "$NYXVM_NX" >/dev/null) || { echo "nyxvm-nx не зібралась (nxc)"; exit 1; }
    fi
fi

pass=0; fail=0; total=0; failed=()
# вшитий компілятор (compiler_blob.nx) збігається з compiler/ і lib/
total=$((total+1))
if if nx_have_cs; then NX_EXE="$NX" python3 "$HERE/gen_compiler_blob.py" --check; else python3 "$HERE/gen_compiler_blob.py" --check --nyxvm "$NYXVM_NX"; fi; then pass=$((pass+1))
else fail=$((fail+1)); failed+=("compiler_blob.nx застарів"); fi

cd "$ROOT/tests" || exit 1
if [ "${ALL:-}" = 1 ]; then LIST=$(ls *.nx); else LIST=$(grep -v '^#' "$ROOT/tests/nyxvm/tests.txt" | tr -d '\r'); fi
for f in $LIST; do
    [ -n "$f" ] || continue
    b="${f%.nx}.h6.nxb"    # поруч із .nx: відносні шляхи ті самі
    if [ "${SOURCE:-}" = 1 ]; then
        cvm "$MK:$f" timeout $T "$NYXVM_C" $VMOPTS "$f"
        if [ "${ALL:-}" = 1 ] && cvm_skip; then continue; fi
        out2=$(timeout $T "$NYXVM_NX" $VMOPTS "$f" 2>&1 </dev/null; echo "[код $?]")
        total=$((total+1))
        if same "$out2"; then
            echo "✅ $f"; pass=$((pass+1))
        else
            echo "❌ $f — вивід різний (< C nyxvm, > nyxvm-nx):"
            diff <(echo "$out1") <(echo "$out2") | head -${DIFF_LINES:-8}
            fail=$((fail+1)); failed+=("$f")
        fi
        continue
    fi
    if ! nxb "$f" "$b" >"$W/build.log" 2>&1; then
        [ "${ALL:-}" = 1 ] && continue
        total=$((total+1)); fail=$((fail+1)); failed+=("$f (не скомпілювався)")
        echo "❌ $f — не скомпілювався: $(head -c 200 "$W/build.log")"; continue
    fi
    cvm "$MK:$f" timeout $T "$NYXVM_C" $VMOPTS "$b"
    if [ "${ALL:-}" = 1 ] && cvm_skip; then rm -f "$b"; continue; fi
    out2=$(timeout $T "$NYXVM_NX" $VMOPTS "$b" 2>&1 </dev/null; echo "[код $?]")
    rm -f "$b"
    total=$((total+1))
    if same "$out2"; then
        echo "✅ $f"; pass=$((pass+1))
    else
        echo "❌ $f — вивід різний (< C nyxvm, > nyxvm-nx):"
        diff <(echo "$out1") <(echo "$out2") | head -${DIFF_LINES:-8}
        fail=$((fail+1)); failed+=("$f")
    fi
done

# випадкові коректні програми (диференційне тестування, як tests/fuzz/run_diff.sh)
for ((s = 1; s <= ${GEN:-0}; s++)); do
    python3 "$ROOT/tests/fuzz/gen_program.py" "$s" > "$W/g.nx"
    nxb "$W/g.nx" "$W/g.nxb" >/dev/null 2>&1 || continue
    cvm "gen:$s" timeout $T "$NYXVM_C" "$W/g.nxb"
    out2=$(timeout $T "$NYXVM_NX" "$W/g.nxb" 2>&1 </dev/null; echo "[код $?]")
    total=$((total+1))
    if same "$out2"; then pass=$((pass+1))
    else echo "❌ gen_program.py $s"; diff <(echo "$out1") <(echo "$out2") | head -${DIFF_LINES:-8}; fail=$((fail+1)); failed+=("gen $s"); fi
done
[ "${GEN:-0}" -gt 0 ] && echo "gen_program.py: $GEN програм"

# зловмисні .nxb, які знайшли аудитори (tests/fuzz/regress/vm-*.nxb; не насіння мутатора - щоб не зсувати
# золото mut:N): обидві VM - однаковий вивід, без падіння. vm-coro-try-underflow (13.12): try у корутині
# нижче її бази стеку + yield + повторний resume -> раніше від'ємний SP і запис перед буфером стеку.
# vm-jump-negative-hot (26.12): гарячий перехід назад на адресу -1000000000, чию помилку ловить try, -> перекладач
# брав 8 ГБ і читав перед кодом; видно лише з обмеженням пам'яті, тому ulimit
# vm-sample-key-hot, vm-dead-const-hot (26.12): поле, імені якого нема серед сталих, і стала з номером 0x7fffffff
# у гілці, що ніколи не виконується, -> перекладач гарячих циклів читав чужу пам'ять
if [ "${MUTATE:-0}" -gt 0 ]; then
    for f in "$ROOT"/tests/fuzz/regress/vm-*.nxb; do
        [ -f "$f" ] || continue
        cvm "reg:$(basename "$f")" timeout 5 "$NYXVM_C" "$f"
        out2=$(ulimit -v 2000000 2>/dev/null; timeout 5 "$NYXVM_NX" "$f" 2>&1 </dev/null; echo "[код $?]"); c2=${out2##*\[код }; c2=${c2%\]}
        total=$((total+1))
        if [ "$c2" -gt 128 ] && [ "$c2" != 124 ]; then echo "❌ $(basename "$f"): nyxvm-nx упала (код $c2)"; fail=$((fail+1)); failed+=("$(basename "$f")")
        elif same "$out2"; then pass=$((pass+1))
        else echo "❌ $(basename "$f")"; diff <(echo "$out1") <(echo "$out2") | head -4; fail=$((fail+1)); failed+=("$(basename "$f")"); fi
    done
fi

# пам'ять під довгі рядки (лише nyxvm-nx; нема чого звіряти - є ліміт): 6500 рядків «шапка + x» по 1 КБ - запас дістає
# лише перше продовження (аудит 26.12: діставало кожне, і програма не вміщалась у свій ліміт); а текст, що росте,
# мусить лишитись лінійним
printf 'var a = repeat("a", 200) + repeat("b", 270)\nvar r = []\nfor i in 0..6500 { append(r, a + "x") }\nprint(len(r))\n' > "$W/share.nx"
printf 'var s = ""\nfor i in 0..200000 { s = s + "рядок тексту " }\nprint(len(s))\n' > "$W/grow.nx"
for want in "share.nx 6500 --max-mem 8000000" "grow.nx 2600000"; do
    set -- $want; f=$1; w=$2; shift 2
    got=$(timeout $T "$NYXVM_NX" "$@" "$W/$f" 2>&1 </dev/null | tr -d '\r'); total=$((total+1))
    if [ "$got" = "$w" ]; then pass=$((pass+1))
    else echo "❌ $f: чекали $w, а вийшло: ${got:0:200}"; fail=$((fail+1)); failed+=("$f"); fi
done

# масиви й структури одним блоком з елементами, розклад структури - з готового зразка (value.nx: arrNew, structMake):
# leak.nx - буфери мап і масивів, що переросли своє місце, звільняються (справжня пам'ять процесу, не лічильник VM);
# moves.nx - старий об'єкт, на який лишилась одна згадка, у новій структурі чи масиві посеред роботи збирача, живий
cat > "$W/leak.nx" <<'NX'
var s = 0
for i in 0..100000 {
    var m = newMap()
    for k in 0..66 { mapSet(m, k, i) }
    var a = []
    for k in 0..24 { append(a, k) }
    s = s + mapGet(m, 65) + len(a) - i
}
print(s)
NX
cat > "$W/moves.nx" <<'NX'
struct P { x: f64  y: f64 }
var from = []
for i in 0..700 { append(from, [i, "р" + i]) }
var to = []
var n = 699
while n >= 0 {
    var v = from[n]
    from[n] = null
    if n % 2 == 0 { append(to, P { x: v, y: n }) } else { append(to, [n, v]) }
    v = null
    n = n - 1
}
var junk = []
for i in 0..900 { junk = [junk, "сміття" + i, i]  if i % 50 == 0 { junk = [] } }
var s = 0
for p in to { if isArray(p) { s = s + p[1][0] + len(p[1][1]) } else { s = s + p.x[0] + len(p.x[1]) } }
print(s)
NX
# barrier.nx - те саме для append, a[i] = v, поля, значення й ключа мапи (gcWrote): без будь-якого з них падає
cat > "$W/barrier.nx" <<'NX'
// старі об'єкти переходять у контейнер, який збирач уже переглянув: append, a[i] = v, поле, значення й ключ мапи.
// На старому місці - null, тож це єдина згадка про них
struct Box { v: f64  w: f64 }
var from = []
for i in 0..500 { append(from, [i, "р" + i]) }
var pushed = []
var cells = []
for i in 0..100 { append(cells, null) }
var box = Box { v: null, w: null }
var vals = newMap()
var keys = newMap()
var old = []
for i in 0..100 { append(old, "ключ" + i + "!") }
func take(k) {
    var v = from[k]
    from[k] = null
    return v
}
func takeKey(k) {
    var v = old[k]
    old[k] = null
    return v
}
func trash(k) {
    var t = null
    for i in 0..k { t = [i, "сміття" + i] }
}
var sum = 0
for k in 0..100 {
    append(pushed, take(k))
    cells[k] = take(100 + k)
    box.v = take(200 + k)
    mapSet(vals, k, take(300 + k))
    mapSet(keys, takeKey(k), k)
    trash(3)
    sum = sum + box.v[0] + len(box.v[1])
}
trash(200)
for k in 0..100 { sum = sum + pushed[k][0] + len(pushed[k][1]) + cells[k][0] + len(cells[k][1]) + mapGet(vals, k)[0] + len(mapGet(vals, k)[1]) }
var ks = mapKeys(keys)
for k in 0..100 { sum = sum + len(ks[k]) + mapGet(keys, "ключ" + k + "!") }
print(sum)
NX
for want in "leak.nx 2400000 0" "moves.nx 247340 2" "barrier.nx 86930 2" "barrier.nx 86930 3"; do
    set -- $want
    got=$( [ "$1" = leak.nx ] && ulimit -v 90000 2>/dev/null; ulimit -c 0; NX_GC_STRESS=$3 timeout $T "$NYXVM_NX" "$W/$1" 2>&1 </dev/null | tr -d '\r'); total=$((total+1))
    if [ "$got" = "$2" ]; then pass=$((pass+1))
    else echo "❌ $1: чекали $2, а вийшло: ${got:0:200}"; fail=$((fail+1)); failed+=("$1"); fi
done

# нові мапи в гарячому циклі: збирач мусить встигати (машинний код виходить йому назустріч), а їхню пам'ять - рахувати
printf 'func maps(n) {\n    var s = 0\n    for i in 0..n {\n        var m = newMap()\n        mapSet(m, "a", i)\n        s = s + mapGet(m, "a")\n    }\n    return s\n}\nprint(maps(600000))\n' > "$W/newmaps.nx"
printf 'var keep = []\nfor i in 0..40000 { append(keep, newMap()) }\nprint(len(keep))\n' > "$W/keep.nx"
got=$( ulimit -v 90000 2>/dev/null; ulimit -c 0; timeout $T "$NYXVM_NX" "$W/newmaps.nx" 2>&1 </dev/null | tr -d '\r'); total=$((total+1))
if [ "$got" = 179999700000 ]; then pass=$((pass+1)); else echo "❌ newmaps.nx: ${got:0:200}"; fail=$((fail+1)); failed+=("newmaps.nx"); fi
got=$(timeout $T "$NYXVM_NX" --max-mem 8000000 "$W/keep.nx" 2>&1 </dev/null | tr -d '\r'); total=$((total+1))
case "$got" in *"понад ліміт"*) pass=$((pass+1)) ;; *) echo "❌ keep.nx: 40000 мап по 240 байтів мали не вміститись у 8 МБ, а вийшло: ${got:0:200}"; fail=$((fail+1)); failed+=("keep.nx") ;; esac

# зіпсовані .nxb: завантажувач і VM - чесна помилка, без падіння
if [ "${MUTATE:-0}" -gt 0 ]; then
    seeds=()
    for f in test_closures test_maps test_trycatch test_coroutines test_methods test_stdlib test_inheritance; do
        nxb "$f.nx" "$W/seed_$f.nxb" >/dev/null 2>&1 && seeds+=("$W/seed_$f.nxb")
    done
    for f in "$ROOT"/tests/fuzz/regress/nxb-*; do seeds+=("$f"); done
    for ((s = 1; s <= MUTATE; s++)); do
        python3 "$HERE/mutate_nxb.py" "${seeds[$((s % ${#seeds[@]}))]}" "$W/m.nxb" "$s"
        cvm "mut:$s" timeout 5 "$NYXVM_C" "$W/m.nxb"
        out2=$(timeout 5 "$NYXVM_NX" "$W/m.nxb" 2>&1 </dev/null; echo "[код $?]"); c2=${out2##*\[код }; c2=${c2%\]}
        c1=124; [ $HAVE_C = 1 ] && { c1=${out1##*\[код }; c1=${c1%\]}; }
        total=$((total+1))
        if [ $c2 -gt 128 ] && [ $c2 != 124 ]; then echo "❌ mutate $s: nyxvm-nx упала (код $c2)"; fail=$((fail+1)); failed+=("mutate $s (падіння)")
        elif [ $HAVE_C = 1 ] && [ $c1 = 124 ] && [ $c2 = 124 ]; then NEWG[$CK]=T124; pass=$((pass+1))
        elif [ $HAVE_C = 0 ] && [ "${out1#@}" = T124 ] && [ $c2 = 124 ]; then pass=$((pass+1))
        elif same "$out2"; then pass=$((pass+1))
        else echo "❌ mutate $s: коди $c1/$c2"; diff <(echo "$out1") <(echo "$out2") | head -4; fail=$((fail+1)); failed+=("mutate $s"); fi
    done
    echo "mutate_nxb.py: $MUTATE файлів"
fi

# --profile: функції й кількості викликів
if [ "${PROFILE:-}" = 1 ]; then
    np=0; npok=0
    pnorm() { sed -E 's/[0-9]+\.[0-9]{3}/T/g; s/ +/ /g' | sort; }
    for f in $(grep -v '^#' "$ROOT/tests/nyxvm/tests.txt" | tr -d '\r'); do
        np=$((np+1))
        if [ $HAVE_C = 1 ]; then out1=$(timeout $T "$NYXVM_C" --profile "$f" 2>&1 >/dev/null </dev/null | pnorm); else out1="@${GH[prof:$f]:-нема-золота}"; fi
        CK="prof:$f"; p1=$out1
        p2=$(timeout $T "$NYXVM_NX" --profile "$f" 2>&1 >/dev/null </dev/null | pnorm)
        if same "$p2"; then npok=$((npok+1)); else echo "❌ --profile $f"; diff <(echo "$p1") <(echo "$p2") | head -4; failed+=("--profile $f"); fi
    done
    echo "--profile: однаково $npok з $np"
    total=$((total+1))
    if [ $npok = $np ]; then pass=$((pass+1)); else fail=$((fail+1)); fi
fi

# --build: байти .nxb і тексти помилок збірки вшитого компілятора
if [ "${BUILDS:-}" = 1 ]; then
    nb=0; nbok=0
    for f in $(cd "$ROOT" && ls tests/*.nx compiler/*.nx selfhost/*.nx lib/*.nx); do
        nb=$((nb+1))
        if [ $HAVE_C = 1 ]; then
            o1=$(cd "$ROOT" && timeout $T "$NYXVM_C" --build "$f" -o "$W/b1.nxb" 2>&1; echo "[код $?]")
            o1="$o1 $( [ -f "$W/b1.nxb" ] && sha256sum < "$W/b1.nxb" | cut -c1-20)"
            out1=$o1
        else out1="@${GH[build:$f]:-нема-золота}"; fi
        CK="build:$f"
        o2=$(cd "$ROOT" && timeout $T "$NYXVM_NX" --build "$f" -o "$W/b2.nxb" 2>&1; echo "[код $?]")
        o2="$o2 $( [ -f "$W/b2.nxb" ] && sha256sum < "$W/b2.nxb" | cut -c1-20)"
        o1=$out1
        if same "$o2"; then nbok=$((nbok+1))
        else echo "❌ --build $f"; diff <(echo "$o1") <(echo "$o2") | head -4; failed+=("--build $f"); fi
        rm -f "$W/b1.nxb" "$W/b2.nxb"
    done
    echo "--build: однаково $nbok з $nb"
    total=$((total+1))
    if [ $nbok = $nb ]; then pass=$((pass+1)); else fail=$((fail+1)); fi
fi

# компілятор мови, що сам працює на nyxvm-nx (велика справжня програма)
if [ "${COMPILER:-}" = 1 ] && ! nx_have_cs; then echo "⚠️  COMPILER=1 потребує C#-nx (compiler/test_e2e.sh) - пропущено"
elif [ "${COMPILER:-}" = 1 ]; then
    files=$(cd "$ROOT" && ls tests/*.nx compiler/*.nx selfhost/*.nx lib/*.nx)
    r=$(cd "$ROOT" && NX_EXE="$NX" NYXVM="$NYXVM_NX" bash compiler/test_e2e.sh $files 2>&1)
    echo "$r" | tail -5
    k=$(echo "$r" | grep -oP 'C#: \K[0-9]+ з [0-9]+')
    a=${k%% з *}; m=${k##* з }
    total=$((total+1))
    if [ -n "$a" ] && [ "$a" = "$m" ]; then pass=$((pass+1)); else fail=$((fail+1)); failed+=("компілятор мови в nyxvm-nx: $k"); fi
fi

if [ $HAVE_C = 1 ] && [ -n "${NX_GOLDEN_WRITE:-}" ]; then
    for k in "${!NEWG[@]}"; do GH[$k]=${NEWG[$k]}; done
    mkdir -p "$(dirname "$GOLD")"
    for k in "${!GH[@]}"; do printf '%s %s\n' "$k" "${GH[$k]}"; done | LC_ALL=C sort > "$GOLD"
    echo "золото: $GOLD (${#GH[@]} відбитків)"
fi
[ $HAVE_C = 0 ] && echo "(без C nyxvm: порівняння з відбитками золота tests/golden/cref/nyxvm_equiv.txt)"
echo
echo "збіглось $pass з $total"
[ $fail -eq 0 ] || { printf '  %s\n' "${failed[@]}"; exit 1; }
