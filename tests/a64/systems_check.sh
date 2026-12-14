#!/bin/bash
# systems_check.sh - кодогенерація nxc для AArch64 (Етап 3, ARM64 крок 2, selfhost/x86_a64.nx):
#   1) tests/systems/NN_*.nx: `nxc ... --elf --arch arm64`, запуск у qemu-aarch64 - вивід і код
#      виходу побайтово як .expected (ті самі, що для x86-64);
#   2) nxc, зібраний для ARM64, у qemu дає той самий .s, що й x86-nxc, і збирає сам себе для ARM64
#      до побайтово того самого ELF (фіксована точка);
#   3) div0.nx: ділення на нуль - SIGFPE (код 136), як у x86;
#   4) forms.nx: рідкісні форми (int + ptr, float32 %, атомарні...) - вивід = x86.
# Потрібен qemu-user (нема - пропуск). Запуск: bash tests/a64/systems_check.sh
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tests/common.sh"
command -v qemu-aarch64 >/dev/null || { echo "a64: нема qemu-aarch64 - пропущено"; exit 0; }
nx_need_nxc || exit 1
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
PRE="$ROOT/selfhost/prelude/X64Prelude.nx"
fail=0
cd "$ROOT/tests/systems"
# двічі: без -O і з -O (вбудовування, peephole - ARM64 перекладає вже оптимізований x86-текст)
for OPT in "" "-O"; do
pass=0; bad=""
for f in [0-9]*.nx; do
    b=${f%.nx}
    [ -f "$b.expected" ] || continue
    grep -q '^// only-linux-x64' "$f" && continue   # sys/dyn, sys/sound - лише Linux x86-64
    want=$(grep -oP '^// expect-exit: \K[0-9]+' "$f"); want=${want:-0}
    if ! "$NXC" "$f" --prelude "$PRE" --lib "$ROOT/lib" -o "$W/$b" --elf --arch arm64 $OPT > "$W/$b.cerr" 2>&1; then
        bad="$bad $b(компіляція: $(head -c 200 "$W/$b.cerr"))"; continue
    fi
    mkdir -p "$W/run_$b$OPT"
    (cd "$W/run_$b$OPT" && NX_TEST_VAR=значення timeout 120 qemu-aarch64 "$W/$b" "перший аргумент" two) > "$W/$b.out" 2>&1 < /dev/null; c=$?
    if [ "$c" = "$want" ] && cmp -s "$b.expected" "$W/$b.out"; then
        pass=$((pass + 1))
    else
        bad="$bad $b(код $c)"; diff "$b.expected" "$W/$b.out" | head -5
    fi
done
if [ -z "$bad" ]; then
    echo "✅ системні тести на ARM64 (qemu-aarch64) ${OPT:-без -O}: $pass - вивід і код як .expected"
else
    echo "❌ системні тести на ARM64 ${OPT:-без -O}:$bad"; fail=1
fi
done
cd "$ROOT/selfhost"
if "$NXC" nxc.nx -o "$W/nxc_a" --elf --arch arm64 --prelude prelude/X64Prelude.nx &&
   timeout 600 qemu-aarch64 "$W/nxc_a" nxc.nx -o "$W/a.s" --prelude prelude/X64Prelude.nx &&
   "$NXC" nxc.nx -o "$W/x.s" --prelude prelude/X64Prelude.nx && cmp -s "$W/a.s" "$W/x.s" &&
   timeout 600 qemu-aarch64 "$W/nxc_a" nxc.nx -o "$W/nxc_a2" --elf --arch arm64 --prelude prelude/X64Prelude.nx &&
   cmp -s "$W/nxc_a" "$W/nxc_a2"; then
    echo "✅ nxc на ARM64: .s = x86-nxc, збирає сам себе для ARM64 побайтово ($(stat -c %s "$W/nxc_a") байт)"
else
    echo "❌ nxc на ARM64: самозбирання не зійшлося"; fail=1
fi
"$NXC" "$ROOT/tests/a64/div0.nx" --prelude "$PRE" -o "$W/dz" --elf --arch arm64 || exit 1
c=$(qemu-aarch64 "$W/dz" 2>/dev/null > "$W/dz.out"; echo $?) 2>/dev/null
if [ $c = 136 ] && [ "$(cat "$W/dz.out")" = "3" ]; then
    echo "✅ div0: SIGFPE (136), як у x86"
else
    echo "❌ div0: код $c"; fail=1
fi
"$NXC" "$ROOT/tests/a64/forms.nx" --prelude "$PRE" -o "$W/fx" --elf || exit 1
"$NXC" "$ROOT/tests/a64/forms.nx" --prelude "$PRE" -o "$W/fa" --elf --arch arm64 || exit 1
"$W/fx" > "$W/fx.out" 2>&1
if qemu-aarch64 "$W/fa" 2>&1 | cmp -s - "$W/fx.out"; then
    echo "✅ forms: вивід на ARM64 = x86 ($(wc -l < "$W/fx.out") рядків)"
else
    echo "❌ forms: вивід на ARM64 відрізняється від x86"; fail=1
fi
exit $fail
