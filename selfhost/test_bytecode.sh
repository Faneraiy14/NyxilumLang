#!/bin/bash
# H2 (SELFHOST_ROADMAP): `nxc --bytecode` проти `nx build --bytecode` (C#) на всіх .nx репозиторію:
# байти .nxb або (якщо C# відмовляє) текст помилки й код виходу мають збігатися.
# Далі - санітарна перевірка: .nxb від nxc для тестів tests/nyxvm/tests.txt запускаються в nyxvm
# (якщо gcc є) і вивід звіряється з виводом .nxb від C#.
#   NX_EXE=... NXC=... bash selfhost/test_bytecode.sh [файли...]
# Без NXC nxc збирається з selfhost/nxc.nx (C#-компілятором).
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT" || exit 1
NX="${NX_EXE:-$ROOT/src/NyxilumLang/bin/Release/net10.0/Nx}"
[ -f "$NX" ] || NX="$NX.exe"
LIB="$(dirname "$NX")/lib"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
export NX_NO_CACHE=1
NXC="${NXC:-}"
if [ -z "$NXC" ]; then
    NXC="$W/nxc"
    "$NX" compile-native selfhost/nxc.nx -o "$NXC" --target linux-x64 >/dev/null || { echo "❌ selfhost/nxc.nx не зібрався"; exit 1; }
fi
if [ $# -gt 0 ]; then printf '%s\n' "$@" > "$W/files"; else git -c core.quotePath=false ls-files '*.nx' | grep -v '^tests/systems/learn/' | while IFS= read -r nf; do grep -q '^// friendly-only: C# не знає' "$nf" || printf '%s\n' "$nf"; done > "$W/files"; fi
# можливості після заморозки C# (тег cs-final) - C# збирає інакше, не звіряються (той самий список - compiler/test_e2e.sh)
KNOWN=" tests/nxhost/stdin_ended.nx tests/test_toplevel_redeclare.nx tests/test_object_layout.nx tests/test_index_literal.nx "
n=0; same=0; bad=(); known=0
while IFS= read -r f; do
    case "$KNOWN" in *" $f "*) known=$((known + 1)); continue ;; esac
    n=$((n + 1))
    rm -f "$W/ref.nxb" "$W/got.nxb"
    ref=$("$NX" build --bytecode "$f" -o "$W/ref.nxb" 2>&1); rc=$?
    got=$("$NXC" --bytecode "$f" -o "$W/got.nxb" --lib "$LIB" 2>&1); gc=$?
    # у повідомленні про успіх - шлях виходу, він різний
    ref=${ref//"$W/ref.nxb"/OUT}; got=${got//"$W/got.nxb"/OUT}
    if [ $rc = $gc ] && [ "$ref" = "$got" ] && { [ $rc != 0 ] || cmp -s "$W/ref.nxb" "$W/got.nxb"; }; then
        same=$((same + 1))
    else
        bad+=("$f")
    fi
done < "$W/files"
echo "nxc --bytecode = C#: $same з $n (ще $known - можливості після заморозки C#, не звіряються)"
for f in "${bad[@]}"; do echo "   ❌ $f"; done
status=0; [ ${#bad[@]} = 0 ] || status=1

# запуск у nyxvm (як tests/nyxvm/run_nyxvm.sh): .nxb від nxc у nyxvm == .nxb від C# у C#-VM;
# .nxb кладеться поруч із .nx (відносні шляхи ті самі) і одразу прибирається
if [ $# = 0 ] && command -v gcc >/dev/null; then
    gcc -std=c11 -O2 -Inyxvm/include -o "$W/nyxvm" nyxvm/src/*.c nyxvm/tools/nyxvm_main.c -lm || { echo "❌ nyxvm не зібрався"; exit 1; }
    export NX_HEADLESS=1
    vn=0; vok=0; vbad=()
    cd "$ROOT/tests" || exit 1
    for f in $(grep -v '^#' "$ROOT/tests/nyxvm/tests.txt" | tr -d '\r'); do
        [ -n "$f" ] || continue
        vn=$((vn + 1))
        b="${f%.nx}.h2cs.nxb"; g="${f%.nx}.h2nxc.nxb"
        "$NX" build --bytecode "$f" -o "$b" >/dev/null 2>&1
        "$NXC" --bytecode "$f" -o "$g" --lib "$LIB" >/dev/null 2>&1
        r1=$(timeout 60 "$NX" "$b" 2>&1 </dev/null; echo "[код $?]")
        r2=$(timeout 60 "$W/nyxvm" "$g" 2>&1 </dev/null; echo "[код $?]")
        rm -f "$b" "$g"
        if [ "$r1" = "$r2" ]; then vok=$((vok + 1)); else vbad+=("$f"); fi
    done
    cd "$ROOT" || exit 1
    echo "nyxvm з .nxb від nxc = C#-VM з .nxb від C# (tests/nyxvm/tests.txt): $vok з $vn"
    for f in "${vbad[@]}"; do echo "   ❌ $f"; done
    [ ${#vbad[@]} = 0 ] || status=1
fi
exit $status
