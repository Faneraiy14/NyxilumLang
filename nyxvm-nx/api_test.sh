#!/bin/bash
# C API nyxvm-nx (H6 крок 3b): ті самі C-тести господаря, що для C nyxvm
# (tests/nyxvm/{api,sandbox,reload,source,threads}/*_test.c), зібрані двічі - з nyxvm/src/*.c і з
# libnyxvm-nx.a (build_lib.sh) - мусять дати однаковий вивід і код виходу. Плюс:
#   - api_test з ASan/UBSan господаря (витоки C-боку, фіналізатори при nyx_free);
#   - api_leak.c - купа nyxvm-nx після кожного кола nyx_new..nyx_free повертається до того ж числа;
#   - embed-examples/cube лише збирається з libnyxvm-nx.a (вікно - не запускаємо);
#   - BUILD=nxc: бібліотека зібрана самохостним nxc (і її .s = .s від C#).
# Запуск: bash nyxvm-nx/api_test.sh        (NX=... - інший nx)
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
NX="${NX:-$ROOT/src/NyxilumLang/bin/Release/net10.0/Nx}"
export NX NX_NO_CACHE=1
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
T="$ROOT/tests/nyxvm"
INC="-I$ROOT/nyxvm/include"
pass=0; fail=0
ok() { echo "✅ $1"; pass=$((pass + 1)); }
bad() { echo "❌ $1"; [ -n "$2" ] && printf '%s\n' "$2" | head -12 | sed 's/^/    /'; fail=$((fail + 1)); }

# бібліотека
if [ "${BUILD:-}" = nxc ]; then
    "$NX" compile-native "$ROOT/selfhost/nxc.nx" -o "$W/nxc" --target linux-x64 >/dev/null || { echo "nxc не зібрався"; exit 1; }
    NXC="$W/nxc" bash "$ROOT/nyxvm-nx/build_lib.sh" "$W/lib" nxc >/dev/null || { echo "libnyxvm-nx.a не зібралась (nxc)"; exit 1; }
    bash "$ROOT/nyxvm-nx/build_lib.sh" "$W/libcs" cs >/dev/null || { echo "libnyxvm-nx.a не зібралась (C#)"; exit 1; }
    if cmp -s "$W/lib/nyxvm-nx.s" "$W/libcs/nyxvm-nx.s"; then ok "api.nx: .s від nxc = .s від C#"; else bad "api.nx: .s від nxc != C#"; fi
else
    bash "$ROOT/nyxvm-nx/build_lib.sh" "$W/lib" >/dev/null || { echo "libnyxvm-nx.a не зібралась"; exit 1; }
fi
LIB="$W/lib/libnyxvm-nx.a"
# усі функції nyxvm.h є в бібліотеці
grep -oE '\bnyx_[a-z_]+ *\(' "$ROOT/nyxvm/include/nyxvm.h" | tr -d ' (' | sort -u > "$W/h.txt"
nm "$W/lib/nyxvm-nx-lib.o" | awk '$2 == "T" { print $3 }' | sort -u > "$W/o.txt"
miss=$(comm -23 "$W/h.txt" "$W/o.txt" | tr '\n' ' ')
if [ -z "$miss" ]; then ok "усі $(wc -l < "$W/h.txt") функцій nyxvm.h є в libnyxvm-nx.a"; else bad "у бібліотеці нема:" "$miss"; fi
glob=$(nm "$W/lib/nyxvm-nx-lib.o" | awk '$2 ~ /^[TDBR]$/ && $3 !~ /^nyx_/ { print $3 }' | head -5)
if [ -z "$glob" ]; then ok "глобальні символи - лише nyx_* (libc господаря не перекрито)"; else bad "зайві глобальні символи" "$glob"; fi

# байткод тестів
"$NX" build --bytecode "$T/api/api_test.nx" -o "$W/api.nxb" >/dev/null &&
"$NX" build --bytecode "$T/sandbox/моди.nx" -o "$W/mods.nxb" >/dev/null &&
for v in v1 v2 v3_bad_extern; do "$NX" build --bytecode "$T/reload/$v.nx" -o "$W/$v.nxb" >/dev/null || exit 1; done ||
    { echo "байткод тестів не зібрався"; exit 1; }

# збірка тесту двічі: $W/<t>_c (C nyxvm) і $W/<t>_nx (nyxvm-nx)
build() {
    local t="$1" src="$T/$1/$1_test.c"
    gcc -std=c11 -O1 $INC -o "$W/${t}_c" "$src" "$ROOT"/nyxvm/src/*.c -lm -pthread 2>"$W/err" || { bad "$t: не зібрався з C nyxvm" "$(cat "$W/err")"; return 1; }
    gcc -std=c11 -O1 $INC -o "$W/${t}_nx" "$src" "$LIB" -lm -pthread 2>"$W/err" || { bad "$t: не зібрався з libnyxvm-nx.a" "$(cat "$W/err")"; return 1; }
}

# запуск обох з однаковими аргументами: вивід (stdout+stderr) і код однакові
cmp_run() {
    local name="$1" t="$2"; shift 2
    (cd "$W" && eval "${PRE:-}" && timeout 300 stdbuf -o0 "./${t}_c" "$@") > "$W/c.out" 2>&1; local ce=$?
    (cd "$W" && eval "${PRE:-}" && timeout 300 stdbuf -o0 "./${t}_nx" "$@") > "$W/n.out" 2>&1; local ne=$?
    if [ $ce != $ne ]; then bad "$name: код $ne, у C nyxvm $ce" "$(tail -5 "$W/n.out")"
    elif ! cmp -s "$W/c.out" "$W/n.out"; then bad "$name: вивід різний" "$(diff "$W/c.out" "$W/n.out")"
    else ok "$name = C nyxvm ($(tail -1 "$W/n.out"))"; fi
}

if build api; then
    cmp_run "api" api api.nxb
    cmp_run "api stress" api api.nxb stress
fi
if build sandbox; then
    PRE="ulimit -s 1024" cmp_run "sandbox (стек 1 МБ)" sandbox mods.nxb
fi
if build reload; then
    cmp_run "reload" reload v1.nxb v2.nxb v3_bad_extern.nxb
    cmp_run "reload stress" reload v1.nxb v2.nxb v3_bad_extern.nxb stress
fi
if build source; then
    mkdir -p "$W/s"
    cmp_run "source" source "$T/source" "$W/s"
fi
if build threads; then
    cmp_run "threads" threads "$T/threads"
    cmp_run "threads 8x2" threads "$T/threads" 8 2
fi

# ASan/UBSan господаря з nyxvm-nx (купа nyxvm-nx - своя, mmap; ASan бачить C-бік)
if gcc -std=c11 -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined $INC \
       -o "$W/api_asan" "$T/api/api_test.c" "$LIB" -lm 2>"$W/err"; then
    r1=$(ASAN_OPTIONS=detect_leaks=1 timeout 300 "$W/api_asan" "$W/api.nxb" 2>&1) && r2=$(ASAN_OPTIONS=detect_leaks=1 timeout 300 "$W/api_asan" "$W/api.nxb" stress 2>&1) &&
        ok "api з ASan/UBSan (і stress)" || bad "api з ASan" "$r1$r2"
else bad "api з ASan не зібрався" "$(cat "$W/err")"; fi

# витоки самої nyxvm-nx
if gcc -std=c11 -O1 -Wall -Wextra $INC -o "$W/leak" "$ROOT/nyxvm-nx/api_leak.c" "$LIB" -lm 2>"$W/err"; then
    if r=$(timeout 300 "$W/leak" "$W/api.nxb" 30 2>&1); then ok "${r#✅ }"; else bad "витоки" "$r"; fi
else bad "api_leak не зібрався" "$(cat "$W/err")"; fi

# приклад з вікном - лише збирається (не запускаємо)
CUBE="$ROOT/embed-examples/cube"
if (cd "$CUBE" && NX_PATH=api "$NX" build --bytecode кубик.nx -o "$W/cube.nxb" >/dev/null) &&
   gcc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror $INC -o "$W/cube" "$CUBE/main.c" "$CUBE/plat_x11.c" "$LIB" -lX11 -lm 2>"$W/err"; then
    ok "embed-examples/cube зібрався з libnyxvm-nx.a (не запускався: відкриває вікно)"
else bad "embed-examples/cube" "$(cat "$W/err")"; fi

echo "C API nyxvm-nx: збіглось $pass з $((pass + fail))"
[ $fail = 0 ]
