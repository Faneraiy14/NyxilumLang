#!/usr/bin/env bash
# H7: `nx format` (C#) = tools/nxfmt.nx (зібраний nxc) побайтово й за кодом виходу
# на всіх tests/*.nx, lib/*.nx, programs/*.nx, tests/*/*.nx, selfhost/*.nx, compiler/*.nx,
# tools/*.nx і крайніх випадках з tools/cases/fmt/ (+ неіснуючий файл).
#   tools/nxfmt_cross.sh [файли...]   (NXC=... - інший nxc; NX=... - C#-nx для живого еталону)
# H8: еталон C# - наживо, якщо C#-nx є, інакше золото tests/golden/nxfmt/ (NX_GOLDEN_WRITE=1 - перезаписати;
# файл, змінений після заморозки C#, дасть різницю - тоді еталоном стає сам nxfmt, див. tests/golden/README.txt)
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
export NX_NO_CACHE=1 NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}"
T=${TMPDIR:-/tmp}/nxfmt_cross.$$
mkdir -p "$T"
trap 'rm -rf "$T"' EXIT
norm() { sed "s#$T#@T@#g"; }
GOLDEN_FILTER=norm
"$NXC" tools/nxfmt.nx -o "$T/nxfmt" --elf >/dev/null || { echo "nxc не зібрав nxfmt"; exit 1; }
if [ $# -gt 0 ]; then FILES=("$@"); else
  FILES=(tests/*.nx lib/*.nx programs/*.nx tests/*/*.nx selfhost/*.nx compiler/*.nx tools/*.nx tools/cases/fmt/*.nx "$T/немає.nx")
fi
ok=0; bad=0
for f in "${FILES[@]}"; do
  [ -e "$f" ] || [ "$f" = "$T/немає.nx" ] || continue
  k="nxfmt/${f#"$T/"}"
  golden "$k" bash -c 'timeout 60 "$1" format "$2" 2>/dev/null' _ "$NX" "$f" > "$T/a"
  { timeout 60 "$T/nxfmt" "$f" 2>/dev/null; echo "[код $?]"; } | norm > "$T/b"
  if cmp -s "$T/a" "$T/b"; then ok=$((ok+1)); else
    bad=$((bad+1)); echo "РІЗНИЦЯ: $f ($(tail -1 "$T/a") / $(tail -1 "$T/b"))"; diff "$T/a" "$T/b" | head -5
  fi
done
echo "nxfmt: $ok однакових, $bad різних"
[ $bad = 0 ]
