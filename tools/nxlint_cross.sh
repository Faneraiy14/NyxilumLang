#!/usr/bin/env bash
# H7: `nx lint` (C#) = tools/nxlint.nx (зібраний nxc) побайтово й за кодом виходу
# на всіх tests/*.nx, lib/*.nx, programs/*.nx, tests/*/*.nx, selfhost/*.nx, compiler/*.nx,
# tools/*.nx і крайніх випадках з tools/cases/fmt/ і tools/cases/lint/ (+ неіснуючий файл).
#   NX=шлях/до/Nx NXC=шлях/до/nxc tools/nxlint_cross.sh [файли...]
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
: "${NX:?NX - шлях до C# Nx}"
: "${NXC:?NXC - шлях до nxc}"
export NX_NO_CACHE=1 NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}"
T=${TMPDIR:-/tmp}/nxlint_cross.$$
mkdir -p "$T"
trap 'rm -rf "$T"' EXIT
"$NXC" tools/nxlint.nx -o "$T/nxlint" --elf >/dev/null || { echo "nxc не зібрав nxlint"; exit 1; }
if [ $# -gt 0 ]; then FILES=("$@"); else
  FILES=(tests/*.nx lib/*.nx programs/*.nx tests/*/*.nx selfhost/*.nx compiler/*.nx tools/*.nx tools/cases/fmt/*.nx tools/cases/lint/*.nx "$T/немає.nx")
fi
ok=0; bad=0
for f in "${FILES[@]}"; do
  [ -e "$f" ] || [ "$f" = "$T/немає.nx" ] || continue
  timeout 60 "$NX" lint "$f" > "$T/a" 2>/dev/null; ca=$?
  timeout 60 "$T/nxlint" "$f" > "$T/b" 2>/dev/null; cb=$?
  if [ $ca = $cb ] && cmp -s "$T/a" "$T/b"; then ok=$((ok+1)); else
    bad=$((bad+1)); echo "РІЗНИЦЯ: $f (код $ca/$cb)"; diff "$T/a" "$T/b" | head -5
  fi
done
echo "nxlint: $ok однакових, $bad різних"
[ $bad = 0 ]
