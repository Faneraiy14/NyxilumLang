#!/bin/bash
# ============================================================
# run_compare.sh - nx-next (nyxvm) проти nx (C#) на тестах мови
#
#   NX_NEXT=.../nx-next bash nxhost/run_compare.sh
#
# H8: еталон - C# наживо, якщо C#-nx є (NX_EXE=...), інакше заморожене золото
# tests/golden/compare/ (tests/common.sh: golden; NX_GOLDEN_WRITE=1 - перезаписати з C#,
# NX_USE_GOLDEN=1 - золото навіть з C#). Шлях тимчасової теки й репо у виводі
# нормалізуються (@WORK@, @ROOT@), щоб золото не залежало від машини.
#
# Набір - той, що проганяє tests/run_all.sh: кожен tests/*.nx, крім SKIP
# (там самі графіка, сервери, інтерактив), modules/main.nx, test_try_loop_exit.nx
# і «var state у функції». Кожен тест запускається обома: stdout+stderr і код
# виходу мають збігатися побайтово. Запуск - у свіжій копії tests/ (поруч -
# посилання на lib/): тест, що впав посередині, не лишає сміття в репо й не
# заважає наступному.
#   однаково     - вивід і код однакові;
#   не підтримано - nx-next дійшов до функції, якої ще не має
#                  («Функція 'X' недоступна»: мережа, БД, zip, spawn...);
#   різне        - решта (з першими рядками різниці).
# Провал скрипта (код 1): nx-next упав (сигнал) чи завис, або «різне» у
# тесті, якого нема в KNOWN_DIFF (там - вивід, що залежить від процесу й
# машини: пам'ять процесу, кількість процесів ОС, вільне місце).
# ============================================================
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TESTS="$ROOT/tests"
. "$ROOT/tests/common.sh"
NEXT="${NX_NEXT:-$ROOT/nxhost/build/nx-next}"
[ -x "$NEXT" ] || { echo "Не знайдено: $NEXT"; exit 1; }

# як у run_all.sh (+ test_try_loop_exit.nx звідти ж, але його порівнюємо)
SKIP="test_graphics2d.nx test_graphics3d.nx test_graphics_image_sound.nx calculator.nx test_http_server.nx test_websocket_server.nx bench_loop.nx test_sandbox_symlink.nx test_db_sandbox_escape.nx ws_client_check.nx ws_timeout_recovery_check.nx test_ast_dump.nx"
# Тести новіші за заморожений C# (тег cs-final): золото для них записане з нової реалізації (tests/golden/README.txt),
# тож вони звіряються лише з файлом. Коли еталон - живий C# (NX_EXE=..., NX_GOLDEN_WRITE=1), вони пропускаються:
# C# їх не знає, і перезапис золота з нього стер би правильний вивід.
#   test_toplevel_block_var.nx - 12.12: var у for/if/while на верхньому рівні - глобальна (C# каже «не оголошена»)
#   test_bitwise_wide.nx - 13.12: C# насичує числа поза int32 у бітових і toInt (нова семантика - decisions.txt 13.12)
#   test_trig_large.nx - 13.12: sin/cos/tan великих аргументів, тест новіший за C#
#   test_contracts.nx - 19.12: контракти функцій (requires/ensures, old) - C# їх не знає
#   test_redeclare.nx - 21.12: повторні var, присвоєння як вираз (C# лишився з тими вадами)
#   test_calls.nx - 22.12: складені присвоєння, кількість аргументів, межі for (у C# - по-старому)
#   бази даних - 25.12: lib/sqlite, redis, mongo, clickhouse, mssql, sql, db_copy - файли з довільним доступом є лише в nx
#   test_char_literal.nx - 26.12: символьні літерали 'a' (C# їх не знає)
#   test_big_strings.nx, test_regex_lead.nx - 26.12: швидкість довгих рядків і регулярних виразів (у C# повільно)
#   test_surface_huge.nx, test_cyclic_print.nx - 26.12: велетенські фігури й друк циклічних даних (C# висне)
#   test_fast_loops.nx - 26.12: гарячі цикли, серед іншого бітові операції поза int32 (див. test_bitwise_wide.nx)
#   test_fast_objects.nx - 26.12: те саме для рядків, структур і методів (межа глибини 10000, як у nyxvm)
#   test_toplevel_redeclare.nx, test_object_layout.nx - 27.12: var з іменем лічильника for на верхньому рівні
#   test_index_literal.nx - 27.12: [1, 2, 3][i], "абв"[i]
AFTER_CS="test_index_literal.nx test_clickhouse.nx test_db_copy.nx test_mongo.nx test_mssql.nx test_redis.nx test_sql.nx test_sql_copy.nx test_sql_lite.nx test_sqlite.nx test_toplevel_block_var.nx test_bitwise_wide.nx test_trig_large.nx test_contracts.nx test_redeclare.nx test_calls.nx test_char_literal.nx test_big_strings.nx test_regex_lead.nx test_surface_huge.nx test_cyclic_print.nx test_fast_loops.nx test_fast_objects.nx test_toplevel_redeclare.nx test_object_layout.nx"
# вивід залежить від процесу, а не від мови: пам'ять процесу, кількість
# процесів ОС і вільне місце на диску; complex_demo друкує now() - два
# запуски в різні секунди розходяться
KNOWN_DIFF="${KNOWN_DIFF:-test_runtime.nx test_os_process_disk.nx complex_demo.nx}"
SLOW="test_postgres.nx"
TIMEOUT_SEC=25
SLOW_TIMEOUT_SEC=180

export NX_NO_CACHE=1 NX_HEADLESS=1
# C# кольорових емодзі не має: нове nx порівнюємо без них (NX_EMOJI_FONT=none), інакше сцени з 😀 розходяться
export NX_EMOJI_FONT=none
# золото не має залежати від поясу машини (test_date: local -> epoch)
export TZ=UTC
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
# чиста копія: файли верхнього рівня tests/ і modules/ (решта підтек - свої набори)
mkdir -p "$WORK/pristine" "$WORK/r"
find "$TESTS" -maxdepth 1 -type f -exec cp {} "$WORK/pristine/" \;
cp -r "$TESTS/modules" "$WORK/pristine/"
ln -s "$ROOT/lib" "$WORK/r/lib"
RUN="$WORK/r/tests"
fresh() { rm -rf "$RUN" && cp -r "$WORK/pristine" "$RUN"; }

same=0; diff_n=0; unsup=0; crash=0
diffs=(); unsups=(); crashes=(); unexpected=()

in_list() { case " $2 " in *" $1 "*) return 0;; *) return 1;; esac; }
# шляхи машини -> мітки (вивід + рядок "[код N]" в кінці, як дає golden)
norm() { sed -e "s#$WORK#@WORK@#g" -e "s#$ROOT#@ROOT@#g"; }
GOLDEN_FILTER=norm

# compare <назва> <тека> <ліміт> <файл>
compare() {
    local name="$1" dir="$2" limit="$3" file="$4"
    local key="compare/$(printf '%s' "$name" | tr ' /' '__')"
    fresh
    golden "$key" bash -c 'cd "$1" && exec timeout "$2" "$3" "$4"' _ "$dir" "$limit" "$NX" "$file" | norm >"$WORK/cs"
    local c1; c1=$(tail -1 "$WORK/cs" | sed -n 's/.*\[код \([0-9]*\)\]$/\1/p'); c1=${c1:-999}
    fresh
    { (cd "$dir" && timeout "$limit" "$NEXT" "$file" </dev/null 2>&1); echo "[код $?]"; } | norm >"$WORK/nn"
    local c2; c2=$(tail -1 "$WORK/nn" | sed -n 's/.*\[код \([0-9]*\)\]$/\1/p')
    if [ $c2 -eq 124 ] || [ $c2 -ge 128 ]; then
        echo "💥 $name — nx-next: код $c2 (C#: $c1)"
        tail -5 "$WORK/nn" | sed 's/^/       /'
        crash=$((crash+1)); crashes+=("$name (код $c2)")
        return
    fi
    if [ $c1 -eq $c2 ] && cmp -s "$WORK/cs" "$WORK/nn"; then
        echo "✅ $name"
        same=$((same+1))
        return
    fi
    if grep -q "Функція '[^']*' недоступна\|extern-функція '[^']*' .*не зареєстрована" "$WORK/nn"; then
        local fn
        fn=$(grep -o "ункція '[^']*'" "$WORK/nn" | head -1 | sed "s/ункція '\([^']*\)'/\1/")
        echo "⏭️  $name — не підтримано ($fn)"
        unsup=$((unsup+1)); unsups+=("$name ($fn)")
        return
    fi
    echo "❌ $name — різне (код C# $c1, nx-next $c2)"
    diff "$WORK/cs" "$WORK/nn" | head -8 | sed 's/^/       /'
    diff_n=$((diff_n+1)); diffs+=("$name")
    in_list "$name" "$KNOWN_DIFF" || unexpected+=("$name")
}

cd "$TESTS" || exit 1
cs_live() { [ -n "${NX_GOLDEN_WRITE:-}" ] || { nx_have_cs && [ -z "${NX_USE_GOLDEN:-}" ]; }; }
for f in *.nx; do
    in_list "$f" "$SKIP" && continue
    in_list "$f" "$AFTER_CS" && cs_live && continue
    limit=$TIMEOUT_SEC
    in_list "$f" "$SLOW" && limit=$SLOW_TIMEOUT_SEC
    compare "$f" "$RUN" "$limit" "$f"
done
[ -f modules/main.nx ] && compare "modules/main.nx" "$RUN/modules" "$TIMEOUT_SEC" main.nx

# var state (Фаза E7) у функції - помилка компіляції, як у run_all.sh
vs_dir="$WORK/vs"
mkdir -p "$vs_dir"
printf 'func f() {\n    var state x = 1\n}\n' > "$vs_dir/s.nx"
compare "var state у функції" "$vs_dir" "$TIMEOUT_SEC" s.nx

echo
echo "======================================"
echo "однаково $same, різне $diff_n, не підтримано $unsup, падінь $crash"
[ ${#unsups[@]} -gt 0 ] && { echo; echo "Не підтримано:"; printf '  %s\n' "${unsups[@]}"; }
[ ${#diffs[@]} -gt 0 ] && { echo; echo "Різне:"; printf '  %s\n' "${diffs[@]}"; }
if [ ${#crashes[@]} -gt 0 ] || [ ${#unexpected[@]} -gt 0 ]; then
    echo
    [ ${#crashes[@]} -gt 0 ] && { echo "Падіння/зависання nx-next:"; printf '  %s\n' "${crashes[@]}"; }
    [ ${#unexpected[@]} -gt 0 ] && { echo "Різне поза KNOWN_DIFF:"; printf '  %s\n' "${unexpected[@]}"; }
    exit 1
fi
