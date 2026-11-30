#!/bin/sh
# H8 крок 11: зібрати інструменти нового nx у теку (типово nxhost/build/tools/ - поруч із nx-next):
#   nxfmt nxlint nxcheck nxpkg nxrepl (nxc, системний діалект) + сам nxc і prelude/ для compile-native.
#   sh tools/build_tools.sh [тека] [--pe]     (--pe - Windows .exe, збирається тим самим Linux-nxc)
# nxc - tests/common.sh (кеш/насіння). macOS: інструментів нема (nxc не пише Mach-O).
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=${1:-$ROOT/nxhost/build/tools}
PE=""; [ "${2:-}" = --pe ] && PE=1
. "$ROOT/tests/common.sh"
nx_need_nxc
mkdir -p "$OUT/prelude"
cd "$ROOT"
for t in nxfmt nxlint nxcheck nxpkg nxrepl; do
    if [ -n "$PE" ]; then "$NXC" tools/$t.nx -o "$OUT/$t.exe" --pe --target windows-x64 >/dev/null
    else "$NXC" tools/$t.nx -o "$OUT/$t" --elf >/dev/null; fi
done
if [ -n "$PE" ]; then (cd selfhost && "$NXC" nxc.nx -o "$OUT/nxc.exe" --pe --target windows-x64 >/dev/null)
else cp "$NXC" "$OUT/nxc"; chmod +x "$OUT/nxc"; fi
cp selfhost/prelude/X64Prelude.nx selfhost/prelude/X64WinPrelude.nx "$OUT/prelude/"
echo "інструменти: $OUT"
