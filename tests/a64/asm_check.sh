#!/bin/bash
# asm_check.sh - асемблер AArch64 у nxc (selfhost/asm_a64.nx, Етап 3, ARM64 крок 1):
#   1) enc.s: увесь .text побайтово як у aarch64-linux-gnu-as (усі форми інструкцій, переходи,
#      літерали, вирівнювання);
#      .data (escape-и .ascii, заповнювачі) - теж як у GNU as; bad.txt - хибні рядки відкидаються;
#   2) hello.s: наш статичний ELF ARM64 у qemu-aarch64 - вивід і код як у зібраного GNU as + ld.
# Потрібні binutils-aarch64-linux-gnu і qemu-user (нема - пропуск). Запуск: bash tests/a64/asm_check.sh
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tests/common.sh"
for t in aarch64-linux-gnu-as aarch64-linux-gnu-ld aarch64-linux-gnu-objcopy qemu-aarch64; do
    command -v $t >/dev/null || { echo "a64: нема $t - пропущено"; exit 0; }
done
nx_need_nxc || exit 1
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
cd "$ROOT/tests/a64"
fail=0
aarch64-linux-gnu-as enc.s -o "$W/enc.o" && aarch64-linux-gnu-objcopy -O binary -j .text "$W/enc.o" "$W/gnu.bin" || exit 1
if ! "$NXC" --asm enc.s -o "$W/enc" --elf --arch arm64; then echo "❌ enc.s не асемблювався"; exit 1; fi
L=$(stat -c %s "$W/gnu.bin" 2>/dev/null || wc -c < "$W/gnu.bin")
tail -c +4097 "$W/enc" | head -c "$L" > "$W/our.bin"
if cmp -s "$W/gnu.bin" "$W/our.bin"; then
    echo "✅ enc.s: .text ($L байт, $(grep -c '^    [a-z]' enc.s) інструкцій) побайтово як у GNU as"
else
    echo "❌ enc.s: кодування відрізняється"; cmp -l "$W/gnu.bin" "$W/our.bin" | head -5; fail=1
fi
# .data (escape-и, заповнювачі, вирівнювання): зсув і розмір - з другого заголовка програми
aarch64-linux-gnu-objcopy -O binary -j .data "$W/enc.o" "$W/gnu.dat"
DO=$(od -An -t u8 -j 128 -N 8 "$W/enc" | tr -d ' ')
DL=$(od -An -t u8 -j 160 -N 8 "$W/enc" | tr -d ' ')
tail -c +$((DO + 1)) "$W/enc" | head -c "$DL" > "$W/our.dat"
if cmp -s "$W/gnu.dat" "$W/our.dat"; then
    echo "✅ enc.s: .data ($DL байт) побайтово як у GNU as"
else
    echo "❌ enc.s: .data відрізняється"; cmp -l "$W/gnu.dat" "$W/our.dat" | head -5; fail=1
fi
# bad.txt: кожен рядок мусить відкинути і GNU as, і наш асемблер (а не мовчки дати хибні біти);
# рядок з «!» - відкидаємо лише ми (свідоме обмеження: GNU приймає)
nb=0; bb=0
while IFS= read -r ln; do
    only=0
    case "$ln" in "!"*) only=1; ln="${ln#!}";; esac
    printf '_start:\n    %s\n' "$ln" > "$W/b.s"
    nb=$((nb + 1))
    if "$NXC" --asm "$W/b.s" -o "$W/b" --elf --arch arm64 >"$W/b.err" 2>&1; then
        echo "❌ bad.txt: прийнято «$ln»"; bb=$((bb + 1))
    elif [ $only = 0 ] && aarch64-linux-gnu-as "$W/b.s" -o "$W/b.o" 2>/dev/null; then
        echo "❌ bad.txt: GNU as приймає «$ln» (позначити «!» або прибрати)"; bb=$((bb + 1))
    fi
done < bad.txt
if [ $bb = 0 ]; then echo "✅ bad.txt: $nb хибних рядків відкинуто"; else fail=1; fi
"$NXC" --asm hello.s -o "$W/hello" --elf --arch arm64 || { echo "❌ hello.s не асемблювався"; exit 1; }
aarch64-linux-gnu-as hello.s -o "$W/h.o" && aarch64-linux-gnu-ld "$W/h.o" -o "$W/hg" || exit 1
qemu-aarch64 "$W/hello" > "$W/o1"; c1=$?
qemu-aarch64 "$W/hg" > "$W/o2"; c2=$?
if [ $c1 = $c2 ] && cmp -s "$W/o1" "$W/o2" && [ -s "$W/o1" ]; then
    echo "✅ hello.s: наш ELF ARM64 у qemu-aarch64 - вивід і код ($c1) як у GNU as + ld"
else
    echo "❌ hello.s: вивід/код не ті ($c1 / $c2)"; diff "$W/o2" "$W/o1" | head; fail=1
fi
exit $fail
