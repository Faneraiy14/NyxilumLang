#!/bin/bash
# ============================================================
# win_compare.sh - nx.exe (nxhost-nx, зібраний як PE: nxhost-nx/build.sh ВИХІД --pe) проти золота C#
#
#   справжня Windows (CI, git-bash):  NX_WIN=/шлях/nx.exe bash tests/nxhost/win_compare.sh
#   Linux під wine:                   NX_WIN=/tmp/w/nx.exe NX_WIN_RUN=wine bash tests/nxhost/win_compare.sh
#
# Набір і правила - як nxhost/run_compare.sh (кожен tests/*.nx, крім SKIP, modules/main.nx, «var state»):
# stdout+stderr і код виходу мають збігатися із золотом tests/golden/compare/ (там - вивід C# на
# Linux; КЛЮЧ.win.out, якщо є, - як у tests/common.sh). Відмінності ОС прибирає фільтр:
#   - CRLF -> LF (Windows друкує \r\n);
#   - шляхи: тека запуску -> @WORK@, репо -> @ROOT@; зворотні скісні в них -> «/»; літера диска й
#     регістр не важливі (C:\a, /c/a, Z:\a - під wine);
#   - TZ=UTC: пояс беруть з ОС (раннер CI - UTC; wine - TZ з оточення).
# Підсумок - як у run_compare.sh: однаково / різне / не підтримано / падінь. Код виходу 1 - падіння,
# зависання або «різне» поза WIN_KNOWN_DIFF (відомі розбіжності, властиві ОС чи wine - нижче).
# WIN_ONLY="a.nx b.nx" - лише ці тести. Графічні тести не запускаються (SKIP) і NX_HEADLESS=1.
# ============================================================
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TESTS="$ROOT/tests"
NXW="${NX_WIN:-${1:-}}"
[ -n "$NXW" ] && [ -f "$NXW" ] || { echo "NX_WIN=шлях до nx.exe (nxhost-nx/build.sh ВИХІД --pe)"; exit 1; }
RUNNER="${NX_WIN_RUN:-}"
[ -n "$RUNNER" ] && export WINEDEBUG="${WINEDEBUG:--all}"

SKIP="test_graphics2d.nx test_graphics3d.nx test_graphics_image_sound.nx calculator.nx test_http_server.nx test_websocket_server.nx bench_loop.nx test_sandbox_symlink.nx test_db_sandbox_escape.nx ws_client_check.nx ws_timeout_recovery_check.nx test_ast_dump.nx test_toplevel_block_var.nx test_bitwise_wide.nx test_trig_large.nx"   # test_toplevel_block_var (12.12): нема золота C# (cs-final не знає var у блоці верхнього рівня); test_bitwise_wide (13.12): C# насичує поза int32; test_trig_large (13.12): золота C# нема
# як у run_compare.sh: вивід залежить від процесу й машини
KNOWN_DIFF="test_runtime.nx test_os_process_disk.nx complex_demo.nx"
# специфічне для Windows/wine - див. SELFHOST_ROADMAP.md, крок 2.6 (заповнюється за результатом прогону)
WIN_KNOWN_DIFF="${WIN_KNOWN_DIFF:-$KNOWN_DIFF}"
# під wine ConPTY не працює (дитина пише повз псевдоконсоль) - test_pty лише на справжній Windows
[ -n "$RUNNER" ] && WIN_KNOWN_DIFF="$WIN_KNOWN_DIFF test_pty.nx"
SLOW="test_postgres.nx"
TIMEOUT_SEC="${WIN_TIMEOUT:-60}"
SLOW_TIMEOUT_SEC=180

# C# кольорових емодзі не має (на Windows є seguiemj.ttf): як у run_compare.sh, порівнюємо без них
export NX_NO_CACHE=1 NX_HEADLESS=1 TZ=UTC NX_EMOJI_FONT=none
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/pristine" "$WORK/r"
find "$TESTS" -maxdepth 1 -type f -exec cp {} "$WORK/pristine/" \;
cp -r "$TESTS/modules" "$WORK/pristine/"
# lib/ поруч із тестами (імпорти "../lib/testing.nx"); стандартна бібліотека - через NX_PATH (роздільник ";")
cp -r "$ROOT/lib" "$WORK/r/lib"
export NX_PATH="$ROOT/lib"
RUN="$WORK/r/tests"
fresh() { rm -rf "$RUN" && cp -r "$WORK/pristine" "$RUN"; }

same=0; diff_n=0; unsup=0; crash=0
diffs=(); unsups=(); crashes=(); unexpected=()
in_list() { case " $2 " in *" $1 "*) return 0;; *) return 1;; esac; }

# шлях -> вирази sed з міткою: як є, з літерою диска (wine: Z:\...), у стилі Windows (cygpath -m: C:/...),
# усе - і з «\», і з «/»; решта зворотних скісних у шляху після мітки -> «/»
esc() { printf '%s' "$1" | sed 's#[][\\.*^$/#]#\\&#g'; }
nrm_expr() {   # nrm_expr ШЛЯХ МІТКА
    local p="$1" m="$2" w="" q
    command -v cygpath >/dev/null 2>&1 && w=$(cygpath -m "$p")
    for q in "$w" "$p"; do
        [ -n "$q" ] || continue
        # %s, а не сам рядок як формат: printf перетворив би «\\3» у шляху на «\3» (зворотне посилання sed)
        printf '%s' "-e s#[A-Za-z]:$(esc "$q")#$m#Ig -e s#$(esc "$(printf '%s' "$q" | tr / '\\')")#$m#Ig "
        printf '%s' "-e s#$(esc "$q")#$m#Ig "
    done
}
NORM_SED="$(nrm_expr "$WORK" @WORK@)$(nrm_expr "$ROOT" @ROOT@)"
norm() { tr -d '\r' | sed $NORM_SED -e ':a' -e 's#\(@[A-Z]*@[^ "'"'"']*\)\\#\1/#' -e 'ta'; }

gold() {   # КЛЮЧ -> файл золота
    local g="$TESTS/golden/compare/$1.out"
    [ -f "${g%.out}.win.out" ] && g="${g%.out}.win.out"
    echo "$g"
}

# compare <назва> <тека> <ліміт> <файл>
compare() {
    local name="$1" dir="$2" limit="$3" file="$4"
    local key g
    key="$(printf '%s' "$name" | tr ' /' '__')"
    g=$(gold "$key")
    if [ ! -f "$g" ]; then echo "?? $name - нема золота $g"; crash=$((crash+1)); crashes+=("$name (нема золота)"); return; fi
    fresh
    { (cd "$dir" && timeout "$limit" $RUNNER "$NXW" "$file" </dev/null 2>&1); echo "[код $?]"; } | norm >"$WORK/nn"
    local c1 c2
    c1=$(tail -1 "$g" | sed -n 's/.*\[код \([0-9]*\)\]$/\1/p'); c1=${c1:-999}
    c2=$(tail -1 "$WORK/nn" | sed -n 's/.*\[код \([0-9]*\)\]$/\1/p')
    if [ "${c2:-0}" -eq 124 ] || [ "${c2:-0}" -ge 128 ] && [ "$c2" != 255 ] && [ "$c1" != "$c2" ]; then
        echo "💥 $name - nx.exe: код $c2 (еталон: $c1)"
        tail -5 "$WORK/nn" | sed 's/^/       /'
        crash=$((crash+1)); crashes+=("$name (код $c2)")
        return
    fi
    if [ "$c1" = "$c2" ] && cmp -s "$g" "$WORK/nn"; then
        echo "✅ $name"; same=$((same+1)); return
    fi
    if grep -q "Функція '[^']*' недоступна" "$WORK/nn"; then
        local fn
        fn=$(grep -o "Функція '[^']*' недоступна" "$WORK/nn" | head -1 | sed "s/Функція '\([^']*\)'.*/\1/")
        echo "⏭️  $name - не підтримано ($fn)"; unsup=$((unsup+1)); unsups+=("$name ($fn)"); return
    fi
    echo "❌ $name - різне (код еталона $c1, nx.exe $c2)"
    diff "$g" "$WORK/nn" | head -8 | sed 's/^/       /'
    diff_n=$((diff_n+1)); diffs+=("$name")
    in_list "$name" "$WIN_KNOWN_DIFF" || unexpected+=("$name")
}

cd "$TESTS" || exit 1
for f in *.nx; do
    in_list "$f" "$SKIP" && continue
    [ -n "${WIN_ONLY:-}" ] && ! in_list "$f" "$WIN_ONLY" && continue
    limit=$TIMEOUT_SEC
    in_list "$f" "$SLOW" && limit=$SLOW_TIMEOUT_SEC
    compare "$f" "$RUN" "$limit" "$f"
done
[ -z "${WIN_ONLY:-}" ] && [ -f modules/main.nx ] && compare "modules/main.nx" "$RUN/modules" "$TIMEOUT_SEC" main.nx

if [ -z "${WIN_ONLY:-}" ]; then
    vs_dir="$WORK/vs"
    mkdir -p "$vs_dir"
    printf 'func f() {\n    var state x = 1\n}\n' > "$vs_dir/s.nx"
    compare "var state у функції" "$vs_dir" "$TIMEOUT_SEC" s.nx
fi

echo
echo "======================================"
echo "однаково $same, різне $diff_n, не підтримано $unsup, падінь $crash"
[ ${#unsups[@]} -gt 0 ] && { echo; echo "Не підтримано:"; printf '  %s\n' "${unsups[@]}"; }
[ ${#diffs[@]} -gt 0 ] && { echo; echo "Різне:"; printf '  %s\n' "${diffs[@]}"; }
if [ ${#crashes[@]} -gt 0 ] || [ ${#unexpected[@]} -gt 0 ]; then
    echo
    [ ${#crashes[@]} -gt 0 ] && { echo "Падіння/зависання nx.exe:"; printf '  %s\n' "${crashes[@]}"; }
    [ ${#unexpected[@]} -gt 0 ] && { echo "Різне поза WIN_KNOWN_DIFF:"; printf '  %s\n' "${unexpected[@]}"; }
    exit 1
fi
