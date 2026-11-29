#!/bin/bash
# ============================================================
# compiler/test_codegen.sh - Фаза E8 (EMBED_ROADMAP.md): компілятор на мові
# (compiler/codegen.nx + nxbfile.nx + modules.nx) має давати .nxb, побайтово
# однаковий з `nx build --bytecode`, під ОБОМА рантаймами: C#-VM і nyxvm.
# Помилка збірки - той самий текст, що nx друкує після "Помилка збірки: ".
#
# Запуск:  bash compiler/test_codegen.sh [файл.nx ...]
#   NX_EXE - nx (типово Release-збірка net10.0)
#   NYXVM  - готова nyxvm (без неї збирається cmake у WORK)
#   WORK   - тимчасова тека (типово mktemp -d)
#   ONLY   - "cs" або "nyxvm", щоб ганяти один рантайм
# ============================================================

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
EXE="${NX_EXE:-$ROOT/src/NyxilumLang/bin/Release/net10.0/Nx}"
EXE_DIR="$(cd "$(dirname "$EXE")" && pwd)"
WORK="${WORK:-$(mktemp -d)}"
mkdir -p "$WORK"
AST="$WORK/ast"
export NX_NO_CACHE=1 NX_HEADLESS=1

if [ -z "$NYXVM" ]; then
    cmake -S "$ROOT/nyxvm" -B "$WORK/nyxvm-build" -DCMAKE_BUILD_TYPE=Release >/dev/null &&
        cmake --build "$WORK/nyxvm-build" >/dev/null || { echo "nyxvm не зібралась"; exit 1; }
    NYXVM="$WORK/nyxvm-build/nyxvm"
fi

# компілятор на мові -> .nxb для nyxvm
"$EXE" build --bytecode "$HERE/test_codegen.nx" -o "$WORK/test_codegen.nxb" >/dev/null ||
    { echo "test_codegen.nx не зібрався"; exit 1; }

# теки, де шукати модулі: стандартні + теки файлів з аргументів + NX_PATH
AST_ROOTS=("$ROOT/tests" "$ROOT/lib" "$EXE_DIR/lib" "$ROOT/compiler")
for f in "$@"; do AST_ROOTS+=("$(cd "$(dirname "$f")" && pwd)"); done
IFS=':' read -ra NXP <<< "$NX_PATH"
for d in "${NXP[@]}"; do [ -n "$d" ] && AST_ROOTS+=("$d"); done

# JSON AST усіх модулів, які можуть імпортуватись (tests/, lib/, lib поруч із nx)
echo "Генерую JSON AST..."
while IFS= read -r f; do
    full="$(cd "$(dirname "$f")" && pwd)/$(basename "$f")"
    mkdir -p "$AST$(dirname "$full")"
    if ! "$EXE" dump-ast-json "$full" >"$AST$full.json" 2>"$AST$full.err"; then
        rm -f "$AST$full.json"
    else
        rm -f "$AST$full.err"
    fi
done < <(find "${AST_ROOTS[@]}" -name '*.nx' 2>/dev/null | sort -u)

# набір тестів
if [ $# -gt 0 ]; then
    LIST=("$@")
else
    LIST=()
    while IFS= read -r f; do LIST+=("$ROOT/tests/$f"); done < <(grep -v '^#' "$ROOT/tests/nyxvm/tests.txt" | tr -d '\r' | grep .)
    for f in "$ROOT"/tests/*.nx "$ROOT/lib/vec.nx" "$HERE/test_codegen.nx"; do LIST+=("$f"); done
    while IFS= read -r f; do LIST+=("$f"); done < <(find "$ROOT/tests/nyxvm" -name '*.nx' | sort)
fi

declare -A SEEN
same_cs=0; same_vm=0; diff_cs=0; diff_vm=0; skipped=0; total=0; errcases=0
failed=()
for f in "${LIST[@]}"; do
    full="$(cd "$(dirname "$f")" && pwd)/$(basename "$f")"
    [ -n "${SEEN[$full]}" ] && continue
    SEEN[$full]=1
    json="$AST$full.json"
    if [ ! -f "$json" ]; then
        # parse error - це справа лексера/парсера, не кодогенератора
        skipped=$((skipped+1)); continue
    fi
    total=$((total+1))
    rel="${full#$ROOT/}"
    # еталон
    if out=$(cd "$(dirname "$full")" && "$EXE" build --bytecode "$full" -o "$WORK/exp.nxb" 2>&1); then
        expected=$(xxd -p "$WORK/exp.nxb" | tr -d '\n')
    else
        expected="ERROR: ${out#Помилка збірки: }"
        errcases=$((errcases+1))
    fi
    input=$(printf '%s\n%s\n%s\n%s\n%s\n' "$json" "$full" "$AST" "$EXE_DIR/lib" "$NX_PATH")
    res_line="$rel:"
    if [ "$ONLY" != "nyxvm" ]; then
        s=$(date +%s.%N)
        got=$(printf '%s' "$input" | (cd "$(dirname "$full")" && "$EXE" "$HERE/test_codegen.nx") 2>&1)
        t_cs=$(echo "$(date +%s.%N) - $s" | bc)
        if [ "$got" == "$expected" ]; then same_cs=$((same_cs+1)); res_line+=" cs=ok(${t_cs}s)"
        else diff_cs=$((diff_cs+1)); res_line+=" cs=DIFF"; failed+=("cs $rel")
            printf '%s\n' "$got" > "$WORK/got_cs_$(basename "$full").txt"; printf '%s\n' "$expected" > "$WORK/exp_$(basename "$full").txt"; fi
    fi
    if [ "$ONLY" != "cs" ]; then
        s=$(date +%s.%N)
        got=$(printf '%s' "$input" | (cd "$(dirname "$full")" && "$NYXVM" "$WORK/test_codegen.nxb") 2>&1)
        t_vm=$(echo "$(date +%s.%N) - $s" | bc)
        if [ "$got" == "$expected" ]; then same_vm=$((same_vm+1)); res_line+=" nyxvm=ok(${t_vm}s)"
        else diff_vm=$((diff_vm+1)); res_line+=" nyxvm=DIFF"; failed+=("nyxvm $rel")
            printf '%s\n' "$got" > "$WORK/got_vm_$(basename "$full").txt"; printf '%s\n' "$expected" > "$WORK/exp_$(basename "$full").txt"; fi
    fi
    echo "$res_line"
done

echo "----"
echo "Файлів: $total (з них помилок збірки: $errcases), пропущено (parse error): $skipped"
[ "$ONLY" != "nyxvm" ] && echo "C#-VM: однакових $same_cs, різних $diff_cs"
[ "$ONLY" != "cs" ] && echo "nyxvm: однакових $same_vm, різних $diff_vm"
for x in "${failed[@]}"; do echo "  DIFF: $x"; done
echo "Робоча тека: $WORK"
[ ${#failed[@]} -eq 0 ]
