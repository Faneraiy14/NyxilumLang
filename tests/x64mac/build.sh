#!/bin/bash
# x64mac/build.sh ТЕКА - на Linux: Mach-O для macOS на Intel (nxc --macho --arch x64, Етап 4 крок 4.4) - nxc,
# системні тести, div0, forms, mac_sig і еталони до них; запускає їх tests/x64mac/run.sh ТЕКА на macOS Intel.
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tests/common.sh"
nx_need_nxc
OUT="${1:?тека}"
mkdir -p "$OUT"
cd "$ROOT"
P=selfhost/prelude/X64Prelude.nx
M="--macho --arch x64"
"$NXC" selfhost/nxc.nx -o "$OUT/nxc1" $M --prelude $P
"$NXC" selfhost/nxc.nx -o "$OUT/nxc_ref.s" --prelude $P
for f in tests/systems/[0-9][0-9]_*.nx; do
    b=$(basename "$f" .nx)
    [ -f tests/systems/c/$b.c ] && continue   # лінкується з C
    grep -q '^// only-linux-x64' "$f" && continue   # sys/dyn, sys/sound - лише Linux x86-64
    "$NXC" "$f" -o "$OUT/$b" $M --prelude $P --lib lib
    cp tests/systems/$b.expected "$OUT/"
done
for t in div0 forms; do
    "$NXC" tests/a64/$t.nx -o "$OUT/$t" $M --prelude $P
done
"$NXC" tests/a64/mac_sig.nx -o "$OUT/mac_sig" $M --prelude $P --lib lib
W="$(mktemp -d)"
"$NXC" tests/a64/forms.nx -o "$W/fx" --elf --prelude $P
"$W/fx" > "$OUT/forms.expected"
rm -rf "$W"
# GUI Cocoa: міст викликів C (SysV), рантайм Objective-C, вікно AppKit
"$NXC" tests/a64/mac_cocoa.nx -o "$OUT/mac_cocoa" $M --prelude $P --lib lib
# nx (nxhost-nx) і інструменти для macOS Intel - як в архіві релізу; run.sh кличе їх через NX_TOOLS
NXC="$NXC" bash nxhost-nx/build.sh "$OUT/nx" --macho-x64 > /dev/null
NXC="$NXC" sh tools/build_tools.sh "$OUT/tools" --macho-x64 > /dev/null
cp -R lib "$OUT/nx/lib"
# лістинг nxc (адреси -> рядки) - для звітів про збої на macOS
"$NXC" selfhost/nxc.nx -o "$OUT/nxc_lst" $M --listing "$OUT/nxc.lst" --prelude $P && rm -f "$OUT/nxc_lst"
echo "x64mac/build: $(ls "$OUT" | wc -l) файлів у $OUT"
