#!/bin/bash
# nyxvm-nx бібліотекою для C-господаря (H6 крок 3b): libnyxvm-nx.a з тим самим C API, що
# nyxvm/include/nyxvm.h - C-програма лінкується з нею замість nyxvm/src/*.c:
#   gcc -Inyxvm/include main.c libnyxvm-nx.a -o main
#
# 1. api.nx --obj (nxc + as; або C# compile-native): об'єкт без _start;
# 2. objcopy: глобальними лишаються лише nyx_* - прелюдія й модулі VM (alloc, free, exit,
#    memcpy...) не перекривають libc господаря;
# 3. ar: статична бібліотека.
# Запуск: bash nyxvm-nx/build_lib.sh ВИХІДНА_ТЕКА [nxc|cs]   (типово nxc - $NXC або з насіння, tests/common.sh;
#         cs - C#-nx, NX=... - інший nx)
set -e
D="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="${1:?вихідна тека}"; BUILD="${2:-nxc}"
ROOT="$(cd "$D/.." && pwd)"
. "$ROOT/tests/common.sh"
mkdir -p "$OUT"
export NX_LIB="$LIB"
if [ "$BUILD" = nxc ]; then
    nx_need_nxc
    "$NXC" "$D/api.nx" -o "$OUT/nyxvm-nx.s" --obj --prelude "$PRELUDE" --lib "$LIB" >/dev/null
    as --64 "$OUT/nyxvm-nx.s" -o "$OUT/nyxvm-nx.o"
else
    "${NX:-nx}" compile-native "$D/api.nx" -o "$OUT/nyxvm-nx" --target linux-x64 --obj >/dev/null
fi
objcopy --wildcard --keep-global-symbol='nyx_*' "$OUT/nyxvm-nx.o" "$OUT/nyxvm-nx-lib.o"
rm -f "$OUT/libnyxvm-nx.a"
ar rcs "$OUT/libnyxvm-nx.a" "$OUT/nyxvm-nx-lib.o"
echo "$OUT/libnyxvm-nx.a"
