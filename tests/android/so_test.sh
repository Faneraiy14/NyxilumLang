#!/bin/bash
# 5.7: nxc --so (ARM64 .so для Android). Запуск: bash tests/android/so_test.sh [ТЕКА]
# Завжди: збирає системні тести tests/systems і nx (libnx.so) як .so, перевіряє будову ELF (readelf:
# ET_DYN, AArch64, експорт nx_main, лише R_AARCH64_RELATIVE, без TEXTREL, сегменти по 16 КБ).
# Якщо є NDK (ANDROID_NDK або ~/Android/Sdk/ndk/*) і пристрій/емулятор adb (ANDROID_SERIAL) - ще й запускає
# їх через dlopen у bionic (tests/android/run.c) і звіряє вивід з tests/systems/*.expected.
# 16_sys_proc пропущено: кличе /usr/bin/env, а в Android - /system/bin/env.
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tests/common.sh"
nx_need_nxc
W="${1:-$(mktemp -d)}"
mkdir -p "$W/sys"
cd "$ROOT"
P=selfhost/prelude/X64Prelude.nx
ok=0; bad=0
fail() { bad=$((bad+1)); echo "  ПРОВАЛ $*"; }
check_elf() {
    local f="$1" h
    h=$(readelf -hldr --dyn-syms -W "$f" 2>&1)
    echo "$h" | grep -q "DYN (" || { fail "$f: не ET_DYN"; return; }
    echo "$h" | grep -q "AArch64" || { fail "$f: не AArch64"; return; }
    echo "$h" | grep -Eq "FUNC +GLOBAL .* nx_main" || { fail "$f: нема nx_main"; return; }
    echo "$h" | grep -q "TEXTREL" && { fail "$f: TEXTREL"; return; }
    if echo "$h" | grep -E "R_AARCH64_" | grep -vq "R_AARCH64_RELATIVE"; then fail "$f: інші релокації"; return; fi
    [ "$(echo "$h" | grep -E "^ +LOAD" | grep -c "0x4000$")" = 2 ] || { fail "$f: LOAD не по 16 КБ"; return; }
    ok=$((ok+1))
}
for f in tests/systems/[0-9][0-9]_*.nx; do
    b=$(basename "$f" .nx)
    [ -f tests/systems/c/$b.c ] && continue
    grep -q '^// only-linux-x64' "$f" && continue   # sys/dyn, sys/sound - лише Linux x86-64
    [ -f tests/systems/$b.expected ] || continue
    [ "$b" = 16_sys_proc ] && continue
    "$NXC" "$f" -o "$W/sys/lib$b.so" --so --prelude $P --lib lib > /dev/null
    cp tests/systems/$b.expected "$W/sys/"
    check_elf "$W/sys/lib$b.so"
done
"$NXC" tests/android/fork.nx -o "$W/libfork.so" --so --prelude $P > /dev/null
check_elf "$W/libfork.so"
NXC="$NXC" bash nxhost-nx/build.sh "$W/nx" --so-arm64 > /dev/null
check_elf "$W/nx/libnx.so"
NDK="${ANDROID_NDK:-$(ls -d "$HOME"/Android/Sdk/ndk/* 2>/dev/null | tail -1)}"
CC="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android24-clang"
if [ -x "$CC" ] && command -v adb > /dev/null && [ "$(adb get-state 2>/dev/null)" = device ]; then
    "$CC" -O1 -o "$W/run" tests/android/run.c
    D=/data/local/tmp/nxso
    adb shell "rm -rf $D; mkdir -p $D/sys $D/nx" > /dev/null
    adb push "$W/run" $D/ > /dev/null
    adb push "$W/sys/." $D/sys/ > /dev/null
    adb push "$W/nx/libnx.so" tests/android/dyn.nx $D/nx/ > /dev/null
    adb push "$W/libfork.so" $D/ > /dev/null
    adb push lib $D/nx/ > /dev/null
    for so in "$W"/sys/*.so; do
        b=$(basename "$so" .so); b=${b#lib}
        ee=$(grep -o "expect-exit: [0-9]*" tests/systems/$b.nx | cut -d' ' -f2); ee=${ee:-0}
        out=$(adb shell "mkdir $D/sys/run_$b && cd $D/sys/run_$b && NX_TEST_VAR=значення timeout 60 ../../run ../lib$b.so 'перший аргумент' two < /dev/null 2>&1; echo \"[код \$?]\"" | tr -d '\r')
        code=$(echo "$out" | tail -1); body=$(echo "$out" | sed '$d')
        if [ "$body" = "$(cat tests/systems/$b.expected)" ] && [ "$code" = "[код $ee]" ]; then ok=$((ok+1)); else fail "$b у bionic: $code (чекали $ee)"; fi
    done
    out=$(adb shell "cd $D/nx && NX_LIB=$D/nx/lib NX_PATH=$D/nx/lib timeout 60 ../run ./libnx.so dyn.nx 2>&1; echo \"[код \$?]\"" | tr -d '\r')
    exp=$'nx у Android: 6765\n{"ім\'я":"Карта","заряд":87}\n3\n42\nпривіт файл\ndiv Infinity\nҐАНОК\nпотік: 42\nt>0: True\njava: null True\n[код 0]'
    if [ "$out" = "$exp" ]; then ok=$((ok+1)); else fail "libnx.so dyn.nx: $out"; fi
    # fork: дитина виходить з кодом 7, господар бачить лише один повернений код (5)
    out=$(adb shell "cd $D && NXSO_TRACE=1 timeout 30 ./run ./libfork.so 2>&1; echo \"[код \$?]\"" | tr -d '\r')
    if [ "$out" = $'7\nгосподар: r=5\n[код 5]' ]; then ok=$((ok+1)); else fail "fork у .so: $out"; fi
    adb shell "rm -rf $D" > /dev/null
else
    echo "  (NDK або adb-пристрою нема - лише будова ELF)"
fi
echo "nxc --so (Android ARM64): $ok OK, $bad провалів"
[ $bad = 0 ]
