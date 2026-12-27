#!/usr/bin/env bash
# H7: REPL (`nx` без аргументів, C#) = tools/nxrepl.nx (зібраний nxc): той самий stdin - той самий
# stdout і код виходу. Входи: tools/cases/repl/*.txt (сценарії: стан між рядками, помилки,
# відкат глобальних, exit, readLine) і кожен tests/*.nx, поданий рядок за рядком (багаторядкові
# конструкції в REPL - помилки розбору, решта виконується). Кожен запуск - у порожній тимчасовій теці.
#   tools/nxrepl_cross.sh [файли...]   (NXC=... - інший nxc; NX=... - C#-nx для живого еталону)
# H8: еталон C# - наживо, якщо C#-nx є, інакше золото tests/golden/nxrepl/ (NX_GOLDEN_WRITE=1 - перезаписати)
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
export NX_NO_CACHE=1 NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}"
T=${TMPDIR:-/tmp}/nxrepl_cross.$$
mkdir -p "$T"
trap 'rm -rf "$T"' EXIT
norm() { sed "s#$T#@T@#g"; }
GOLDEN_FILTER=norm
"$NXC" tools/nxrepl.nx -o "$T/nxrepl" --elf >/dev/null || { echo "nxc не зібрав nxrepl"; exit 1; }
if [ $# -gt 0 ]; then FILES=("$@"); else FILES=(tools/cases/repl/*.txt tests/*.nx); fi
# Відомі розбіжності - не REPL, а виконавець: nyxvm (ядро) не має модулів господаря (файли, теки,
# ОС, процеси, regex, час, мережа, БД, zip, полотно, spawn/канали - їх дає nx-next / NyxilumNode),
# тож рядки з ними - "Функція '...' недоступна в nyxvm" (і далі - неоголошені змінні).
KNOWN_HOST="bench_loop test_lib_log test_lib_timers calculator test_archive test_bytecode_cache test_chacha20 test_concurrency test_date
  test_db_sandbox_escape test_file_bytes test_graphics2d test_graphics3d test_graphics_image_sound test_lib_datetime test_mysql
  test_nyxilumdb test_os_process_disk test_postgres test_process test_pty test_regex test_runtime test_surface
  test_surface_scale test_surface_ttf test_surface_pixels test_timestamp_number ws_client_check ws_timeout_recovery_check
  test_clickhouse test_db_copy test_mongo test_mssql test_redis test_sql test_sql_copy test_sql_lite test_sqlite"
# Текст помилки файлу: C#-VM пише повний шлях ('/тека/x.txt'), nyxvm - як у програмі ('x.txt').
KNOWN_PATH="complex_demo test_sandbox_symlink test_bad_utf8"   # test_bad_utf8: файл не знайдено (шлях) -> далі null і різний текст внутрішньої помилки
# Корутина, створена в попередньому рядку REPL: її байткоду вже нема (кожен рядок - свій .nxb) - в
# обох помилка, але текст внутрішній (C#: "Index was out of range...", nyxvm: "Stack empty").
KNOWN_STALE="test_coroutines test_vm_corners test_bitwise_wide test_trig_large"
# test_bitwise_wide (13.12): C# насичує числа поза int32 у бітових і toInt; test_trig_large (13.12): тест новіший за C#
# test_vm_corners: та сама причина, що в test_coroutines, - лямбда з попереднього рядка REPL (fs[0](1)):
# C# пише внутрішню помилку («Index was out of range...»), nxrepl - нічого. (До 17.12 тут був і
# test_toplevel_block_var: C# не бачив var у блоці верхнього рівня; виправлено в C#.)
# Ім'я, оголошене через var раніше в сесії, і лічильник for - одна змінна, як у файлі (27.12.2026); C# заморожено раніше
KNOWN_TOP=""; nx_have_cs && [ -z "${NX_USE_GOLDEN:-}" ] && KNOWN_TOP="test_fast_objects test_object_layout test_index_literal"
KNOWN=" $(echo $KNOWN_HOST $KNOWN_PATH $KNOWN_STALE $KNOWN_TOP) "
ok=0; bad=0; skip=0; known=0
for f in "${FILES[@]}"; do
  in="$ROOT/$f"; [ -f "$f" ] && in=$(cd "$(dirname "$f")" && pwd)/$(basename "$f")
  rm -rf "$T/w"; mkdir -p "$T/w"
  golden "nxrepl/$f" bash -c 'cd "$1" && timeout 30 "$2" < "$3" 2>/dev/null' _ "$T/w" "$NX" "$in" > "$T/a"
  ca=$(tail -1 "$T/a" | sed -n 's/.*\[код \([0-9]*\)\]$/\1/p'); ca=${ca:-999}
  rm -rf "$T/w"; mkdir -p "$T/w"
  { (cd "$T/w" && timeout 30 "$T/nxrepl" < "$in" 2>/dev/null); echo "[код $?]"; } | norm > "$T/b"; cb=$(tail -1 "$T/b" | sed -n 's/.*\[код \([0-9]*\)\]$/\1/p')
  if [ $ca = 124 ] && [ $cb = 124 ]; then skip=$((skip+1)); echo "обидва - тайм-аут: $f"; continue; fi
  if [ $ca = $cb ] && cmp -s "$T/a" "$T/b"; then ok=$((ok+1));
  elif [[ "$KNOWN" == *" $(basename "$f" .nx) "* ]] && [ -z "${STRICT:-}" ]; then known=$((known+1));
  else
    bad=$((bad+1)); echo "РІЗНИЦЯ: $f (код $ca/$cb)"
    diff <(sed 's/> /\n/g' "$T/a") <(sed 's/> /\n/g' "$T/b") | head -6
  fi
done
echo "nxrepl: $ok однакових, $bad різних, $known відомих розбіжностей виконавця (STRICT=1 - показати), $skip обидва з тайм-аутом"
[ $bad = 0 ]
