#!/bin/bash
# mac_build.sh ТЕКА - на Linux: Mach-O для macOS ARM64 (nxc --macho, ARM64 крок 5) - nxc, системні
# тести, div0, forms і еталони до них; запускає їх tests/a64/mac_run.sh ТЕКА на macOS.
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tests/common.sh"
nx_need_nxc
OUT="${1:?тека}"
mkdir -p "$OUT"
cd "$ROOT"
P=selfhost/prelude/X64Prelude.nx
"$NXC" selfhost/nxc.nx -o "$OUT/nxc1" --macho --prelude $P
"$NXC" selfhost/nxc.nx -o "$OUT/nxc_ref.s" --prelude $P
for f in tests/systems/[0-9][0-9]_*.nx; do
    b=$(basename "$f" .nx)
    [ -f tests/systems/c/$b.c ] && continue   # лінкується з C
    "$NXC" "$f" -o "$OUT/$b" --macho --prelude $P --lib lib
    cp tests/systems/$b.expected "$OUT/"
done
# швидкість (крок 3.24): bench.nx - на машині ARM64 поруч із bench.c від місцевого компілятора
"$NXC" tests/bench/static/bench.nx -o "$OUT/nx_bench" --macho --prelude $P
for t in div0 forms; do
    "$NXC" tests/a64/$t.nx -o "$OUT/$t" --macho --prelude $P
done
# сигнали й монотонний годинник (крок 3.23) - системний режим з sys/proc
"$NXC" tests/a64/mac_sig.nx -o "$OUT/mac_sig" --macho --prelude $P --lib lib
# GUI Cocoa (крок 3.26): міст викликів C, рантайм Objective-C, вікно AppKit
"$NXC" tests/a64/mac_cocoa.nx -o "$OUT/mac_cocoa" --macho --prelude $P --lib lib
# діагностика mac_surface (падіння в dlopen AppKit лише в nx): режим потоків / VM перед AppKit
for t in mac_bisA mac_bisB; do "$NXC" tests/a64/$t.nx -o "$OUT/$t" --macho --prelude $P --lib lib; done
W="$(mktemp -d)"
"$NXC" tests/a64/forms.nx -o "$W/fx" --elf --prelude $P
"$W/fx" > "$OUT/forms.expected"
rm -rf "$W"
NXC="$NXC" bash nxhost-nx/build.sh "$OUT/nx" --macho > /dev/null
# інструменти nx для macOS ARM64 (крок 3.25) - як в архіві релізу; arm/mac_run.sh кличе їх через NX_TOOLS
NXC="$NXC" sh tools/build_tools.sh "$OUT/tools" --macho > /dev/null
# lib/ поруч із nx - як в архіві релізу (compile-native передає nxc --lib <тека nx>/lib)
cp -R lib "$OUT/nx/lib"
# лістинг nx (адреси -> рядки AArch64) - для звітів про збої на macOS (mac_run.sh)
"$NXC" nxhost-nx/main.nx -o "$OUT/nx_lst" --macho --listing "$OUT/nx.lst" --prelude $P --lib lib && rm -f "$OUT/nx_lst"
echo "mac_build: $(ls "$OUT" | wc -l) файлів у $OUT"
