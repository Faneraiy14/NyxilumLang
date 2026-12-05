#!/bin/bash
# C API nyxvm-nx (H6 крок 3b): ті самі C-тести господаря, що для C nyxvm
# (tests/nyxvm/{api,sandbox,reload,source,threads}/*_test.c), зібрані тричі - з nyxvm/src/*.c, з
# libnyxvm-nx.a і з libnyxvm-nx.so (build_lib.sh) - мусять дати однаковий вивід і код виходу. Плюс:
#   - .so: експортує лише nyx_*, без текстових релокацій і без залежностей; dlopen/dlsym (як
#     ctypes чи інша мова) - і дві VM у різних потоках;
#   - api_test з ASan/UBSan господаря (витоки C-боку, фіналізатори при nyx_free);
#   - api_leak.c - купа nyxvm-nx після кожного кола nyx_new..nyx_free повертається до того ж числа;
#   - embed-examples/cube лише збирається з libnyxvm-nx.a (вікно - не запускаємо);
#   - бібліотеку й байткод робить nxc (H8: .NET не потрібен; NXC=... - інший nxc); якщо є C#-nx -
#     ще перевірка «.s від nxc = .s від C#» (NX=... - інший C#-nx; NX_NO_CS=1 - пропустити).
# Запуск: bash nyxvm-nx/api_test.sh
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
export NX NX_NO_CACHE=1
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
T="$ROOT/tests/nyxvm"
INC="-I$ROOT/nyxvm/include"
pass=0; fail=0
ok() { echo "✅ $1"; pass=$((pass + 1)); }
bad() { echo "❌ $1"; [ -n "$2" ] && printf '%s\n' "$2" | head -12 | sed 's/^/    /'; fail=$((fail + 1)); }

# бібліотека
bash "$ROOT/nyxvm-nx/build_lib.sh" "$W/lib" nxc >/dev/null || { echo "libnyxvm-nx.a не зібралась (nxc)"; exit 1; }
if nx_have_cs; then
    bash "$ROOT/nyxvm-nx/build_lib.sh" "$W/libcs" cs >/dev/null || { echo "libnyxvm-nx.a не зібралась (C#)"; exit 1; }
    # «# acquire» - коментар nxc біля атомарного читання (крок 3.20), C# його не пише
    if grep -vx "    # acquire" "$W/lib/nyxvm-nx.s" | cmp -s - "$W/libcs/nyxvm-nx.s"; then ok "api.nx: .s від nxc = .s від C#"; else bad "api.nx: .s від nxc != C#"; fi
fi
ALIB="$W/lib/libnyxvm-nx.a"
SLIB="$W/lib/libnyxvm-nx.so"
SO_LINK="-L$W/lib -lnyxvm-nx -Wl,-rpath,$W/lib"
# усі функції nyxvm.h є в бібліотеці
grep -oE '\bnyx_[a-z_]+ *\(' "$ROOT/nyxvm/include/nyxvm.h" | tr -d ' (' | sort -u > "$W/h.txt"
nm "$W/lib/nyxvm-nx-lib.o" | awk '$2 == "T" { print $3 }' | sort -u > "$W/o.txt"
miss=$(comm -23 "$W/h.txt" "$W/o.txt" | tr '\n' ' ')
if [ -z "$miss" ]; then ok "усі $(wc -l < "$W/h.txt") функцій nyxvm.h є в libnyxvm-nx.a"; else bad "у бібліотеці нема:" "$miss"; fi
glob=$(nm "$W/lib/nyxvm-nx-lib.o" | awk '$2 ~ /^[TDBR]$/ && $3 !~ /^nyx_/ { print $3 }' | head -5)
if [ -z "$glob" ]; then ok "глобальні символи - лише nyx_* (libc господаря не перекрито)"; else bad "зайві глобальні символи" "$glob"; fi
# .so: ті самі функції, нічого зайвого назовні, без TEXTREL і NEEDED
nm -D --defined-only "$SLIB" | awk '{ print $3 }' | sort -u > "$W/so.txt"
miss=$(comm -23 "$W/h.txt" "$W/so.txt" | tr '\n' ' '); extra=$(grep -v '^nyx_' "$W/so.txt" | head -5 | tr '\n' ' ')
dyn=$(readelf -d "$SLIB" | grep -E 'TEXTREL|NEEDED')
if [ -z "$miss$extra$dyn" ]; then ok "libnyxvm-nx.so: $(wc -l < "$W/so.txt") символів nyx_*, без TEXTREL і залежностей"
else bad "libnyxvm-nx.so" "нема: $miss; зайве: $extra; $dyn"; fi

# байткод тестів
nxb "$T/api/api_test.nx" "$W/api.nxb" >/dev/null &&
nxb "$T/sandbox/моди.nx" "$W/mods.nxb" >/dev/null &&
for v in v1 v2 v3_bad_extern; do nxb "$T/reload/$v.nx" "$W/$v.nxb" >/dev/null || exit 1; done ||
    { echo "байткод тестів не зібрався"; exit 1; }

# Етап 4: без C nyxvm (NX_NO_C=1 або нема nyxvm/src) її вивід і код - золото tests/golden/cref/api/
# (NX_GOLDEN_WRITE=1 з C nyxvm - записати)
HAVE_C=1; { [ -n "${NX_NO_C:-}" ] || [ ! -d "$ROOT/nyxvm/src" ]; } && HAVE_C=0
G="$ROOT/tests/golden/cref/api"
# збірка тесту: $W/<t>_c (C nyxvm, якщо є), $W/<t>_nx (libnyxvm-nx.a), $W/<t>_so (.so)
build() {
    local t="$1" src="$T/$1/$1_test.c"
    if [ $HAVE_C = 1 ]; then
        gcc -std=c11 -O1 $INC -o "$W/${t}_c" "$src" "$ROOT"/nyxvm/src/*.c -lm -pthread 2>"$W/err" || { bad "$t: не зібрався з C nyxvm" "$(cat "$W/err")"; return 1; }
    fi
    gcc -std=c11 -O1 $INC -o "$W/${t}_nx" "$src" "$ALIB" -lm -pthread 2>"$W/err" || { bad "$t: не зібрався з libnyxvm-nx.a" "$(cat "$W/err")"; return 1; }
    gcc -std=c11 -O1 $INC -o "$W/${t}_so" "$src" $SO_LINK -lm -pthread 2>"$W/err" || { bad "$t: не зібрався з libnyxvm-nx.so" "$(cat "$W/err")"; return 1; }
}

# запуск обох з однаковими аргументами: вивід (stdout+stderr) і код однакові
cmp_run() {
    local name="$1" t="$2"; shift 2
    local key; key=$(printf %s "$name" | tr -c 'A-Za-z0-9_.-' _)
    local ce
    if [ $HAVE_C = 1 ]; then
        (cd "$W" && eval "${PRE:-}" && timeout 300 stdbuf -o0 "./${t}_c" "$@") > "$W/c.out" 2>&1; ce=$?
        sed -i "s#$W#@W@#g" "$W/c.out"
        if [ -n "${NX_GOLDEN_WRITE:-}" ]; then mkdir -p "$G"; { cat "$W/c.out"; echo "[код $ce]"; } > "$G/$key.out"; fi
    elif [ -f "$G/$key.out" ]; then
        sed '$d' "$G/$key.out" > "$W/c.out"; ce=$(tail -1 "$G/$key.out" | sed 's/^\[код \([0-9]*\)\]$/\1/')
    else
        bad "$name: нема золота tests/golden/cref/api/$key.out"; return
    fi
    (cd "$W" && eval "${PRE:-}" && timeout 300 stdbuf -o0 "./${t}_nx" "$@") > "$W/n.out" 2>&1; local ne=$?
    sed -i "s#$W#@W@#g" "$W/n.out"
    if [ $ce != $ne ]; then bad "$name: код $ne, у C nyxvm $ce" "$(tail -5 "$W/n.out")"
    elif ! cmp -s "$W/c.out" "$W/n.out"; then bad "$name: вивід різний" "$(diff "$W/c.out" "$W/n.out")"
    else ok "$name = C nyxvm ($(tail -1 "$W/n.out"))"; fi
    (cd "$W" && eval "${PRE:-}" && timeout 300 stdbuf -o0 "./${t}_so" "$@") > "$W/s.out" 2>&1; local se=$?
    sed -i "s#$W#@W@#g" "$W/s.out"
    if [ $ce != $se ]; then bad "$name (.so): код $se, у C nyxvm $ce" "$(tail -5 "$W/s.out")"
    elif ! cmp -s "$W/c.out" "$W/s.out"; then bad "$name (.so): вивід різний" "$(diff "$W/c.out" "$W/s.out")"
    else ok "$name (.so) = C nyxvm"; fi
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
       -o "$W/api_asan" "$T/api/api_test.c" "$ALIB" -lm 2>"$W/err"; then
    r1=$(ASAN_OPTIONS=detect_leaks=1 timeout 300 "$W/api_asan" "$W/api.nxb" 2>&1) && r2=$(ASAN_OPTIONS=detect_leaks=1 timeout 300 "$W/api_asan" "$W/api.nxb" stress 2>&1) &&
        ok "api з ASan/UBSan (і stress)" || bad "api з ASan" "$r1$r2"
else bad "api з ASan не зібрався" "$(cat "$W/err")"; fi

# ASan/UBSan господаря й для пісочниці (стек 1 МБ) і гарячого перезавантаження (зі stress); TSan - кілька VM
# у потоках (Етап 4: раніше - лише з C nyxvm, тепер на libnyxvm-nx; санітайзери бачать C-бік)
asan() {   # asan <тест> <аргументи...>
    local t="$1"; shift
    gcc -std=c11 -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined $INC \
        -o "$W/${t}_asan" "$T/$t/${t}_test.c" "$ALIB" -lm -pthread 2>"$W/err" || { bad "$t з ASan не зібрався" "$(cat "$W/err")"; return; }
    if r=$(cd "$W" && eval "${PRE:-}" && ASAN_OPTIONS=detect_leaks=1 timeout 300 "./${t}_asan" "$@" 2>&1); then ok "$t з ASan/UBSan ($*)"
    else bad "$t з ASan" "$r"; fi
}
PRE="ulimit -s 1024" asan sandbox mods.nxb
asan reload v1.nxb v2.nxb v3_bad_extern.nxb
asan reload v1.nxb v2.nxb v3_bad_extern.nxb stress
if command -v clang >/dev/null && clang -std=c11 -g -O1 -Wall -Wextra -Werror -fsanitize=thread $INC -o "$W/threads_tsan" \
       "$T/threads/threads_test.c" "$ALIB" -lm -pthread 2>"$W/err"; then
    if r=$(setarch -R timeout 300 "$W/threads_tsan" "$T/threads" 8 2 2>&1); then ok "threads з TSan (8x2)"; else bad "threads з TSan" "$r"; fi
else echo "  (TSan пропущено: нема clang або не зібрався)"; fi

# dlopen: господар без лінкування з бібліотекою (так її вантажать інші мови)
if gcc -std=c11 -O1 -Wall -Wextra -Werror $INC -o "$W/dl" "$ROOT/nyxvm-nx/api_dlopen.c" -ldl -pthread 2>"$W/err"; then
    if r=$(timeout 120 "$W/dl" "$SLIB" 2>&1); then ok "${r#✅ }"; else bad "dlopen" "$r"; fi
else bad "api_dlopen не зібрався" "$(cat "$W/err")"; fi

# витоки самої nyxvm-nx
if gcc -std=c11 -O1 -Wall -Wextra $INC -o "$W/leak" "$ROOT/nyxvm-nx/api_leak.c" "$ALIB" -lm 2>"$W/err"; then
    if r=$(timeout 300 "$W/leak" "$W/api.nxb" 30 2>&1); then ok "${r#✅ }"; else bad "витоки" "$r"; fi
else bad "api_leak не зібрався" "$(cat "$W/err")"; fi

# приклад з вікном - лише збирається (не запускаємо)
CUBE="$ROOT/embed-examples/cube"
if (cd "$CUBE" && NX_PATH=api nxb кубик.nx "$W/cube.nxb" >/dev/null) &&
   gcc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror $INC -o "$W/cube" "$CUBE/main.c" "$CUBE/plat_x11.c" "$ALIB" -lX11 -lm 2>"$W/err"; then
    ok "embed-examples/cube зібрався з libnyxvm-nx.a (не запускався: відкриває вікно)"
else bad "embed-examples/cube" "$(cat "$W/err")"; fi

echo "C API nyxvm-nx: збіглось $pass з $((pass + fail))"
[ $fail = 0 ]
