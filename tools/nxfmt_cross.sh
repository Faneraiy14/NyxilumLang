#!/usr/bin/env bash
# H7: `nx format` (C#) = tools/nxfmt.nx (зібраний nxc) побайтово й за кодом виходу
# на всіх tests/*.nx, lib/*.nx, programs/*.nx, tests/*/*.nx, selfhost/*.nx, compiler/*.nx,
# tools/*.nx і крайніх випадках з tools/cases/fmt/ (+ неіснуючий файл).
#   NX=шлях/до/Nx NXC=шлях/до/nxc tools/nxfmt_cross.sh [файли...]
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
: "${NX:?NX - шлях до C# Nx}"
: "${NXC:?NXC - шлях до nxc}"
export NX_NO_CACHE=1 NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}"
T=${TMPDIR:-/tmp}/nxfmt_cross.$$
mkdir -p "$T"
trap 'rm -rf "$T"' EXIT
"$NXC" tools/nxfmt.nx -o "$T/nxfmt" --elf >/dev/null || { echo "nxc не зібрав nxfmt"; exit 1; }
if [ $# -gt 0 ]; then FILES=("$@"); else
  FILES=(tests/*.nx lib/*.nx programs/*.nx tests/*/*.nx selfhost/*.nx compiler/*.nx tools/*.nx tools/cases/fmt/*.nx "$T/немає.nx")
fi
ok=0; bad=0
for f in "${FILES[@]}"; do
  [ -e "$f" ] || [ "$f" = "$T/немає.nx" ] || continue
  timeout 60 "$NX" format "$f" > "$T/a" 2>/dev/null; ca=$?
  timeout 60 "$T/nxfmt" "$f" > "$T/b" 2>/dev/null; cb=$?
  if [ $ca = $cb ] && cmp -s "$T/a" "$T/b"; then ok=$((ok+1)); else
    bad=$((bad+1)); echo "РІЗНИЦЯ: $f (код $ca/$cb)"; diff "$T/a" "$T/b" | head -5
  fi
done
echo "nxfmt: $ok однакових, $bad різних"
[ $bad = 0 ]
