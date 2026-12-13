#!/bin/bash
# nxhost-nx -> нативний nx (Етап 2): bash nxhost-nx/build.sh ВИХІДНА_ТЕКА [--pe | --elf-arm64 | --so-arm64 | --macho | --macho-x64] [ВЕРСІЯ]
#   ВИХІДНА_ТЕКА/nx (nx.exe з --pe; --elf-arm64 - linux-arm64 через nxc --arch arm64); компілятор - nxc ($NXC або з насіння, tests/common.sh).
#   --so-arm64 (5.7) - ВИХІДНА_ТЕКА/libnx.so для Android: вхід nx_main(argc, argv, envp), argv як у nx;
#   NX_JNI=пакет/Клас - ще міст JNI: static native int run(String[] args) (args як argv nx: "nx", скрипт, ...).
#   Версія (nx --version) - третій аргумент або NX_VERSION, типово 2.0.0-dev (як cmake -DNX_VERSION).
set -e
D="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$D/.." && pwd)"
. "$ROOT/tests/common.sh"
OUT="${1:?вихідна тека}"; FMT="${2:---elf}"; VER="${3:-${NX_VERSION:-2.0.0-dev}}"
case "$VER" in *[!0-9A-Za-z.-]*|'') echo "незрозуміла версія: $VER"; exit 1 ;; esac
mkdir -p "$OUT"
nx_need_nxc
if [ "$FMT" = --pe ]; then RID=win-x64; EXE="$OUT/nx.exe"; PRE="$ROOT/selfhost/prelude/X64WinPrelude.nx"
elif [ "$FMT" = --elf-arm64 ]; then RID=linux-arm64; EXE="$OUT/nx"; PRE="$PRELUDE"
elif [ "$FMT" = --so-arm64 ]; then RID=android-arm64; EXE="$OUT/libnx.so"; PRE="$PRELUDE"
elif [ "$FMT" = --macho ]; then RID=osx-arm64; EXE="$OUT/nx"; PRE="$PRELUDE"
elif [ "$FMT" = --macho-x64 ]; then RID=osx-x64; EXE="$OUT/nx"; PRE="$PRELUDE"
else RID=linux-x64; EXE="$OUT/nx"; PRE="$PRELUDE"; fi
# version.nx - згенерований (у .gitignore), як -DNX_VERSION у cmake
printf '// згенеровано nxhost-nx/build.sh\nvar NX_VERSION_NUM: ptr<uint8> = "%s"\nvar NX_RID: ptr<uint8> = "%s"\nvar NX_VERSION: ptr<uint8> = "Nx v%s (nyxvm)"\n' "$VER" "$RID" "$VER" > "$D/version.nx"
if [ "$FMT" = --pe ]; then TGT="--target windows-x64"; elif [ "$FMT" = --elf-arm64 ]; then FMT=--elf; TGT="--arch arm64"; elif [ "$FMT" = --so-arm64 ]; then FMT=--so; TGT=""; elif [ "$FMT" = --macho-x64 ]; then FMT=--macho; TGT="--arch x64"; else TGT=""; fi
JNI=""; [ -n "${NX_JNI:-}" ] && JNI="--jni $NX_JNI"
# -O (Q2, 11.12): регістри для дробових і peephole; NX_NO_OPT=1 - без нього (для порівняння)
OPT="-O"; [ -n "${NX_NO_OPT:-}" ] && OPT=""
"$NXC" "$D/main.nx" -o "$EXE" "$FMT" $TGT $JNI $OPT --prelude "$PRE" --lib "$ROOT/lib" || exit 1
# пакети lib/*.nx (import "webcrypto" тощо) nx шукає поруч, у <тека>/lib (або NX_PATH): посилання на lib репо,
# якщо там ще нічого нема (12.12, сесія Обрію: без нього «Пакет 'webcrypto' не знайдено»). Лише для звичайної
# збірки linux-x64: для --pe/arm64/macOS/.so теку пакують (CI: cp -r lib ВИХІД/) - посилання там завадило б
[ "$RID" = linux-x64 ] && [ ! -e "$OUT/lib" ] && ln -s "$ROOT/lib" "$OUT/lib"
echo "$EXE"
