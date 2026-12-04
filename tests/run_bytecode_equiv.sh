#!/bin/bash
# ============================================================
# run_bytecode_equiv.sh — Фаза E1 (EMBED_ROADMAP.md): кожен тест дає
# ПОБАЙТОВО однаковий вивід (stdout+stderr) і код виходу, коли його
# запускають із джерела (nx f.nx) і з файлу байткоду
# (nx build --bytecode f.nx -o f.nxb; nx f.nxb).
#
# Запуск:  bash tests/run_bytecode_equiv.sh
# NX_EXE — шлях до nx (як у run_all.sh). Пропуски — той самий SKIP, що
# в run_all.sh (вікна, сервери, інтерактив). Тест, який із джерела дає
# РІЗНИЙ вивід двічі поспіль (час, випадкові числа), позначається
# «нестабільний» і не рахується провалом.
# ============================================================

TESTS_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
EXE="${NX_EXE:-$TESTS_DIR/../src/NyxilumLang/bin/Release/net10.0/Nx}"
[ -f "$EXE" ] || EXE="$TESTS_DIR/../src/NyxilumLang/bin/Debug/net10.0/Nx"
if [ ! -f "$EXE" ]; then echo "Не знайдено nx: $EXE"; exit 1; fi

SKIP=$(grep -m1 '^SKIP=' "$TESTS_DIR/run_all.sh" | sed 's/^SKIP="//; s/"$//')
in_list() { case " $2 " in *" $1 "*) return 0;; *) return 1;; esac; }

export NX_HEADLESS=1
export NX_NO_CACHE=1     # .nx справді компілюється щоразу, а не береться з кешу
T=25
cd "$TESTS_DIR" || exit 1
BLOG=$(mktemp)

# Стан процесу, а не вивід програми: з .nx у пам'яті ще й компілятор,
# тож osMemory() (test_runtime.nx) законно більша. Лише цей рядок маскуємо.
norm() { sed -E 's/^Memory: [0-9]+ MB$/Memory: N MB/'; }

pass=0; fail=0; skip=0; flaky=0; failed=()
for f in *.nx; do
    if in_list "$f" "$SKIP"; then skip=$((skip+1)); continue; fi
    b="${f%.nx}.nxb"    # поруч із .nx: scriptDir() і відносні шляхи ті самі
    if ! "$EXE" build --bytecode "$f" -o "$b" >"$BLOG" 2>&1; then
        # не компілюється — тоді й із джерела має бути та сама помилка компіляції;
        # такі тести (EXPECT_ERROR у run_all.sh) порівнюємо лише за кодом виходу
        timeout $T "$EXE" "$f" >/dev/null 2>&1
        if [ $? -ne 0 ]; then echo "✅ $f (помилка компіляції в обох)"; pass=$((pass+1))
        else echo "❌ $f — build упав: $(head -c 300 "$BLOG")"; fail=$((fail+1)); failed+=("$f"); fi
        rm -f "$b"; continue
    fi
    out1=$(timeout $T "$EXE" "$f" 2>&1 | norm; echo "[код ${PIPESTATUS[0]}]")
    out2=$(timeout $T "$EXE" "$b" 2>&1 | norm; echo "[код ${PIPESTATUS[0]}]")
    rm -f "$b"
    if [ "$out1" == "$out2" ]; then
        echo "✅ $f"; pass=$((pass+1))
    else
        out3=$(timeout $T "$EXE" "$f" 2>&1 | norm; echo "[код ${PIPESTATUS[0]}]")
        if [ "$out1" != "$out3" ]; then
            echo "〰️  $f — нестабільний (джерело двічі дало різне)"; flaky=$((flaky+1))
        else
            echo "❌ $f — вивід різний:"; diff <(echo "$out1") <(echo "$out2") | head -10
            fail=$((fail+1)); failed+=("$f")
        fi
    fi
done
rm -f "$BLOG"

echo
echo "Однаково: $pass, різне: $fail, нестабільні: $flaky, пропущено: $skip"
[ $fail -eq 0 ] || { printf '  %s\n' "${failed[@]}"; exit 1; }
