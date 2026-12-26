#!/bin/bash
# H8 крок 5 (H8_AUDIT.md): ГОЛОВНА перевірка H8 - дві реалізації фронтенду мови без .NET.
#   1. E8 (компілятор у VM, compiler/*.nx) через `nx-next build --bytecode` = `nxc --bytecode`
#      (selfhost/*.nx, нативний) на ВСІХ .nx репозиторію: байти .nxb, а якщо збірка падає -
#      текст помилки й код виходу. (Повна lib/ - NX_PATH, як у nxc --lib.)
#   2. Вшитий компілятор C nyxvm (`nyxvm --build`, той самий E8, але вшита частина lib/ і
#      віртуальні шляхи /mod, /lib у помилках): де він збирає успішно - байти = nxc.
# Замінює C#-частини selfhost/test_bytecode.sh і compiler/test_e2e.sh (там еталон - C#).
#   bash selfhost/test_frontends.sh [файли...]
#   NXC (інакше tests/common.sh: кеш/насіння), NX_NEXT (інакше збирається cmake у тимчасовій теці),
#   NYXVM (інакше збирається ${CC:-cc}; NYXVM=- - пропустити п.2)
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT" || exit 1
. tests/common.sh
nx_need_nxc || exit 1
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
export NX_NO_CACHE=1 NX_HEADLESS=1

NN="${NX_NEXT:-}"
if [ -z "$NN" ]; then
    cmake -S nxhost -B "$W/nn" -DCMAKE_BUILD_TYPE=Release >"$W/cmake.log" 2>&1 && cmake --build "$W/nn" -j4 >>"$W/cmake.log" 2>&1 ||
        { tail -20 "$W/cmake.log"; echo "❌ nx-next не зібрався"; exit 1; }
    NN="$W/nn/nx-next"
fi
VM="${NYXVM:-}"
if [ -z "$VM" ]; then
    VM="$W/nyxvm"
    "${CC:-cc}" -std=c11 -O2 -Inyxvm/include -o "$VM" nyxvm/src/*.c nyxvm/tools/nyxvm_main.c -lm || { echo "❌ nyxvm не зібралась"; exit 1; }
fi
[ "$VM" = - ] && VM=""

if [ $# -gt 0 ]; then printf '%s\n' "$@" > "$W/files"; else git -c core.quotePath=false ls-files '*.nx' | grep -v '^tests/systems/learn/\|^tools/cases/fmt/\(style\|tricky\)\.nx$' | while IFS= read -r nf; do grep -q '^// friendly-only: C# не знає' "$nf" || printf '%s\n' "$nf"; done > "$W/files"; fi
n=0; same=0; bad=(); vn=0; vsame=0; vbad=()
while IFS= read -r f; do
    n=$((n + 1))
    rm -f "$W/a.nxb" "$W/b.nxb" "$W/c.nxb"
    a=$("$NXC" --bytecode "$f" -o "$W/a.nxb" --lib "$LIB" 2>&1); ra=$?
    b=$(NX_PATH="$LIB" timeout 120 "$NN" build --bytecode "$f" -o "$W/b.nxb" 2>&1); rb=$?
    a=${a//"$W/a.nxb"/OUT}; b=${b//"$W/b.nxb"/OUT}   # у повідомленні про успіх - шлях виходу
    if [ $ra = $rb ] && [ "$a" = "$b" ] && { [ $ra != 0 ] || cmp -s "$W/a.nxb" "$W/b.nxb"; }; then
        same=$((same + 1))
    else
        bad+=("$f (nxc: код $ra, $(printf '%s' "$a" | head -c 120) | nx-next: код $rb, $(printf '%s' "$b" | head -c 120))")
    fi
    if [ -n "$VM" ] && [ $ra = 0 ] && timeout 120 "$VM" --build "$f" -o "$W/c.nxb" >/dev/null 2>&1; then
        vn=$((vn + 1))
        if cmp -s "$W/a.nxb" "$W/c.nxb"; then vsame=$((vsame + 1)); else vbad+=("$f"); fi
    fi
done < "$W/files"

echo "E8 (nx-next build) = nxc --bytecode: $same з $n (байти .nxb і тексти помилок)"
for x in "${bad[@]}"; do echo "   ❌ $x"; done
status=0; [ ${#bad[@]} = 0 ] || status=1
if [ -n "$VM" ]; then
    echo "вшитий E8 (nyxvm --build) = nxc --bytecode: $vsame з $vn (файли, які nyxvm збирає)"
    for x in "${vbad[@]}"; do echo "   ❌ $x"; done
    [ ${#vbad[@]} = 0 ] || status=1
fi
[ $status = 0 ] && echo "✅ дві реалізації фронтенду збігаються"
exit $status
