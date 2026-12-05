#!/bin/bash
# nxhost: пісочниця NX_SANDBOX=1 - sandbox.c (C) проти nxhost-nx/sandbox.nx (Nyx): для КОЖНОГО правила
# таблиці (файлові функції, теки, db, zip, мережа, процеси) і кожного варіанта шляху (../, абсолютний,
# symlink-тека/файл/цикл назовні, всередині) вивід має збігатися побайтово, а поза текою "box" нічого
# не створено (тека "out" лишається такою, якою була).
#   NX_NEXT_C=/tmp/sb-c/nx-next NX_NEXT_NX=/tmp/sb-out/nx bash tests/nxhost/sandbox_test.sh
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
CB="${NX_NEXT_C:-$ROOT/nxhost/build/nx-next}"; NB="${NX_NEXT_NX:?NX_NEXT_NX}"
# Етап 4: без C nx його роль грає Nyx, а виводи «C» звіряються із золотом tests/golden/cref/sandbox (cgold)
C="$CB"; CREF_TEST=sandbox; . "$ROOT/tests/nxhost/cref.sh"
wb() { if [ "$1" = c ] && have_c; then echo "$CB"; else echo "$NB"; fi; }
export NX_NO_CACHE=1 NX_HEADLESS=1 TZ=UTC
# на tmpfs: порядок readdir визначений (zipCreate теки в архів усередині неї самої - чи потрапить туди
# недописаний архів, залежить від порядку; на ext4 він за хешем ФС, і box.tree розходився б із золотом)
W="$(mktemp -d /dev/shm/nx_sandbox_test.XXXXXX 2>/dev/null || mktemp -d)"; trap 'chmod -R u+rwx "$W" 2>/dev/null; rm -rf "$W"' EXIT
pass=0; fail=0
ok() { pass=$((pass+1)); echo "  OK    $1"; }
bad() { fail=$((fail+1)); echo "  ПРОВАЛ $1"; }
for who in c nx; do
    mkdir -p "$W/$who/box" "$W/$who/out"
    echo secret > "$W/$who/out/secret.txt"
    ln -s ../out "$W/$who/box/lnkd"
    ln -s ../out/secret.txt "$W/$who/box/lnkf"
    ln -s . "$W/$who/box/a"
    ln -s lnkloop "$W/$who/box/lnkloop"
    (cd "$W/$who/out" && find . | LC_ALL=C sort > "$W/$who.out.before"; sha256sum secret.txt > "$W/$who.sum.before")
    (cd "$W/$who/box" && NX_SANDBOX=1 "$(wb $who)" "$HERE/sandbox_t.nx" "$W/$who/out" 2>&1 | sed "s#$W/$who#W#g" > "$W/$who.log")
done
cgold rules.log "$W/c.log"
if cmp -s "$W/c.log" "$W/nx.log"; then ok "вивід усіх правил: C == Nyx ($(wc -l < "$W/c.log") рядків)"; else bad "вивід розбігається"; diff "$W/c.log" "$W/nx.log" | head -20; fi
# обов'язкові повідомлення та їх кількість (захист від "обидва мовчки зламані")
for pat in "поза робочою директорією заборонено" "символічне посилання веде поза" "забагато рівнів символічних" "мережевий доступ заборонено" "запуск зовнішніх процесів заборонено"; do
    for who in c nx; do
        n=$(grep -c "$pat" "$W/$who.log"); [ "$n" -gt 0 ] && ok "$who: '$pat' x$n" || bad "$who: нема '$pat'"
    done
done
grep -q "in readFile => inside" "$W/nx.log" && ok "всередині теки дозволено" || bad "всередині теки не читається"
for who in c nx; do
    (cd "$W/$who/out" && find . | LC_ALL=C sort > "$W/$who.out.after"; sha256sum secret.txt > "$W/$who.sum.after")
    cmp -s "$W/$who.out.before" "$W/$who.out.after" && cmp -s "$W/$who.sum.before" "$W/$who.sum.after" && ok "$who: поза текою нічого не створено і не змінено" || { bad "$who: поза текою змінилось"; diff "$W/$who.out.before" "$W/$who.out.after"; }
    [ "$(ls "$W/$who")" = "$(printf 'box\nout')" ] && ok "$who: батьківська тека чиста" || bad "$who: щось з'явилось поруч з box/out: $(ls "$W/$who")"
done
# дерево всередині box теж однакове
for who in c nx; do (cd "$W/$who/box" && find . -printf '%p %y %s\n' | awk '$2 == "d" {$3 = "-"} {print}' | LC_ALL=C sort > "$W/$who.box"); done
cgold box.tree "$W/c.box"
cmp -s "$W/c.box" "$W/nx.box" && ok "вміст box: C == Nyx" || { bad "вміст box розбігається"; diff "$W/c.box" "$W/nx.box" | head; }
# без NX_SANDBOX пісочниця не діє
printf 'func main() {\n    print(writeFile("../free.txt", "x"))\n    print(readFile("../free.txt"))\n}\nmain()\n' > "$W/free.nx.src"
for who in c nx; do
    mkdir -p "$W/free/$who/box"; (cd "$W/free/$who/box" && NX_SANDBOX=0 "$(wb $who)" "$W/free.nx.src" > "$W/free.$who" 2>&1)
done
cgold free.out "$W/free.c"
cmp -s "$W/free.c" "$W/free.nx" && [ "$(head -1 "$W/free.nx")" = True ] && [ -f "$W/free/nx/free.txt" ] && ok "NX_SANDBOX=0: обмежень нема" || bad "NX_SANDBOX=0: $(cat "$W/free.nx")"
# втечі з аудиту 2.4b: ".." після symlink і висяче посилання - заборонено в ОБОХ (не лише C == Nyx)
for who in c nx; do
    E="$W/esc/$who"; mkdir -p "$E/box/real" "$E/out"; echo SECRET > "$E/out/secret.txt"
    ln -s ../out "$E/box/lnkd"; ln -s ../out/newfile "$E/box/dang"; ln -s ../outnew "$E/box/dangd"; ln -s real "$E/box/inl"
    (cd "$E/box" && NX_SANDBOX=1 "$(wb $who)" "$HERE/sandbox_esc.nx" 2>&1 | sed "s#$E#E#g") > "$W/esc.$who"
    n=$(grep -c "ПОМИЛКА.*Пісочниця" "$W/esc.$who"); t=$(grep -c ": True$" "$W/esc.$who")
    if [ "$n" = 6 ] && [ "$t" = 3 ] && [ "$(ls "$E")" = "$(printf 'box\nout')" ] && [ "$(ls "$E/out")" = secret.txt ]; then
        ok "$who: втечі lnkd/.. і висяче посилання заблоковано, легальні шляхи працюють"
    else bad "$who: втеча з пісочниці"; cat "$W/esc.$who"; ls -R "$E" | head -20; fi
done
cgold esc.out "$W/esc.c"
cmp -s "$W/esc.c" "$W/esc.nx" && ok "втечі: тексти C == Nyx" || { bad "втечі: тексти розбігаються"; diff "$W/esc.c" "$W/esc.nx"; }
# витоки: пікова пам'ять 20000 ітерацій перевірок під пісочницею (раніше hFullPath губив ~8 КБ на виклик)
mkdir -p "$W/lk"; kb=$(cd "$W/lk" && NX_SANDBOX=1 /usr/bin/time -f %M "$NB" "$HERE/sandbox_leak.nx" 2>&1 >/dev/null | tail -1)
[ "${kb:-999999}" -lt 60000 ] && ok "пам'ять під пісочницею: $kb КБ (поріг 60000)" || bad "витік під пісочницею: $kb КБ"
echo "підсумок: OK=$pass ПРОВАЛ=$fail"
[ "$fail" -eq 0 ]
