#!/bin/bash
# arm_build.sh ТЕКА - на Linux x86-64: ELF ARM64 (nxc --arch arm64, ARM64 крок 2) - nxc, системні
# тести, div0, forms з еталонами і nx для linux-arm64; запускає їх tests/a64/arm_run.sh ТЕКА на
# справжньому ARM64 (CI job linux-arm64).
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tests/common.sh"
nx_need_nxc
OUT="${1:?тека}"
mkdir -p "$OUT"
cd "$ROOT"
P=selfhost/prelude/X64Prelude.nx
"$NXC" selfhost/nxc.nx -o "$OUT/nxc1" --elf --arch arm64 --prelude $P
"$NXC" selfhost/nxc.nx -o "$OUT/nxc_ref.s" --prelude $P
for f in tests/systems/[0-9][0-9]_*.nx; do
    b=$(basename "$f" .nx)
    [ -f tests/systems/c/$b.c ] && continue   # лінкується з C
    grep -q '^// only-linux-x64' "$f" && continue   # sys/dyn, sys/sound - лише Linux x86-64
    "$NXC" "$f" -o "$OUT/$b" --elf --arch arm64 --prelude $P --lib lib
    cp tests/systems/$b.expected "$OUT/"
    # ще й з -O (вбудовування, peephole): на справжньому ARM64 - слабкий порядок пам'яті, якого нема в qemu
    "$NXC" "$f" -o "$OUT/${b}_O" --elf --arch arm64 -O --prelude $P --lib lib
    cp tests/systems/$b.expected "$OUT/${b}_O.expected"
done
# швидкість (крок 3.24): bench.nx - на машині ARM64 поруч із bench.c від місцевого компілятора
"$NXC" tests/bench/static/bench.nx -O -o "$OUT/nx_bench" --elf --arch arm64 --prelude $P
for t in div0 forms; do
    "$NXC" tests/a64/$t.nx -o "$OUT/$t" --elf --arch arm64 --prelude $P
done
W="$(mktemp -d)"
"$NXC" tests/a64/forms.nx -o "$W/fx" --elf --prelude $P
"$W/fx" > "$OUT/forms.expected"
rm -rf "$W"
NXC="$NXC" bash nxhost-nx/build.sh "$OUT/nx" --elf-arm64 > /dev/null
# nyxvm - для гарячих циклів зі стресом збирача (NX_GC_STRESS=3)
"$NXC" nyxvm-nx/nyxvm.nx -O -o "$OUT/nyxvm" --elf --arch arm64 --prelude $P --lib lib
# інструменти nx для ARM64 Linux (крок 3.25) - як в архіві релізу; arm/mac_run.sh кличе їх через NX_TOOLS
NXC="$NXC" sh tools/build_tools.sh "$OUT/tools" --arm64 > /dev/null
# lib/ поруч із nx - як в архіві релізу (compile-native передає nxc --lib <тека nx>/lib)
cp -R lib "$OUT/nx/lib"
echo "arm_build: $(ls "$OUT" | wc -l) файлів у $OUT"
