#!/bin/sh
# Збирає nyxvm у WebAssembly для пісочниці: playground/nyxvm.wasm.
# Потрібні clang з ціллю wasm32, wasm-ld і wasi-libc (Ubuntu/Debian: apt install clang lld wasi-libc
# libclang-rt-18-dev-wasm32; або wasi-sdk - тоді WASI_SYSROOT=<wasi-sdk>/share/wasi-sysroot).
#   sh playground/build.sh
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(dirname "$HERE")
CC=${CC:-clang}
if [ -z "${WASI_SYSROOT:-}" ]; then
    if [ -f /usr/lib/wasm32-wasi/libc.a ]; then
        WASI_SYSROOT=/usr          # пакет wasi-libc з Debian/Ubuntu
    else
        echo "Не знайдено wasi-libc: задай WASI_SYSROOT" >&2
        exit 1
    fi
fi
OUT=${OUT:-$HERE/nyxvm.wasm}
# -mexec-model=reactor: модуль без main, сторінка викликає nxp_run скільки завгодно разів.
# clock() (зерно randomInt) у WASI - лише емуляцією через годинник стіни.
# Стек 8 МБ: компілятор мови рекурсивний, глибокі вирази й рекурсія скрипта.
$CC --target=wasm32-wasi --sysroot="$WASI_SYSROOT" -std=c11 -O2 -DNDEBUG -D_WASI_EMULATED_PROCESS_CLOCKS \
    -mexec-model=reactor \
    -I"$ROOT/nyxvm/include" \
    "$ROOT"/nyxvm/src/api.c "$ROOT"/nyxvm/src/gc.c "$ROOT"/nyxvm/src/value.c "$ROOT"/nyxvm/src/load.c \
    "$ROOT"/nyxvm/src/vm.c "$ROOT"/nyxvm/src/builtins.c "$ROOT"/nyxvm/src/source.c "$ROOT"/nyxvm/src/profile.c \
    "$ROOT"/nyxvm/src/share.c "$ROOT"/nyxvm/src/compiler_blob.c "$HERE/nyxvm_wasm.c" \
    -Wl,-z,stack-size=8388608 -Wl,--initial-memory=33554432 -Wl,--max-memory=1073741824 \
    -Wl,--strip-all -lwasi-emulated-process-clocks -lm -o "$OUT"
echo "зібрано: $OUT ($(wc -c < "$OUT") байт)"
