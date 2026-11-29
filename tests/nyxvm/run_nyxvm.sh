#!/bin/bash
# ============================================================
# run_nyxvm.sh — Фаза E2 (EMBED_ROADMAP.md): кожен тест зі списку
# tests/nyxvm/tests.txt компілюється в .nxb (nx build --bytecode) і
# виконується двічі — C#-VM (nx f.nxb) і nyxvm на C. Вивід (stdout+stderr)
# і код виходу мають збігатися ПОБАЙТОВО.
#
# Запуск:  bash tests/nyxvm/run_nyxvm.sh
#   NX_EXE  — шлях до nx (типово Release-збірка net10.0)
#   NYXVM   — шлях до готової nyxvm; без нього скрипт сам збирає її
#             компілятором ${CC:-cc} (чистий C11)
#   SOURCE=1 — nyxvm запускає сам .nx (вшитий компілятор, Фаза E8),
#             а не .nxb від C#
# ============================================================

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TESTS_DIR="$(cd "$HERE/.." && pwd)"
ROOT="$(cd "$TESTS_DIR/.." && pwd)"
EXE="${NX_EXE:-$ROOT/src/NyxilumLang/bin/Release/net10.0/Nx}"
if [ ! -f "$EXE" ] && [ -f "$EXE.exe" ]; then EXE="$EXE.exe"; fi
if [ ! -f "$EXE" ]; then echo "Не знайдено nx: $EXE"; exit 1; fi

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
if [ -z "$NYXVM" ]; then
    NYXVM="$TMP/nyxvm"
    "${CC:-cc}" -std=c11 -O2 -Wall -Wextra -Wpedantic -I"$ROOT/nyxvm/include" -o "$NYXVM" \
        "$ROOT"/nyxvm/src/*.c "$ROOT"/nyxvm/tools/nyxvm_main.c -lm || { echo "nyxvm не зібралась"; exit 1; }
fi

export NX_HEADLESS=1
T=${NX_TIMEOUT:-30}
cd "$TESTS_DIR" || exit 1
pass=0; fail=0; failed=()
for f in $(grep -v '^#' "$HERE/tests.txt" | tr -d '\r'); do
    [ -n "$f" ] || continue
    b="${f%.nx}.nxb"    # поруч із .nx: відносні шляхи ті самі
    if ! "$EXE" build --bytecode "$f" -o "$b" >"$TMP/build.log" 2>&1; then
        echo "❌ $f — не скомпілювався: $(head -c 300 "$TMP/build.log")"
        fail=$((fail+1)); failed+=("$f"); continue
    fi
    out1=$(timeout $T "$EXE" "$b" 2>&1 </dev/null; echo "[код $?]")
    if [ "${SOURCE:-}" = 1 ]; then src="$f"; else src="$b"; fi
    out2=$(timeout $T "$NYXVM" "$src" 2>&1 </dev/null; echo "[код $?]")
    rm -f "$b"
    if [ "$out1" == "$out2" ]; then
        echo "✅ $f"; pass=$((pass+1))
    else
        echo "❌ $f — вивід різний (< C#-VM, > nyxvm):"
        diff <(echo "$out1") <(echo "$out2") | head -12
        fail=$((fail+1)); failed+=("$f")
    fi
done

echo
echo "nyxvm = C#-VM: $pass, різне: $fail"
[ $fail -eq 0 ] || { printf '  %s\n' "${failed[@]}"; exit 1; }
