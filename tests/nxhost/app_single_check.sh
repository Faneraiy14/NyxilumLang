#!/bin/bash
# app_single_check.sh - програма одним файлом (nxhost-nx/apppkg.nx): nx з дописаним пакетом розпаковує його в
# кеш ($XDG_CACHE_HOME/nyxilum-apps/<ім'я>-<хеш>/) і запускає головний .nxb з аргументами; scriptDir - тека
# пакета (ресурси поруч); повторний запуск бере готову теку; перейменований файл працює; зіпсований хеш,
# довжина, ім'я з «..» - помилка без запуску й без запису поза кешем; nx без пакета - звичайний nx.
# Пакети пише незалежний app_single_pack.py. Запуск: NX_NEXT_NX=/шлях/nx bash tests/nxhost/app_single_check.sh
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
NB="${NX_NEXT_NX:?NX_NEXT_NX}"
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
fail=0
ok() { if [ "$2" = "$3" ]; then echo "  OK $1"; else echo "  ПРОВАЛ $1: «$2», чекали «$3»"; fail=1; fi; }
PK="python3 $HERE/app_single_pack.py"
"$NB" build --bytecode "$HERE/app_single.nx" -o "$W/a.nxb" >/dev/null || { echo "app_single: не зібрався байткод"; exit 1; }
printf 'привіт' > "$W/hello.txt"
mkdir -p "$W/bin"
# теки кешу ще немає - nx створює її сам
export XDG_CACHE_HOME="$W/cache"
$PK "$W/bin/My App" "$NB" "$W/a.nxb" data/ data/hello.txt="$W/hello.txt"
chmod +x "$W/bin/My App"
out=$(cd / && "$W/bin/My App" один "два три" 2>&1)
D=$(ls -d "$W/cache/nyxilum-apps/"My_App-* 2>/dev/null | head -1)
ok "тека в кеші: ім'я з безпечних символів і 32 hex" "$(basename "$D" | sed 's/[0-9a-f]\{32\}$/H/')" "My_App-H"
ok "запуск з пакета: тека, аргументи, ресурс" "$out" "$(printf 'dir=%s\nargs=один,два три\nres=привіт' "$D")"
ok "позначка — ім'я головного файлу" "$(cat "$D/.nxapp-ok")" "app.nxb"
ok "тимчасових тек не лишилось" "$(ls "$W/cache/nyxilum-apps" | grep -c tmp)" "0"
printf 'змінено' > "$D/data/hello.txt"
ok "повторний запуск бере готову теку" "$("$W/bin/My App" | tail -1)" "res=змінено"
cp "$W/bin/My App" "$W/bin/other"
ok "перейменований файл — та сама програма (своя тека за іменем)" "$("$W/bin/other" x | sed -n 2p)" "args=x"
# зіпсована тека без позначки (обірвана розпаковка) - замінюється свіжою, тимчасових не лишається
$PK "$W/bin/v2" "$NB" "$W/a.nxb" data/ data/hello.txt="$W/hello.txt" --name0=main.nxb
H2=$(python3 -c "import sys;d=open(sys.argv[1],'rb').read();print(d[-48:-32].hex())" "$W/bin/v2")
mkdir -p "$W/cache/nyxilum-apps/v2-$H2/junk"
chmod +x "$W/bin/v2"
ok "тека без позначки — замінено, програма працює" "$("$W/bin/v2" | tail -1):$(ls "$W/cache/nyxilum-apps/v2-$H2" | tr '\n' ' ')" "res=привіт:data main.nxb "
ok "тимчасових тек не лишилось (після заміни)" "$(ls "$W/cache/nyxilum-apps" | grep -c tmp)" "0"
# підмінений чи видалений байткод у кеші - розпаковується заново
D2="$W/cache/nyxilum-apps/v2-$H2"
printf 'NXB\0зло' > "$D2/main.nxb"
ok "підмінений байткод у кеші — розпаковано заново" "$("$W/bin/v2" | tail -1)" "res=привіт"
rm "$D2/main.nxb"
ok "видалений байткод у кеші — розпаковано заново" "$("$W/bin/v2" | tail -1)" "res=привіт"
# посилання замість теки кешу: ціль не чіпаємо (лише саме посилання), програма працює
mkdir -p "$W/victim/sub" && echo 1 > "$W/victim/f" && echo 2 > "$W/victim/sub/g"
rm -rf "$D2" && ln -s "$W/victim" "$D2"
ok "посилання замість теки кешу — програма працює" "$("$W/bin/v2" | tail -1)" "res=привіт"
ok "посилання замість теки кешу — ціль ціла" "$(cat "$W/victim/f" "$W/victim/sub/g" | tr '\n' ' ')" "1 2 "
ok "посилання замінено справжньою текою, сміття немає" "$([ -L "$D2" ] && echo link || echo dir):$(ls "$W/cache/nyxilum-apps" | grep -c 'tmp\|bad')" "dir:0"
# deleteDir(посилання на теку) знімає посилання, ціль не чіпає
ln -s "$W/victim" "$W/vlink"
printf 'func main() {\n    print(toString(deleteDir(scriptArgs()[0])))\n}\n' > "$W/dd.nx"
dd=$("$NB" "$W/dd.nx" "$W/vlink" 2>&1)
ok "deleteDir(посилання) — лише посилання" "$dd:$([ -e "$W/vlink" ] && echo є || echo нема):$(cat "$W/victim/f")" "True:нема:1"
ln -s "$W/victim" "$W/vlink2"
dd=$("$NB" "$W/dd.nx" "$W/vlink2/" 2>&1)
ok "deleteDir(посилання/) — теж лише посилання" "$dd:$([ -e "$W/vlink2" ] && echo є || echo нема):$(cat "$W/victim/f" "$W/victim/sub/g" | tr '\n' ' ')" "True:нема:1 2 "
# одночасні запуски свіжого пакета: усі працюють, тимчасових тек не лишається
$PK "$W/bin/race" "$NB" "$W/a.nxb" data/ data/hello.txt="$W/hello.txt"
chmod +x "$W/bin/race"
for i in 1 2 3 4 5 6 7 8; do ("$W/bin/race" > "$W/race$i.out" 2>&1 &); done
for _ in $(seq 1 100); do [ "$(cat "$W"/race*.out 2>/dev/null | grep -c '^res=привіт$')" = 8 ] && break; sleep 0.1; done
ok "8 одночасних запусків — усі працюють" "$(cat "$W"/race*.out | grep -c '^res=привіт$')" "8"
ok "8 одночасних запусків — тимчасових тек не лишилось" "$(ls "$W/cache/nyxilum-apps" | grep -c tmp)" "0"
$PK "$W/bin/bad" "$NB" "$W/a.nxb" data/ data/hello.txt="$W/hello.txt" --bad-hash
chmod +x "$W/bin/bad"
o=$("$W/bin/bad" 2>&1); c=$?
ok "зіпсований хеш — помилка, код 1" "$c:$(echo "$o" | grep -c 'хеш не збігається')" "1:1"
$PK "$W/bin/badlen" "$NB" "$W/a.nxb" --bad-len
chmod +x "$W/bin/badlen"
o=$("$W/bin/badlen" 2>&1); c=$?
ok "зіпсована довжина — помилка, код 1" "$c:$(echo "$o" | grep -c 'довжина')" "1:1"
for evil in "../evil.nxb" "/tmp/evil.nxb" "a//b" "a\\b" "./a" "c:x" "a." "x/.. " "NUL" "con.nxb" "com1.txt" "a?b" "a|b" "CON .txt" "conin\$" "CONOUT\$.x" ".nxapp-ok" ".NXAPP-OK" ".nxapp-ok/x"; do
    $PK "$W/bin/evil" "$NB" "$W/a.nxb" --name0="$evil"
    chmod +x "$W/bin/evil"
    o=$("$W/bin/evil" 2>&1); c=$?
    ok "ім'я «$evil» — помилка розпаковки" "$c:$(echo "$o" | grep -c 'розпакувати')" "1:1"
done
ok "після помилок тимчасових тек не лишилось" "$(ls "$W/cache/nyxilum-apps" | grep -c tmp)" "0"
# повтор імені в пакеті (файл двічі, файл і тека) - відмова, а не перезапис
$PK "$W/bin/dup" "$NB" "$W/a.nxb" x="$W/hello.txt" x="$W/hello.txt"
chmod +x "$W/bin/dup"
o=$("$W/bin/dup" 2>&1); c=$?
ok "повтор імені в пакеті — помилка" "$c:$(echo "$o" | grep -c 'розпакувати')" "1:1"
ok "нічого не записано поза кешем" "$(ls "$W/cache" | tr '\n' ' ')$(ls "$W" | grep -c evil)" "nyxilum-apps 0"
ok "nx без пакета — звичайний nx" "$("$NB" --version 2>&1 | head -c 3)" "Nx "
mkdir -p "$W/home"
o=$(env -u XDG_CACHE_HOME HOME="$W/home" "$W/bin/My App" 2>&1 | sed -n 1p)
ok "без XDG_CACHE_HOME — ~/.cache" "$(echo "$o" | sed "s|$W/home/.cache/nyxilum-apps/My_App-[0-9a-f]*|OK|")" "dir=OK"
if [ $fail = 0 ]; then echo "app_single: OK"; else echo "app_single: ПРОВАЛ"; exit 1; fi
