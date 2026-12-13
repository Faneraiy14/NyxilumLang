#!/bin/bash
# Компілятор на мові (compiler/) проти `nx build --bytecode` (C#) на всіх .nx
# репозиторію: байти .nxb або текст помилки збірки мають збігатися.
# Порівнюється в nyxvm (завжди) і в C#-VM (ALSO_CS=1, повільніше).
#   NX_EXE=... NYXVM=... bash compiler/test_e2e.sh [файли...]
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT" || exit 1
NX="${NX_EXE:-$ROOT/src/NyxilumLang/bin/Release/net10.0/Nx}"
[ -f "$NX" ] || NX="$NX.exe"
LIB="$(dirname "$NX")/lib"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
export NX_NO_CACHE=1
# Файли з можливостями після заморозки C# (тег cs-final): C# збирає їх інакше або не знає функції - не звіряються
# (той самий список - у selfhost/test_bytecode.sh; tests/*.nx звідси - ще й у CS_SKIP tests/run_all.sh)
#   test_toplevel_block_var.nx (12.12) - var у блоці верхнього рівня глобальна
#   tests/nxhost/stdin_ended.nx (13.12) - вбудована stdinEnded()
KNOWN=" tests/test_toplevel_block_var.nx tests/nxhost/stdin_ended.nx "
"$NX" build --bytecode compiler/cli.nx -o "$W/cli.nxb" >/dev/null || { echo "❌ compiler/cli.nx не зібрався"; exit 1; }
if [ $# -gt 0 ]; then printf '%s\n' "$@" > "$W/files"; else git -c core.quotePath=false ls-files '*.nx' > "$W/files"; fi
n=0; same=0; bad=(); known=0
while IFS= read -r f; do
    case "$KNOWN" in *" $f "*) known=$((known + 1)); continue ;; esac
    n=$((n + 1))
    if out=$("$NX" build --bytecode "$f" -o "$W/ref.nxb" 2>&1); then ref=$(od -An -v -tx1 "$W/ref.nxb" | tr -d ' \n')
    else ref="ERROR: $(printf '%s' "$out" | sed -n 's/^Помилка збірки: //p')"; fi
    # nx build запускаємо з кореня, отже відносні шляхи - від кореня
    got=$(printf '%s\n%s\n\n%s\n' "$f" "$LIB" "$ROOT" | (cd "$ROOT" && ${NYXVM:?} "$W/cli.nxb") 2>&1)
    ok=1; [ "$got" = "$ref" ] || ok=0
    if [ "${ALSO_CS:-}" = 1 ]; then
        gcs=$(printf '%s\n%s\n\n%s\n' "$f" "$LIB" "$ROOT" | "$NX" compiler/cli.nx 2>&1)
        [ "$gcs" = "$ref" ] || ok=0
    fi
    if [ $ok = 1 ]; then same=$((same + 1)); else bad+=("$f"); fi
done < "$W/files"
echo "компілятор на мові = C#: $same з $n (ще $known - можливості після заморозки C#, не звіряються)"
for f in "${bad[@]}"; do echo "   ❌ $f"; done
[ ${#bad[@]} = 0 ]
