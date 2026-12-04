#!/usr/bin/env bash
# H7: `nx lint` (C#) = tools/nxlint.nx (зібраний nxc) побайтово й за кодом виходу
# на всіх tests/*.nx, lib/*.nx, programs/*.nx, tests/*/*.nx, selfhost/*.nx, compiler/*.nx,
# tools/*.nx і крайніх випадках з tools/cases/fmt/ і tools/cases/lint/ (+ неіснуючий файл).
#   tools/nxlint_cross.sh [файли...]   (NXC=... - інший nxc; NX=... - C#-nx для живого еталону)
# H8: еталон C# - наживо, якщо C#-nx є, інакше золото tests/golden/nxlint/ (NX_GOLDEN_WRITE=1 - перезаписати;
# файл, змінений після заморозки C#, дасть різницю - тоді еталоном стає сам nxlint, див. tests/golden/README.txt)
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
export NX_NO_CACHE=1 NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}"
T=${TMPDIR:-/tmp}/nxlint_cross.$$
mkdir -p "$T"
trap 'rm -rf "$T"' EXIT
norm() { sed "s#$T#@T@#g"; }
GOLDEN_FILTER=norm
"$NXC" tools/nxlint.nx -o "$T/nxlint" --elf >/dev/null || { echo "nxc не зібрав nxlint"; exit 1; }
if [ $# -gt 0 ]; then FILES=("$@"); else
  FILES=(tests/*.nx lib/*.nx programs/*.nx tests/*/*.nx selfhost/*.nx compiler/*.nx tools/*.nx tools/cases/fmt/*.nx tools/cases/lint/*.nx "$T/немає.nx")
fi
ok=0; bad=0
for f in "${FILES[@]}"; do
  [ -e "$f" ] || [ "$f" = "$T/немає.nx" ] || continue
  k="nxlint/${f#"$T/"}"
  golden "$k" bash -c 'timeout 60 "$1" lint "$2" 2>/dev/null' _ "$NX" "$f" > "$T/a"
  { timeout 60 "$T/nxlint" "$f" 2>/dev/null; echo "[код $?]"; } | norm > "$T/b"
  if cmp -s "$T/a" "$T/b"; then ok=$((ok+1)); else
    bad=$((bad+1)); echo "РІЗНИЦЯ: $f ($(tail -1 "$T/a") / $(tail -1 "$T/b"))"; diff "$T/a" "$T/b" | head -5
  fi
done
echo "nxlint: $ok однакових, $bad різних"
[ $bad = 0 ]
