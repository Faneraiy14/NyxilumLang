#!/bin/bash
# nxhost (nx-next) з nyxvm-nx замість C nyxvm (H6): господар бачить лише C API nyxvm.h, тож
# той самий nxhost/ збирається двічі - з nyxvm/src/*.c і з libnyxvm-nx.a (build_lib.sh,
# cmake -DNYXVM_NX_LIB=...) - і мусить поводитись однаково:
#   1. набір nxhost/run_compare.sh (tests/*.nx без графіки/серверів/інтерактиву, modules/main.nx,
#      «var state у функції»): вивід (stdout+stderr) і код виходу nx-next(nyxvm-nx) =
#      nx-next(C nyxvm) побайтово; KNOWN_DIFF (пам'ять процесу, процеси ОС, вільне місце, now())
#      не порівнюються;
#   2. regex nx-next: tests/nxhost/regex_test.nx і regex_limit_test.nx;
#   3. spawn/канали: test_concurrency.nx і stress_concurrency.nx - кожен 5 запусків поспіль;
#   4. крос-сумісність з C#-nx (CROSS=0 або нема C#-nx - пропустити): tests/nxhost/db_cross.sh,
#      zip_cross.sh, net_cross.sh (лише localhost) з NX_NEXT = nx-next(nyxvm-nx).
# Бібліотеку збирає nxc (H8: .NET не потрібен; NXC=... - інший nxc; BUILD=cs - C#-компілятором).
# Запуск: bash nyxvm-nx/nxhost_test.sh     (NX=... - C#-nx для п.4; TMPDIR - де тимчасове)
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
export NX NX_NO_CACHE=1 NX_HEADLESS=1
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
pass=0; fail=0
ok() { echo "✅ $1"; pass=$((pass + 1)); }
bad() { echo "❌ $1"; [ -n "$2" ] && printf '%s\n' "$2" | head -12 | sed 's/^/    /'; fail=$((fail + 1)); }

# бібліотека і два nx-next
if [ "${BUILD:-}" = cs ]; then
    bash "$ROOT/nyxvm-nx/build_lib.sh" "$W/lib" cs >/dev/null || { echo "libnyxvm-nx.a не зібралась (C#)"; exit 1; }
else
    bash "$ROOT/nyxvm-nx/build_lib.sh" "$W/lib" nxc >/dev/null || { echo "libnyxvm-nx.a не зібралась (nxc)"; exit 1; }
fi
cmk() {   # cmk <тека> [параметри cmake]
    local d="$1"; shift
    cmake -S "$ROOT/nxhost" -B "$d" -DCMAKE_C_COMPILER=gcc -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS="-Wall -Wextra -Werror" "$@" >"$W/cmake.log" 2>&1 &&
        cmake --build "$d" -j4 >>"$W/cmake.log" 2>&1
}
if cmk "$W/bc"; then ok "nx-next зібрався з C nyxvm"; else bad "nx-next з C nyxvm" "$(grep -E 'error|помилка' "$W/cmake.log")"; exit 1; fi
if cmk "$W/bn" -DNYXVM_NX_LIB="$W/lib/libnyxvm-nx.a"; then ok "nx-next зібрався з libnyxvm-nx.a"
else bad "nx-next з libnyxvm-nx.a" "$(grep -E 'error|помилка|невизначене|undefined' "$W/cmake.log")"; exit 1; fi
NC="$W/bc/nx-next"; NN="$W/bn/nx-next"
# господар не тягне нутрощів C nyxvm: усі nyx_* - з бібліотеки, інших невизначених не-libc символів нема
und=$(nm -u "$W"/bn/CMakeFiles/nx-next.dir/*.o | awk '{ print $2 }' | grep -vE '^(nyx_|nxh_)' | grep -E '^(flush_out|str_|net_|nx_|gc_|vm_|sb_)' | sort -u | tr '\n' ' ')
if [ -z "$und" ]; then ok "nxhost вживає лише C API nyxvm.h"; else bad "nxhost вживає нутрощі C nyxvm:" "$und"; fi

# --- 1. набір run_compare.sh ---
SKIP="test_graphics2d.nx test_graphics3d.nx test_graphics_image_sound.nx calculator.nx test_http_server.nx test_websocket_server.nx bench_loop.nx test_sandbox_symlink.nx test_db_sandbox_escape.nx ws_client_check.nx ws_timeout_recovery_check.nx test_ast_dump.nx"
KNOWN_DIFF="test_runtime.nx test_os_process_disk.nx complex_demo.nx"
in_list() { case " $2 " in *" $1 "*) return 0;; *) return 1;; esac; }
mkdir -p "$W/pristine" "$W/r"
find "$ROOT/tests" -maxdepth 1 -type f -exec cp {} "$W/pristine/" \;
cp -r "$ROOT/tests/modules" "$W/pristine/"
ln -s "$ROOT/lib" "$W/r/lib"
RUN="$W/r/tests"
fresh() { rm -rf "$RUN" && cp -r "$W/pristine" "$RUN"; }

# cmp2 <назва> <тека|RUN[/підтека]> <ліміт> <файл>; RUN - свіжа копія tests/ на кожен запуск
cmp2() {
    local name="$1" dir="$2" limit="$3" file="$4" isrun=0
    case "$dir" in RUN*) isrun=1; dir="$RUN${dir#RUN}"; fresh;; esac
    (cd "$dir" && timeout "$limit" "$NC" "$file" </dev/null >"$W/c.out" 2>&1); local c1=$?
    [ $isrun = 1 ] && fresh
    (cd "$dir" && timeout "$limit" "$NN" "$file" </dev/null >"$W/n.out" 2>&1); local c2=$?
    if [ $c2 -eq 124 ] || [ $c2 -ge 128 ]; then bad "$name: nx-next(nyxvm-nx) код $c2 (C nyxvm: $c1)" "$(tail -5 "$W/n.out")"
    elif [ $c1 != $c2 ]; then bad "$name: код $c2, з C nyxvm $c1" "$(diff "$W/c.out" "$W/n.out" | head -8)"
    elif ! cmp -s "$W/c.out" "$W/n.out"; then bad "$name: вивід різний (< C nyxvm, > nyxvm-nx)" "$(diff "$W/c.out" "$W/n.out" | head -8)"
    else ok "$name"; fi
}

known=()
cd "$ROOT/tests" || exit 1
for f in *.nx; do
    in_list "$f" "$SKIP" && continue
    if in_list "$f" "$KNOWN_DIFF"; then known+=("$f"); continue; fi
    limit=25; [ "$f" = test_postgres.nx ] && limit=180
    cmp2 "$f" RUN "$limit" "$f"
done
cmp2 "modules/main.nx" RUN/modules 25 main.nx
mkdir -p "$W/vs"; printf 'func f() {\n    var state x = 1\n}\n' > "$W/vs/s.nx"
cmp2 "var state у функції" "$W/vs" 25 s.nx

# --- 2. regex ---
cp "$ROOT"/tests/nxhost/regex_test.nx "$ROOT"/tests/nxhost/regex_limit_test.nx "$W/"
cmp2 "nxhost/regex_test.nx" "$W" 60 regex_test.nx
cmp2 "nxhost/regex_limit_test.nx" "$W" 60 regex_limit_test.nx

# --- 3. spawn/канали: 5 запусків поспіль ---
for t in test_concurrency.nx stress_concurrency.nx; do
    fresh
    (cd "$RUN" && timeout 60 "$NC" $t </dev/null >"$W/c.out" 2>&1)
    same=0
    for i in 1 2 3 4 5; do
        fresh
        (cd "$RUN" && timeout 60 "$NN" $t </dev/null >"$W/n.out" 2>&1)
        cmp -s "$W/c.out" "$W/n.out" && same=$((same + 1))
    done
    if [ $same = 5 ]; then ok "$t: 5 з 5 запусків = C nyxvm"; else bad "$t: лише $same з 5 = C nyxvm" "$(diff "$W/c.out" "$W/n.out" | head -8)"; fi
done

# --- 4. крос-сумісність з C#-nx ---
if [ "${CROSS:-1}" != 0 ] && ! nx_have_cs; then echo "⚠️  C#-nx нема - крос-сумісність db/zip/net з C# пропущено (золото - H8 крок 7)"
elif [ "${CROSS:-1}" != 0 ]; then
    for s in db_cross zip_cross net_cross; do
        if NX_EXE="$NX" NX_NEXT="$NN" timeout 600 bash "$ROOT/tests/nxhost/$s.sh" >"$W/x.log" 2>&1; then ok "tests/nxhost/$s.sh з nyxvm-nx ($(tail -1 "$W/x.log"))"
        else bad "tests/nxhost/$s.sh з nyxvm-nx" "$(grep -E '❌|💥' "$W/x.log" | head -8; tail -3 "$W/x.log")"; fi
    done
fi

echo
[ ${#known[@]} -gt 0 ] && echo "Не порівнювались (вивід залежить від процесу й машини): ${known[*]}"
echo "nxhost з nyxvm-nx: збіглось $pass з $((pass + fail))"
[ $fail = 0 ]
