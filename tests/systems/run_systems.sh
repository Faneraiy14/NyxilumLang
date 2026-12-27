#!/bin/bash
# Тести системного бекенда x86-64 (SYSTEMS_ROADMAP.md, S1):
#   NN_*.nx + NN_*.expected - вивід побайтово (і "// expect-exit: N");
#   NN_*.nx з c/NN_*.c - зшивка з C (--obj + gcc);
#   gen_arith.py - уся ціла арифметика проти C;
#   gen_float.py - друк float64/float32 проти Python (найкоротший запис);
#   gen_java.py - ділення, d2i/f2l, %, float32, зсуви - побітово проти справжньої Java;
#   errors/*.nx - компіляція має впасти з "// expect-error: текст".
#   tips/*.nx - «Порада: ...» під помилкою ("// expect-tip: текст" або "// no-tip").
#   oom/*.nx - забракло пам'яті: повідомлення й код 1.
#   learn/*.nx - нові фішки (LEARN_ROADMAP B), лише nxc: вивід = learn/*.expected.
#   check/*.nx - nxc --check (B6): текст помилки пам'яті в stderr і код виходу.
#   opt_* - [0-9]*.nx і learn/*.nx ще раз з nxc -O (Q2): вивід той самий.
# Запуск: bash tests/systems/run_systems.sh   (NXC=... - інший nxc; NX=... - C#-nx для порівнянь «= C#»,
#   без нього вони пропускаються; H8: компілює лише nxc, .NET не потрібен)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
PRE="$PRELUDE"
export NX_LIB="$LIB"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
pass=0; fail=0
ok() { echo "✅ $1"; pass=$((pass + 1)); }
bad() { echo "❌ $1"; [ -n "$2" ] && printf '%s\n' "$2" | head -8 | sed 's/^/    /'; fail=$((fail + 1)); failed_names="$failed_names $1"; }

for f in [0-9]*.nx; do
    n="${f%.nx}"
    if [ -f "c/$n.c" ]; then
        if out=$("$NXC" "$f" -o "$W/$n.s" --obj --prelude "$PRE" --lib "$LIB" 2>&1) && as --64 "$W/$n.s" -o "$W/$n.o" && gcc -O2 -w "c/$n.c" "$W/$n.o" -o "$W/$n.bin" 2>"$W/err" && res=$("$W/$n.bin" 2>&1); then ok "$n (з C)"; else bad "$n (з C)" "$out$(cat "$W/err" 2>/dev/null)$res"; fi
        continue
    fi
    if ! out=$(nxc_elf "$f" "$W/$n" 2>&1); then bad "$n" "$out"; continue; fi
    # кожен тест - у своїй порожній теці, з аргументами й змінною оточення (для 11_files)
    mkdir -p "$W/run_$n"
    (cd "$W/run_$n" && NX_TEST_VAR=значення "$W/$n" "перший аргумент" two) > "$W/$n.out" 2>&1; code=$?
    want=$(grep -oP '^// expect-exit: \K[0-9]+' "$f"); want=${want:-0}
    if ! cmp -s "$n.expected" "$W/$n.out"; then bad "$n" "$(diff "$n.expected" "$W/$n.out")"
    elif [ "$code" != "$want" ]; then bad "$n" "код виходу $code, очікувався $want"
    else ok "$n"; fi
done

# sys/sound не тягне sys/std: програма зі СВОЇМ std.nx (ті самі імена StrBuf...) компілюється й грає на "null"
if out=$(nxc_elf snd_ownstd/main.nx "$W/snd_ownstd" 2>&1); then
    if res=$("$W/snd_ownstd" 2>/dev/null) && [ "$res" = "$(cat snd_ownstd/main.expected)" ]; then ok "snd_ownstd (sys/sound + власний std)"; else bad "snd_ownstd" "$res"; fi
else bad "snd_ownstd" "$out"; fi

# Q2: ті самі програми з -O (оптимізації кодогенерації) - вивід і код виходу не мають змінитися
for f in [0-9]*.nx learn/*.nx; do
    n="${f%.nx}"; [ -f "c/$(basename "$n").c" ] && continue
    on="opt_$(basename "$n")"
    if ! out=$(nxc_elf "$f" "$W/$on" -O 2>&1); then bad "$on" "$out"; continue; fi
    mkdir -p "$W/run_$on"
    (cd "$W/run_$on" && NX_TEST_VAR=значення "$W/$on" "перший аргумент" two) > "$W/$on.out" 2>&1; code=$?
    want=$(grep -oP '^// expect-exit: \K[0-9]+' "$f"); want=${want:-0}
    if ! cmp -s "$n.expected" "$W/$on.out"; then bad "$on" "$(diff "$n.expected" "$W/$on.out")"
    elif [ "$code" != "$want" ]; then bad "$on" "код виходу $code, очікувався $want"
    else ok "$on"; fi
done

# Безпечні зрізи (import "sys/slice"): s[i] з перевіркою меж - stdout+stderr побайтово як slice/*.expected
# і «// expect-exit: код» (індекс поза межами - помилка з файлом і рядком, код 1); те саме з -O.
for f in slice/*.nx; do
    for o in "" -O; do
        n="slice_$(basename "${f%.nx}")${o:+_O}"
        if ! out=$(nxc_elf "$f" "$W/$n" $o 2>&1); then bad "$n" "$out"; continue; fi
        "$W/$n" > "$W/$n.out" 2>&1; code=$?
        wexit=$(grep -oP '^// expect-exit: \K[0-9]+' "$f")
        if ! cmp -s "${f%.nx}.expected" "$W/$n.out"; then bad "$n" "$(diff "${f%.nx}.expected" "$W/$n.out")"
        elif [ "$code" != "${wexit:-0}" ]; then bad "$n" "код $code, чекав ${wexit:-0}"
        else ok "$n"; fi
    done
    # s[i] зрізу межі перевіряє сам, а бібліотека - довірена: nxc --safe не має про що попереджати
    n="slice_safe_$(basename "${f%.nx}")"
    if ! "$NXC" "$f" -o "$W/$n.s" --safe --prelude "$PRE" --lib "$LIB" 2> "$W/$n.err"; then bad "$n" "$(head -c 300 "$W/$n.err")"
    elif ! grep -qF "небезпечних операцій поза unsafe { } немає" "$W/$n.err"; then bad "$n" "$(head -c 300 "$W/$n.err")"
    else ok "$n"; fi
done

# HTTP: нативний сервер віддає файли, curl їх забирає (S7)
if nxc_elf http_server.nx "$W/hs" >/dev/null 2>&1; then
    H="$W/www"; mkdir -p "$H/sub"; head -c 300000 /dev/urandom > "$H/big.bin"; echo "привіт" > "$H/sub/a.txt"
    "$W/hs" "$H" "$W/port" & hp=$!
    for _ in $(seq 50); do [ -s "$W/port" ] && break; sleep 0.1; done
    P=$(cat "$W/port" 2>/dev/null)
    r1=$(curl -s "http://127.0.0.1:$P/big.bin" | cmp - "$H/big.bin" && echo ok)
    r2=$(curl -s "http://127.0.0.1:$P/sub/a.txt")
    r3=$(curl -s -o /dev/null -w "%{http_code}" "http://127.0.0.1:$P/нема")
    r4=$(curl -s -o /dev/null -w "%{http_code}" --path-as-is "http://127.0.0.1:$P/../etc/passwd")
    curl -s "http://127.0.0.1:$P/quit" >/dev/null
    for _ in $(seq 30); do kill -0 $hp 2>/dev/null || break; sleep 0.1; done
    if [ "$r1$r2$r3$r4" = "okпривіт404403" ] && ! kill -0 $hp 2>/dev/null; then ok "HTTP-сервер на Nx: curl забрав 300 КБ, 404, 403, зупинка"
    else kill $hp 2>/dev/null; bad "HTTP-сервер" "файл:$r1 текст:$r2 нема:$r3 вихід:$r4"; fi
else bad "HTTP-сервер" "не скомпілювався"; fi

# S8: лексер і парсер на Nx (selfhost/) дають те саме, що C# (nx dump-tokens / nx dump-ast), на всіх .nx
# репозиторію, включно з selfhost_cases/ (крайні випадки й помилки - текст помилки теж має збігтися).
# H8: без C#-nx - золото tests/golden/dump/{tokens,ast}.idx: рядок «sha256(шлях+вміст) код sha256(виводу)».
# Ключ за вмістом: файл, змінений чи доданий після заморозки C#, лічиться як «без золота», не провал.
# NX_GOLDEN_WRITE=1 з C# - перезаписати індекси.
if nxc_elf ../../selfhost/dump_tokens.nx "$W/dt" >/dev/null 2>&1 &&
   nxc_elf ../../selfhost/dump_ast.nx "$W/da" >/dev/null 2>&1; then
    GD="$ROOT/tests/golden/dump"
    live=""; { nx_have_cs && [ -z "${NX_USE_GOLDEN:-}" ]; } || [ -n "${NX_GOLDEN_WRITE:-}" ] && live=1
    [ -n "${NX_GOLDEN_WRITE:-}" ] && { mkdir -p "$GD"; : > "$W/tokens.idx"; : > "$W/ast.idx"; }
    lt=0; ln=0; lbad=""; pbad=""
    while IFS= read -r f; do
        lt=$((lt + 1))
        key=$({ printf '%s\n' "$f"; cat "$f"; } | sha256sum | cut -c1-32)
        "$W/dt" "$f" > "$W/ln.out" 2>&1; lne=$?
        "$W/da" "$f" > "$W/pn.out" 2>&1; pne=$?
        if [ -n "$live" ]; then
            "$NX" dump-tokens "$f" > "$W/lc.out" 2>&1; lce=$?
            "$NX" dump-ast "$f" > "$W/pc.out" 2>&1; pce=$?
            if [ $lce != $lne ] || ! cmp -s "$W/lc.out" "$W/ln.out"; then lbad="$lbad $f"; fi
            if [ $pce != $pne ] || ! cmp -s "$W/pc.out" "$W/pn.out"; then pbad="$pbad $f"; fi
            if [ -n "${NX_GOLDEN_WRITE:-}" ]; then
                echo "$key $lce $(sha256sum < "$W/lc.out" | cut -c1-32)" >> "$W/tokens.idx"
                echo "$key $pce $(sha256sum < "$W/pc.out" | cut -c1-32)" >> "$W/ast.idx"
            fi
        else
            lg=$(grep -m1 "^$key " "$GD/tokens.idx" 2>/dev/null); pg=$(grep -m1 "^$key " "$GD/ast.idx" 2>/dev/null)
            [ -n "$lg" ] && [ -n "$pg" ] || { ln=$((ln + 1)); continue; }
            [ "$lg" = "$key $lne $(sha256sum < "$W/ln.out" | cut -c1-32)" ] || lbad="$lbad $f"
            [ "$pg" = "$key $pne $(sha256sum < "$W/pn.out" | cut -c1-32)" ] || pbad="$pbad $f"
        fi
    done < <(cd ../.. && git -c core.quotePath=false ls-files '*.nx' | grep -v '^tests/systems/learn/' | while IFS= read -r nf; do grep -q '^// friendly-only: C# не знає' "$nf" || printf '%s\n' "$nf"; done | sed 's|^|../../|')
    [ -n "${NX_GOLDEN_WRITE:-}" ] && { sort -u "$W/tokens.idx" > "$GD/tokens.idx"; sort -u "$W/ast.idx" > "$GD/ast.idx"; }
    src=$([ -n "$live" ] && echo "C#" || echo "золото C#, без золота (змінені після заморозки): $ln")
    if [ -z "$lbad" ]; then ok "лексер на Nx = C# ($lt файлів; $src)"; else bad "лексер на Nx" "$lbad"; fi
    if [ -z "$pbad" ]; then ok "парсер на Nx = C# ($lt файлів; $src)"; else bad "парсер на Nx" "$pbad"; fi
else bad "лексер/парсер на Nx" "selfhost/dump_*.nx не скомпілювались"; fi

# .s від C# проти nxc: рядок «    # acquire» (мітка atomicLoad для перекладу в ARM64 ldar, крок 3.20) -
# лише коментар, якого заморожений C# не пише; порівнюємо без нього.
# Так само прибираємо виклик __nx_run_exit_hook після main у точці входу Linux (5 рядків:
# push/sub/call/add/pop, S10 - скидання stdio libc для sys/dyn): його додали в nxc після заморозки,
# C# його не пише. Решта .s мусить збігатися як раніше.
# через тимчасовий файл, а не <(grep ...): cmp -s виходить на першій різниці, і grep сипав «Broken pipe»;
# перша різниця (diff, 6 рядків) іде в $cdiff - у звіті видно, що саме розійшлось, а не лише імена
cdiff=""
cmp_cs() {
    grep -vx '    # acquire' "$2" 2>/dev/null | awk '
        { b[n++] = $0 }
        n == 5 {
            if (b[0] == "    push %rax" && b[1] == "    sub $8, %rsp" && b[2] == "    call __nx_run_exit_hook" &&
                b[3] == "    add $8, %rsp" && b[4] == "    pop %rax") { n = 0; next }
            print b[0]; for (i = 1; i < 5; i++) b[i - 1] = b[i]; n = 4
        }
        END { for (i = 0; i < n; i++) print b[i] }' > "$W/cmp_nx.s"
    cmp -s "$1" "$W/cmp_nx.s" && return 0
    [ -n "$cdiff" ] || cdiff="$(basename "$1") / $(basename "$2"): $(diff "$1" "$W/cmp_nx.s" 2>&1 | head -6)"
    return 1
}

# S8 крок 5: компілятор на Nx (selfhost/nxc.nx) дає побайтово той самий .s, що C#, на всіх тестах;
# розкрутка: nxc (з насіння, tests/common.sh) збирає себе -> стадія 2, вона знову себе -> стадія 3; .s однакові
# (.s = C# і тексти помилок = C# - лише коли C#-nx є)
if cp "$NXC" "$W/nxc" && "$W/nxc" ../../selfhost/nxc.nx -o "$W/nxc.s" --prelude "$PRE" >/dev/null 2>&1; then
  if ! nx_have_cs; then echo "⚠️  C#-nx нема - «.s nxc = C#» пропущено (свідомо: після заморозки еталон .s - сам nxc, H8_AUDIT §5 крок 7)"
  else
    cbad=""; cn=0; cskip=""
    # + драйвери перехресних тестів lib/sys (H4): там уживаються всі модулі sys/*; + nyxvm на Nyx (H6)
    # і multi_test (кілька VM nyxvm-nx у потоках, H6 крок 3a), і api.nx - C API бібліотекою (--obj, крок 3b)
    for f in [0-9]*.nx http_server.nx json_cross.nx regex_cross.nx aead_cross.nx sha2_cross.nx sha3_cross.nx mlkem_cross.nx mldsa_cross.nx ed_sign_cross.nx ec_sign_cross.nx argon2_cross.nx x509_dump.nx rsa_cross.nx tls_get.nx zip/zip_make.nx zip/zip_read.nx net/sys_server.nx net/sys_client.nx net/dns_lookup.nx ../../nyxvm-nx/nyxvm.nx ../../nyxvm-nx/multi_test.nx ../../nyxvm-nx/api.nx; do
        n="${f%.nx}"; n="${n//\//_}"; o=""; [ -f "c/$n.c" ] && o="--obj"
        case "$f" in */nyxvm-nx/api.nx) o="--obj" ;; esac
        "$NX" compile-native "$f" -o "$W/cs_$n" --target linux-x64 $o >/dev/null 2>&1
        "$W/nxc" "$f" -o "$W/nx_$n.s" $o --prelude "$PRE" >/dev/null 2>&1
        # C# не збирає тест (sys/dyn - динамічний ELF, з'явився після cs-final), а nxc зібрав: не провал,
        # а «C# не вміє»; список видно в рядку OK. Якщо не зібрав і nxc - це провал, як раніше
        if [ ! -s "$W/cs_$n.s" ] && [ -s "$W/nx_$n.s" ]; then cskip="$cskip $n"; continue; fi
        cn=$((cn + 1)); cmp_cs "$W/cs_$n.s" "$W/nx_$n.s" || cbad="$cbad $n"
    done
    for f in errors/*.nx; do
        grep -q '^// friendly-only' "$f" && continue
        c=$("$NX" compile-native "$f" -o "$W/ce" --target linux-x64 2>&1); n=$(NX_DIAG_PLAIN=1 "$W/nxc" "$f" -o "$W/ne.s" --prelude "$PRE" 2>&1)
        cn=$((cn + 1)); [ "$c" = "$n" ] || { cbad="$cbad $f"; [ -n "$cdiff" ] || cdiff="$f: C# «$(printf '%s' "$c" | head -2)» / nxc «$(printf '%s' "$n" | head -2)»"; }
    done
    # H7: інструменти на Nyx (tools/: форматер, лінтер, менеджер пакетів, REPL) - .s від nxc = C#
    for f in ../../tools/nxfmt.nx ../../tools/nxlint.nx ../../tools/nxpkg.nx ../../tools/nxrepl.nx; do
        n="tools_$(basename "${f%.nx}")"
        "$NX" compile-native "$f" -o "$W/cs_$n" --target linux-x64 >/dev/null 2>&1
        "$W/nxc" "$f" -o "$W/nx_$n.s" --prelude "$PRE" >/dev/null 2>&1
        cn=$((cn + 1)); cmp_cs "$W/cs_$n.s" "$W/nx_$n.s" || cbad="$cbad $n"
    done
    if [ -z "$cbad" ]; then ok "компілятор на Nx = C# ($cn файлів: .s і тексти помилок${cskip:+; C# не збирає, новіше за cs-final:$cskip})"; else bad "компілятор на Nx" "$cbad
$cdiff"; fi
  fi
    mkdir -p "$W/b2" "$W/b3"
    if "$W/nxc" ../../selfhost/nxc.nx -o "$W/b2/nxc.s" --prelude "$PRE" && (cd "$W/b2" && as --64 nxc.s -o nxc.o && ld -m elf_x86_64 nxc.o -o nxc) &&
       "$W/b2/nxc" ../../selfhost/nxc.nx -o "$W/b3/nxc.s" --prelude "$PRE" && (cd "$W/b3" && as --64 nxc.s -o nxc.o && ld -m elf_x86_64 nxc.o -o nxc) &&
       cmp -s "$W/nxc.s" "$W/b2/nxc.s" && cmp -s "$W/b2/nxc.s" "$W/b3/nxc.s" && cmp -s "$W/b2/nxc" "$W/b3/nxc"; then
        ok "розкрутка: стадія 2 == стадія 3 == nxc ($(nx_have_cs && echo '= C#, ')$(wc -l < "$W/b2/nxc.s") рядків .s, бінарники однакові)"
    else bad "розкрутка" "стадії різняться"; fi
else bad "компілятор на Nx" "selfhost/nxc.nx не скомпілювався"; fi

# asm("...") з не тими операндами - зрозуміла помилка, а не хибні байти (аудит 27.12.2026)
abad=""
for line in 'pshufd $78, %xmm2' 'pslldq $8, (%rax)' 'movdqu (%rax), (%rbx)' 'movdqu %rax, %xmm1' 'aesenc %xmm1, (%rax)' 'pshufb %rax, %xmm0' 'pclmulqdq $300, %xmm1, %xmm2' 'paddd %xmm1'; do
    printf 'func main() -> int32 {\n    asm("%s")\n    return 0\n}\n' "$line" > "$W/badasm.nx"
    out=$(nxc_elf "$W/badasm.nx" "$W/badasm" 2>&1); code=$?
    [ $code = 1 ] && grep -qF "$line" <<<"$out" || abad="$abad «$line» (код $code: $(head -c 100 <<<"$out"))"
done
if [ -z "$abad" ]; then ok "asm: хибні операнди xmm - помилка"; else bad "asm: хибні операнди xmm" "$abad"; fi

# S8 крок 6: власний асемблер і ELF (selfhost/asm.nx, nxc --elf) - без GNU as і ld:
# тести працюють так само; кодування інструкцій = GNU as; розкрутка через --elf дає однакові бінарники
if [ -x "$W/nxc" ]; then
    ebad=""; en=0; lsts=""
    for f in [0-9]*.nx; do
        n="${f%.nx}"; [ -f "c/$n.c" ] && continue
        en=$((en + 1)); mkdir -p "$W/erun_$n"
        if ! "$W/nxc" "$f" -o "$W/el_$n" --elf --listing "$W/el_$n.lst" --prelude "$PRE" >/dev/null 2>&1; then ebad="$ebad $n"; continue; fi
        lsts="$lsts $W/el_$n.lst"
        (cd "$W/erun_$n" && NX_TEST_VAR=значення "$W/el_$n" "перший аргумент" two) > "$W/el_$n.out" 2>&1; code=$?
        want=$(grep -oP '^// expect-exit: \K[0-9]+' "$f"); want=${want:-0}
        { cmp -s "$n.expected" "$W/el_$n.out" && [ "$code" = "$want" ]; } || ebad="$ebad $n"
    done
    if [ -z "$ebad" ]; then ok "власний асемблер: $en тестів без as/ld працюють так само"; else bad "власний асемблер" "$ebad"; fi
    printf '.section .text\n_start:\n' > "$W/cases.s"; cat asm_cases.s >> "$W/cases.s"
    "$W/nxc" --asm "$W/cases.s" -o "$W/cases" --elf --listing "$W/cases.lst" >/dev/null 2>&1
    if r=$(python3 asm_vs_gnu.py "$W/cases.lst" $lsts "$W" 2>&1); then ok "власний асемблер: кодування = GNU as ($r різних інструкцій)"; else bad "кодування != GNU as" "$r"; fi
    mkdir -p "$W/e2" "$W/e3"
    if "$W/nxc" ../../selfhost/nxc.nx -o "$W/e2/nxc" --elf --prelude "$PRE" && "$W/e2/nxc" ../../selfhost/nxc.nx -o "$W/e3/nxc" --elf --prelude "$PRE" &&
       "$W/e3/nxc" ../../selfhost/nxc.nx -o "$W/e3/nxc2" --elf --prelude "$PRE" && cmp -s "$W/e2/nxc" "$W/e3/nxc" && cmp -s "$W/e3/nxc" "$W/e3/nxc2" &&
       "$W/e3/nxc" ../../selfhost/nxc.nx -o "$W/e3/nxc.s" --prelude "$PRE" && cmp -s "$W/e3/nxc.s" "$W/nxc.s"; then
        ok "розкрутка без as/ld: стадії 2, 3, 4 однакові ($(wc -c < "$W/e2/nxc") байт), .s = стадії 1"
    else bad "розкрутка без as/ld" "стадії різняться"; fi
fi

python3 gen_arith.py "$W/a.nx" "$W/a.c"
if gcc -O0 -w "$W/a.c" -o "$W/a_c" && "$W/a_c" > "$W/a_c.out" && nxc_elf "$W/a.nx" "$W/a_nx" >/dev/null 2>&1 && "$W/a_nx" > "$W/a_nx.out" && cmp -s "$W/a_c.out" "$W/a_nx.out"; then
    ok "арифметика проти C ($(wc -l < "$W/a_c.out") результатів)"
    if nx_have_cs; then "$NX" compile-native "$W/a.nx" -o "$W/a_cs" --target linux-x64 >/dev/null 2>&1; "$NXC" "$W/a.nx" -o "$W/a_n.s" --prelude "$PRE" >/dev/null 2>&1; cdiff=""; cmp_cs "$W/a_cs.s" "$W/a_n.s" && ok "арифметика: nxc = C# (.s)" || bad "арифметика: nxc != C# (.s)" "$cdiff"; fi
else bad "арифметика проти C" "$(diff "$W/a_c.out" "$W/a_nx.out" 2>&1 | head -5)"; fi

for seed in 1 2; do
    python3 gen_float.py "$W/f.nx" "$W/f.exp" $seed
    if nxc_elf "$W/f.nx" "$W/f" >/dev/null 2>&1 && "$W/f" > "$W/f.out" && cmp -s "$W/f.exp" "$W/f.out"; then
        ok "друк дробових проти Python, seed $seed ($(wc -l < "$W/f.exp") чисел)"
    else bad "друк дробових, seed $seed" "$(diff "$W/f.exp" "$W/f.out" 2>&1 | head -5)"; fi
done

if command -v java >/dev/null; then
    mkdir -p "$W/jv"
    for seed in 1 2; do
        python3 gen_java.py "$W/j.nx" "$W/jv/Out.java" $seed
        if (cd "$W/jv" && java Out.java > "$W/j.exp") && nxc_elf "$W/j.nx" "$W/j" >/dev/null 2>&1 && "$W/j" > "$W/j.out" && cmp -s "$W/j.exp" "$W/j.out"; then
            ok "числа як у Java, seed $seed ($(wc -l < "$W/j.exp") результатів)"
        else bad "числа як у Java, seed $seed" "$(diff "$W/j.exp" "$W/j.out" 2>&1 | head -5)"; fi
    done
else echo "⚠️  Java не знайдено - порівняння з Java пропущено"; fi

for f in errors/*.nx; do
    want=$(grep -oP '^// expect-error: \K.+' "$f")
    out=$(nxc_elf "$f" "$W/e" 2>&1)
    if [ $? -ne 0 ] && printf '%s' "$out" | grep -qF "$want"; then ok "помилка: $(basename "$f" .nx)"; else bad "помилка: $(basename "$f" .nx)" "чекав «$want», отримав: $out"; fi
done
# «Порада: ...» під помилкою (selfhost/hints.nx): «// expect-tip: текст» або «// no-tip» - поради бути не має
for f in tips/*.nx; do
    want=$(grep -oP '^// expect-tip: \K.+' "$f")
    out=$(nxc_elf "$f" "$W/e" 2>&1); code=$?
    tip=$(printf '%s' "$out" | grep -F "  Порада: ")
    if [ $code -eq 0 ]; then bad "порада: $(basename "$f" .nx)" "мало не скомпілюватись"
    elif { [ -n "$want" ] && printf '%s' "$tip" | grep -qF -- "$want"; } || { [ -z "$want" ] && [ -z "$tip" ]; }; then ok "порада: $(basename "$f" .nx)"
    else bad "порада: $(basename "$f" .nx)" "чекав «${want:-нічого}», отримав: $out"; fi
done
# зіпсовані дані для розбирачів lib/sys (картинки, шрифт, JSON, DNS, HTTP, архіви...) з пам'яттю-«огорожею»
if out=$(NXC="$NXC" bash ../fuzz/sys/run.sh 300 2>&1); then ok "$(printf '%s\n' "$out" | tail -1)"; else bad "фазинг lib/sys" "$out"; fi
# забракло пам'яті (oom/*.nx під ulimit -v): дрібний alloc і spawn кажуть про це й виходять з кодом 1, а не падають
for f in oom/*.nx; do
    n="oom_$(basename "${f%.nx}")"
    if ! out=$(nxc_elf "$f" "$W/$n" 2>&1); then bad "$n" "$out"; continue; fi
    out=$(ulimit -c 0; ulimit -v 200000; timeout 60 "$W/$n" 2>&1); code=$?
    if [ $code -eq 1 ] && [ "$out" = "Забракло пам'яті: система більше не дає її програмі" ]; then ok "$n"; else bad "$n" "код $code: $out"; fi
done
# LEARN (LEARN_ROADMAP, B): нові фішки мови, яких C# не знає (const...) - лише nxc, вивід як .expected
for f in learn/*.nx; do
    n="learn_$(basename "${f%.nx}")"
    if ! out=$(nxc_elf "$f" "$W/$n" 2>&1); then bad "$n" "$out"; continue; fi
    "$W/$n" > "$W/$n.out" 2>&1
    if cmp -s "${f%.nx}.expected" "$W/$n.out"; then ok "$n"; else bad "$n" "$(diff "${f%.nx}.expected" "$W/$n.out")"; fi
done
# LEARN B6: nxc --check - помилки пам'яті під час виконання. «// expect-check: текст» - у stderr (порожньо -
# stderr має бути порожнім), «// expect-exit: код»
for f in check/*.nx; do
    n="check_$(basename "${f%.nx}")"
    if ! out=$("$NXC" "$f" -o "$W/$n" --elf --check --prelude "$PRE" --lib "$LIB" 2>&1); then bad "$n" "$out"; continue; fi
    "$W/$n" > /dev/null 2> "$W/$n.err"; code=$?
    want=$(grep -oP '^// expect-check: \K.*' "$f"); wexit=$(grep -oP '^// expect-exit: \K[0-9]+' "$f")
    if [ "$code" != "${wexit:-0}" ]; then bad "$n" "код $code, чекав ${wexit:-0}: $(head -c 300 "$W/$n.err")"
    elif [ -z "$want" ] && [ -s "$W/$n.err" ]; then bad "$n" "stderr не порожній: $(head -c 300 "$W/$n.err")"
    elif [ -n "$want" ] && ! grep -qF "$want" "$W/$n.err"; then bad "$n" "чекав «$want», отримав: $(head -c 300 "$W/$n.err")"
    else ok "$n"; fi
done
# unsafe { } / unsafe func і nxc --safe: з --safe код той самий (.s побайтово, і з -O), у stderr - перелік
# небезпечних місць поза unsafe як unsafe/*.safe, вивід програми як unsafe/*.expected; у байткоді - чесна помилка.
for f in unsafe/*.nx; do
    n="unsafe_$(basename "${f%.nx}")"
    if ! out=$("$NXC" "$f" -o "$W/$n.s" --prelude "$PRE" --lib "$LIB" 2>&1); then bad "$n" "$out"; continue; fi
    if ! "$NXC" "$f" -o "$W/$n.safe.s" --safe --prelude "$PRE" --lib "$LIB" 2> "$W/$n.err"; then bad "$n" "--safe: $(head -c 300 "$W/$n.err")"; continue; fi
    "$NXC" "$f" -o "$W/$n.O.s" -O --prelude "$PRE" --lib "$LIB" 2>/dev/null
    "$NXC" "$f" -o "$W/$n.Osafe.s" -O --safe --prelude "$PRE" --lib "$LIB" 2>/dev/null
    if ! cmp -s "$W/$n.s" "$W/$n.safe.s" || ! cmp -s "$W/$n.O.s" "$W/$n.Osafe.s"; then bad "$n" "--safe змінив код"; continue; fi
    if ! cmp -s "${f%.nx}.safe" "$W/$n.err"; then bad "$n" "$(diff "${f%.nx}.safe" "$W/$n.err")"; continue; fi
    if ! out=$(nxc_elf "$f" "$W/$n" 2>&1); then bad "$n" "$out"; continue; fi
    "$W/$n" > "$W/$n.out" 2>&1
    if ! cmp -s "${f%.nx}.expected" "$W/$n.out"; then bad "$n" "$(diff "${f%.nx}.expected" "$W/$n.out")"
    else ok "$n"; fi
done
if out=$("$NXC" --bytecode unsafe/wrapped.nx -o "$W/us.nxb" --lib "$LIB" 2>&1); then bad "unsafe у байткоді" "мала бути помилка"
elif printf '%s' "$out" | grep -qF "unsafe { } має сенс лише в системному режимі"; then ok "unsafe у байткоді - чесна помилка"
else bad "unsafe у байткоді" "$out"; fi
# Контракти функцій (requires/ensures): порушення під час роботи - stdout+stderr побайтово як contract/*.expected
# і «// expect-exit: код»; те саме з -O. З --no-contracts умови не перевіряються (код 0).
for f in contract/*.nx; do
    for o in "" -O; do
        n="contract_$(basename "${f%.nx}")${o:+_O}"
        if ! out=$(nxc_elf "$f" "$W/$n" $o 2>&1); then bad "$n" "$out"; continue; fi
        "$W/$n" > "$W/$n.out" 2>&1; code=$?
        wexit=$(grep -oP '^// expect-exit: \K[0-9]+' "$f")
        if ! cmp -s "${f%.nx}.expected" "$W/$n.out"; then bad "$n" "$(diff "${f%.nx}.expected" "$W/$n.out")"
        elif [ "$code" != "${wexit:-0}" ]; then bad "$n" "код $code, чекав ${wexit:-0}"
        else ok "$n"; fi
    done
done
res=""
if nxc_elf contract/ensures_abs.nx "$W/nocon" --no-contracts >/dev/null 2>&1 && res=$("$W/nocon" 2>&1) && [ "$res" = "$(printf '4\n-3')" ]; then ok "contract --no-contracts (умови не перевіряються)"
else bad "contract --no-contracts" "$res"; fi
# Доведення контрактів під час збірки (selfhost/prove.nx): звіт nxc --prove - як prove/*.prove, порушення - код 1 і
# без --prove лише попередження; вивід програми - як prove/*.expected (і з -O, і коли перевіряється все: NX_DIAG_PLAIN=1
# вимикає доведення).
for f in prove/*.nx; do
    n="prove_$(basename "${f%.nx}")"
    "$NXC" "$f" -o "$W/$n.p" --elf --prove --prelude "$PRE" --lib "$LIB" 2> "$W/$n.err"; code=$?
    wcode=0; grep -q ': помилка: ' "${f%.nx}.prove" && wcode=1
    if ! cmp -s "${f%.nx}.prove" "$W/$n.err"; then bad "$n --prove" "$(diff "${f%.nx}.prove" "$W/$n.err")"
    elif [ $code != $wcode ]; then bad "$n --prove" "код $code, чекав $wcode"
    else ok "$n --prove"; fi
    for o in "" -O plain; do
        if [ "$o" = plain ]; then out=$(NX_DIAG_PLAIN=1 nxc_elf "$f" "$W/$n$o" 2>&1); else out=$(nxc_elf "$f" "$W/$n$o" $o 2>&1); fi
        if [ $? != 0 ]; then bad "$n $o" "$out"; continue; fi
        if [ "$o" != plain ] && [ "$(printf '%s\n' "$out" | grep -c ': попередження: ')" != "$(grep -c ': помилка: ' "${f%.nx}.prove")" ]; then bad "$n $o" "попередження: $out"; continue; fi
        "$W/$n$o" > "$W/$n.out" 2>&1; code=$?
        wexit=$(grep -oP '^// expect-exit: \K[0-9]+' "$f")
        if ! cmp -s "${f%.nx}.expected" "$W/$n.out"; then bad "$n $o" "$(diff "${f%.nx}.expected" "$W/$n.out")"
        elif [ "$code" != "${wexit:-0}" ]; then bad "$n $o" "код $code, чекав ${wexit:-0}"
        else ok "$n${o:+ $o}"; fi
    done
done
# доведені ensures справді зникають із коду: у proven.nx лишаються тільки перевірки requires
"$NXC" prove/proven.nx -o "$W/pr.s" --prelude "$PRE" --lib "$LIB" 2>/dev/null; NX_DIAG_PLAIN=1 "$NXC" prove/proven.nx -o "$W/pr0.s" --prelude "$PRE" --lib "$LIB" 2>/dev/null
nr=$(grep -c '^    requires' prove/proven.nx); a=$(grep -c 'call __nx_contract_fail' "$W/pr.s"); b=$(grep -c 'call __nx_contract_fail' "$W/pr0.s")
if [ "$a" = "$nr" ] && [ "$b" -gt "$a" ]; then ok "prove: доведені ensures не перевіряються (перевірок $a замість $b)"; else bad "prove: кількість перевірок" "requires $nr, з доведенням $a, без $b"; fi
# випадкові програми: «доведено» ніколи не порушується, «порушено» ніколи не проходить, поведінка та сама
if out=$(python3 prove_fuzz.py "$NXC" "$ROOT" 1 60 2>&1); then ok "prove: випадкові програми ($(printf '%s\n' "$out" | tail -1))"; else bad "prove: випадкові програми" "$out"; fi
# динамічний режим (байткод) знає контракти з 19.12: tests/test_contracts.nx збирається nxc --bytecode
# (виконання й звірка з компілятором nx - tests/run_all.sh і selfhost/test_frontends.sh)
if out=$("$NXC" --bytecode ../test_contracts.nx -o "$W/con.nxb" --lib "$LIB" 2>&1); then ok "contract у байткоді збирається"
else bad "contract у байткоді" "$out"; fi
echo "======================================"
echo "Успішно: $pass | Провалено: $fail${failed_names:+ (провалені:$failed_names)}"
[ $fail = 0 ]
