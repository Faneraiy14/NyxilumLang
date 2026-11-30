#!/bin/bash
# nyxvm-nx бібліотекою для C-господаря (H6 крок 3b): libnyxvm-nx.a з тим самим C API, що
# nyxvm/include/nyxvm.h - C-програма лінкується з нею замість nyxvm/src/*.c:
#   gcc -Inyxvm/include main.c libnyxvm-nx.a -o main
#
# 1. api.nx --obj (C# compile-native або nxc): об'єкт без _start;
# 2. objcopy: глобальними лишаються лише nyx_* - прелюдія й модулі VM (alloc, free, exit,
#    memcpy...) не перекривають libc господаря;
# 3. ar: статична бібліотека.
# Запуск: bash nyxvm-nx/build_lib.sh ВИХІДНА_ТЕКА [cs|nxc]   (NX=... - інший nx; nxc - $NXC)
set -e
D="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="${1:?вихідна тека}"; BUILD="${2:-cs}"
NX="${NX:-nx}"
mkdir -p "$OUT"
export NX_LIB="$(cd "$D/.." && pwd)/lib"
if [ "$BUILD" = nxc ]; then
    "${NXC:?NXC - шлях до зібраного nxc}" "$D/api.nx" -o "$OUT/nyxvm-nx.s" --obj --prelude "$D/../src/NyxilumLang/Native/X64Prelude.nx" >/dev/null
    as --64 "$OUT/nyxvm-nx.s" -o "$OUT/nyxvm-nx.o"
else
    "$NX" compile-native "$D/api.nx" -o "$OUT/nyxvm-nx" --target linux-x64 --obj >/dev/null
fi
objcopy --wildcard --keep-global-symbol='nyx_*' "$OUT/nyxvm-nx.o" "$OUT/nyxvm-nx-lib.o"
rm -f "$OUT/libnyxvm-nx.a"
ar rcs "$OUT/libnyxvm-nx.a" "$OUT/nyxvm-nx-lib.o"
echo "$OUT/libnyxvm-nx.a"
