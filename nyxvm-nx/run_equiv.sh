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

if [ -z "$NYXVM_C" ]; then
    NYXVM_C="$W/nyxvm-c"
    "${CC:-cc}" -std=c11 -O2 -o "$NYXVM_C" "$ROOT"/nyxvm/src/*.c "$ROOT"/nyxvm/tools/nyxvm_main.c -lm || { echo "C nyxvm не зібралась"; exit 1; }
fi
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
        out1=$(timeout $T "$NYXVM_C" $VMOPTS "$f" 2>&1 </dev/null; echo "[код $?]")
        if [ "${ALL:-}" = 1 ] && printf '%s' "$out1" | grep -q "недоступна в nyxvm\|\[код 124\]"; then continue; fi
        out2=$(timeout $T "$NYXVM_NX" $VMOPTS "$f" 2>&1 </dev/null; echo "[код $?]")
        total=$((total+1))
        if [ "$out1" == "$out2" ]; then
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
    out1=$(timeout $T "$NYXVM_C" $VMOPTS "$b" 2>&1 </dev/null; echo "[код $?]")
    if [ "${ALL:-}" = 1 ] && printf '%s' "$out1" | grep -q "недоступна в nyxvm\|\[код 124\]"; then rm -f "$b"; continue; fi
    out2=$(timeout $T "$NYXVM_NX" $VMOPTS "$b" 2>&1 </dev/null; echo "[код $?]")
    rm -f "$b"
    total=$((total+1))
    if [ "$out1" == "$out2" ]; then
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
    out1=$(timeout $T "$NYXVM_C" "$W/g.nxb" 2>&1 </dev/null; echo "[код $?]")
    out2=$(timeout $T "$NYXVM_NX" "$W/g.nxb" 2>&1 </dev/null; echo "[код $?]")
    total=$((total+1))
    if [ "$out1" == "$out2" ]; then pass=$((pass+1))
    else echo "❌ gen_program.py $s"; diff <(echo "$out1") <(echo "$out2") | head -${DIFF_LINES:-8}; fail=$((fail+1)); failed+=("gen $s"); fi
done
[ "${GEN:-0}" -gt 0 ] && echo "gen_program.py: $GEN програм"

# зіпсовані .nxb: завантажувач і VM - чесна помилка, без падіння
if [ "${MUTATE:-0}" -gt 0 ]; then
    seeds=()
    for f in test_closures test_maps test_trycatch test_coroutines test_methods test_stdlib test_inheritance; do
        nxb "$f.nx" "$W/seed_$f.nxb" >/dev/null 2>&1 && seeds+=("$W/seed_$f.nxb")
    done
    for f in "$ROOT"/tests/fuzz/regress/nxb-*; do seeds+=("$f"); done
    for ((s = 1; s <= MUTATE; s++)); do
        python3 "$HERE/mutate_nxb.py" "${seeds[$((s % ${#seeds[@]}))]}" "$W/m.nxb" "$s"
        out1=$(timeout 5 "$NYXVM_C" "$W/m.nxb" 2>&1 </dev/null); c1=$?
        out2=$(timeout 5 "$NYXVM_NX" "$W/m.nxb" 2>&1 </dev/null); c2=$?
        total=$((total+1))
        if [ $c2 -gt 128 ] && [ $c2 != 124 ]; then echo "❌ mutate $s: nyxvm-nx упала (код $c2)"; fail=$((fail+1)); failed+=("mutate $s (падіння)")
        elif { [ $c1 = 124 ] && [ $c2 = 124 ]; } || { [ $c1 = $c2 ] && [ "$out1" == "$out2" ]; }; then pass=$((pass+1))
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
        p1=$(timeout $T "$NYXVM_C" --profile "$f" 2>&1 >/dev/null </dev/null | pnorm)
        p2=$(timeout $T "$NYXVM_NX" --profile "$f" 2>&1 >/dev/null </dev/null | pnorm)
        if [ "$p1" == "$p2" ]; then npok=$((npok+1)); else echo "❌ --profile $f"; diff <(echo "$p1") <(echo "$p2") | head -4; failed+=("--profile $f"); fi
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
        o1=$(cd "$ROOT" && timeout $T "$NYXVM_C" --build "$f" -o "$W/b1.nxb" 2>&1; echo "[код $?]")
        o2=$(cd "$ROOT" && timeout $T "$NYXVM_NX" --build "$f" -o "$W/b2.nxb" 2>&1; echo "[код $?]")
        if [ "$o1" == "$o2" ] && { { [ ! -f "$W/b1.nxb" ] && [ ! -f "$W/b2.nxb" ]; } || cmp -s "$W/b1.nxb" "$W/b2.nxb"; }; then nbok=$((nbok+1))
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

echo
echo "збіглось $pass з $total"
[ $fail -eq 0 ] || { printf '  %s\n' "${failed[@]}"; exit 1; }
