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
ok "тека в кеші: ім'я з безпечних символів і 16 hex" "$(basename "$D" | sed 's/[0-9a-f]\{16\}$/H/')" "My_App-H"
ok "запуск з пакета: тека, аргументи, ресурс" "$out" "$(printf 'dir=%s\nargs=один,два три\nres=привіт' "$D")"
ok "позначка — ім'я головного файлу" "$(cat "$D/.nxapp-ok")" "app.nxb"
ok "тимчасових тек не лишилось" "$(ls "$W/cache/nyxilum-apps" | grep -c tmp)" "0"
printf 'змінено' > "$D/data/hello.txt"
ok "повторний запуск бере готову теку" "$("$W/bin/My App" | tail -1)" "res=змінено"
cp "$W/bin/My App" "$W/bin/other"
ok "перейменований файл — та сама програма (своя тека за іменем)" "$("$W/bin/other" x | sed -n 2p)" "args=x"
# зіпсована тека без позначки (обірвана розпаковка іншим способом) - працює з тимчасової
$PK "$W/bin/v2" "$NB" "$W/a.nxb" data/ data/hello.txt="$W/hello.txt" --name0=main.nxb
H2=$(python3 -c "import sys;d=open(sys.argv[1],'rb').read();print(d[-48:-40].hex())" "$W/bin/v2")
mkdir -p "$W/cache/nyxilum-apps/v2-$H2/junk"
chmod +x "$W/bin/v2"
ok "тека без позначки — запуск з тимчасової" "$("$W/bin/v2" | tail -1)" "res=привіт"
$PK "$W/bin/bad" "$NB" "$W/a.nxb" data/ data/hello.txt="$W/hello.txt" --bad-hash
chmod +x "$W/bin/bad"
o=$("$W/bin/bad" 2>&1); c=$?
ok "зіпсований хеш — помилка, код 1" "$c:$(echo "$o" | grep -c 'хеш не збігається')" "1:1"
$PK "$W/bin/badlen" "$NB" "$W/a.nxb" --bad-len
chmod +x "$W/bin/badlen"
o=$("$W/bin/badlen" 2>&1); c=$?
ok "зіпсована довжина — помилка, код 1" "$c:$(echo "$o" | grep -c 'довжина')" "1:1"
for evil in "../evil.nxb" "/tmp/evil.nxb" "a//b" "a\\b" "./a" "c:x"; do
    $PK "$W/bin/evil" "$NB" "$W/a.nxb" --name0="$evil"
    chmod +x "$W/bin/evil"
    o=$("$W/bin/evil" 2>&1); c=$?
    ok "ім'я «$evil» — помилка розпаковки" "$c:$(echo "$o" | grep -c 'розпакувати')" "1:1"
done
ok "нічого не записано поза кешем" "$(ls "$W/cache" | tr '\n' ' ')$(ls "$W" | grep -c evil)" "nyxilum-apps 0"
ok "nx без пакета — звичайний nx" "$("$NB" --version 2>&1 | head -c 3)" "Nx "
mkdir -p "$W/home"
o=$(env -u XDG_CACHE_HOME HOME="$W/home" "$W/bin/My App" 2>&1 | sed -n 1p)
ok "без XDG_CACHE_HOME — ~/.cache" "$(echo "$o" | sed "s|$W/home/.cache/nyxilum-apps/My_App-[0-9a-f]*|OK|")" "dir=OK"
if [ $fail = 0 ]; then echo "app_single: OK"; else echo "app_single: ПРОВАЛ"; exit 1; fi
