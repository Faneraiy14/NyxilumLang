#!/bin/bash
# ============================================================
# run_nyxvm.sh — Фаза E2 (EMBED_ROADMAP.md): кожен тест зі списку
# tests/nyxvm/tests.txt компілюється в .nxb (nxc --bytecode, tests/common.sh) і
# виконується nyxvm на C; вивід (stdout+stderr) і код виходу мають ПОБАЙТОВО
# збігатися з C#-VM (nx f.nxb) — наживо, якщо C#-nx є, інакше з золотом
# tests/golden/nyxvm/ (H8: .NET не потрібен; NX_USE_GOLDEN=1 — золото навіть з C#).
#
# Запуск:  bash tests/nyxvm/run_nyxvm.sh
#   NX_EXE  — шлях до C#-nx (типово Release-збірка net10.0, якщо є)
#   NYXVM   — шлях до готової nyxvm; без нього скрипт сам збирає її
#             компілятором ${CC:-cc} (чистий C11)
#   SOURCE=1 — nyxvm запускає сам .nx (вшитий компілятор, Фаза E8),
#             а не .nxb від C#
# ============================================================

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TESTS_DIR="$(cd "$HERE/.." && pwd)"
ROOT="$(cd "$TESTS_DIR/.." && pwd)"
. "$ROOT/tests/common.sh"

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
if [ -z "$NYXVM" ]; then
    NYXVM="$TMP/nyxvm"
    "${CC:-cc}" -std=c11 -O2 -Wall -Wextra -Wpedantic -I"$ROOT/nyxvm/include" -o "$NYXVM" \
        "$ROOT"/nyxvm/src/*.c "$ROOT"/nyxvm/tools/nyxvm_main.c -lm || { echo "nyxvm не зібралась"; exit 1; }
fi

export NX_HEADLESS=1
CRLF=""
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) { ! nx_have_cs || [ -n "${NX_USE_GOLDEN:-}" ]; } && CRLF=1 ;; esac
T=${NX_TIMEOUT:-30}
cd "$TESTS_DIR" || exit 1
pass=0; fail=0; failed=()
for f in $(grep -v '^#' "$HERE/tests.txt" | tr -d '\r'); do
    [ -n "$f" ] || continue
    b="${f%.nx}.nxb"    # поруч із .nx: відносні шляхи ті самі
    if ! nxb "$f" "$b" >"$TMP/build.log" 2>&1; then
        echo "❌ $f — не скомпілювався: $(head -c 300 "$TMP/build.log")"
        fail=$((fail+1)); failed+=("$f"); continue
    fi
    out1=$(golden "nyxvm/${f%.nx}" timeout $T "$NX" "$b")
    if [ "${SOURCE:-}" = 1 ]; then src="$f"; else src="$b"; fi
    out2=$(timeout $T "$NYXVM" "$src" 2>&1 </dev/null; echo "[код $?]")
    # Windows проти золота (записаного на Linux): nyxvm пише кінець рядка \r\n
    if [ -n "$CRLF" ]; then out2=$(printf '%s' "$out2" | tr -d '\r'); fi
    rm -f "$b"
    if [ "$out1" == "$out2" ]; then
        echo "✅ $f"; pass=$((pass+1))
    else
        echo "❌ $f — вивід різний (< C#-VM, > nyxvm):"
        diff <(echo "$out1") <(echo "$out2") | head -12
        # NX_GOLDEN_DUMP=тека - зберегти вивід nyxvm (формат золота): напр. для КЛЮЧ.win.out з CI Windows
        if [ -n "${NX_GOLDEN_DUMP:-}" ]; then
            mkdir -p "$NX_GOLDEN_DUMP/$(dirname "$f")"; printf '%s\n' "$out2" > "$NX_GOLDEN_DUMP/${f%.nx}.out"
        fi
        fail=$((fail+1)); failed+=("$f")
    fi
done

echo
echo "nyxvm = C#-VM: $pass, різне: $fail"
[ $fail -eq 0 ] || { printf '  %s\n' "${failed[@]}"; exit 1; }
