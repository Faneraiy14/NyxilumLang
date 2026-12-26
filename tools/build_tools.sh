#!/bin/sh
# H8 крок 11: зібрати інструменти нового nx у теку (типово nxhost/build/tools/ - поруч із nx-next):
#   nxfmt nxlint nxcheck nxpkg nxrepl (nxc, системний діалект) + сам nxc і prelude/ для compile-native,
#   update-self.nx (скрипт для `nx update-self`).
#   sh tools/build_tools.sh [тека] [--pe | --arm64 | --macho | --macho-x64]
#     --pe - Windows .exe, --arm64 - Linux ARM64 ELF, --macho - macOS ARM64 (крок 3.25), --macho-x64 - macOS Intel
#     (крок 4.4); усе збирає
#     той самий Linux-nxc, на машині користувача компілятора-господаря не треба.
# nxc - tests/common.sh (кеш/насіння).
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=${1:-$ROOT/nxhost/build/tools}
PE=""; [ "${2:-}" = --pe ] && PE=1
# ARM64: формат виходу для nxc (той самий x86-текст, перекладений у AArch64)
A64=""
case "${2:-}" in --arm64) A64="--elf --arch arm64" ;; --macho) A64="--macho" ;; --macho-x64) A64="--macho --arch x64" ;; esac
. "$ROOT/tests/common.sh"
nx_need_nxc
mkdir -p "$OUT/prelude"
cd "$ROOT"
# Windows - ті самі інструменти (13.12: «спроба» в util.nx - toolTry, без fork: той самий exe з --nx-try)
TOOLS="nxfmt nxlint nxcheck nxpkg nxrepl"
for t in $TOOLS; do
    if [ -n "$PE" ]; then "$NXC" tools/$t.nx -o "$OUT/$t.exe" --pe --target windows-x64 >/dev/null
    elif [ -n "$A64" ]; then "$NXC" tools/$t.nx -o "$OUT/$t" $A64 >/dev/null
    else "$NXC" tools/$t.nx -o "$OUT/$t" --elf >/dev/null; fi
done
if [ -n "$PE" ]; then "$NXC" selfhost/nxc.nx -o "$OUT/nxc.exe" --pe --target windows-x64 >/dev/null
elif [ -n "$A64" ]; then "$NXC" selfhost/nxc.nx -o "$OUT/nxc" $A64 >/dev/null
else cp "$NXC" "$OUT/nxc"; chmod +x "$OUT/nxc"; fi
cp selfhost/prelude/X64Prelude.nx selfhost/prelude/X64WinPrelude.nx selfhost/prelude/X64Check.nx selfhost/prelude/X64Contract.nx "$OUT/prelude/"
# nx update-self - скрипт мови (виконує сам nx), однаковий для всіх ОС
cp tools/update-self.nx "$OUT/"
# nx learn - скрипт і завдання курсу (без розв'язків: вони лише в tests/learn)
cp tools/learn.nx "$OUT/"
rm -rf "$OUT/learn"
cp -r tools/learn "$OUT/learn"
echo "інструменти: $OUT"
