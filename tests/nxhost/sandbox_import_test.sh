#!/bin/bash
# nxhost-nx: пісочниця NX_SANDBOX=1, правила від 10.12.2026 (.arch/decisions.txt) - лише Nyx, у C їх нема:
#   import - тільки з робочої теки і стандартної бібліотеки (lib/ поруч із nx): ../, абсолютний шлях і symlink
#   назовні - «Файл модуля не знайдено» (без підказки, чи файл існує); osEnv і nxPath - порожні.
#   NX_NEXT_NX=/tmp/hn/nx bash tests/nxhost/sandbox_import_test.sh
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
NB="${NX_NEXT_NX:?NX_NEXT_NX}"
export NX_NO_CACHE=1 NX_HEADLESS=1
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
# nx з lib/ поруч - як в архіві релізу (стандартна бібліотека на диску, не вшита)
mkdir -p "$W/bin" "$W/w/sub" "$W/out"
cp "$NB" "$W/bin/nx"; ln -s "$ROOT/lib" "$W/bin/lib"
printf 'func secret() { return 42 }\n' > "$W/out/m.nx"
printf 'func inner() { return 7 }\n' > "$W/w/sub/ok.nx"
ln -s ../out "$W/w/lnk"
cd "$W/w"
printf 'import "sub/ok.nx"\nprint(inner())\n' > in.nx
printf 'import "../out/m.nx"\nprint(secret())\n' > up.nx
printf 'import "lnk/m.nx"\nprint(secret())\n' > lnk.nx
printf 'import "%s/out/m.nx"\nprint(secret())\n' "$W" > abs.nx
printf 'import "strings"\nprint(capitalize("ok"))\nprint(osEnv("HOME") == "")\nprint(nxPath() == "")\n' > env.nx
printf 'import "serve"\nfunc r(q) { return "x" }\nvar h = newMap()\nmapSet(h, "request", r)\nhttpServe(0, h)\n' > srv.nx
pass=0; fail=0
chk() {   # chk ІМ'Я ОЧІКУВАНЕ команда...
    local n="$1" want="$2"; shift 2
    local got; got=$("$@" 2>&1 | sed "s#$W#W#g")
    if [ "$got" == "$want" ]; then pass=$((pass+1)); echo "  OK    $n"; else fail=$((fail+1)); echo "  ПРОВАЛ $n"; diff <(echo "$want") <(echo "$got") | head -5; fi
}
S="env NX_SANDBOX=1"
chk "import усередині теки" "7" $S "$W/bin/nx" in.nx
chk "import ../ назовні" "Runtime Error: Файл модуля не знайдено: W/out/m.nx" $S "$W/bin/nx" up.nx
chk "import через symlink назовні" "Runtime Error: Файл модуля не знайдено: W/w/lnk/m.nx" $S "$W/bin/nx" lnk.nx
chk "import абсолютним шляхом" "Runtime Error: Файл модуля не знайдено: W/out/m.nx" $S "$W/bin/nx" abs.nx
chk "stdlib, osEnv і nxPath - порожні" "$(printf 'Ok\nTrue\nTrue')" $S "$W/bin/nx" env.nx
chk "без пісочниці import ../ працює" "42" "$W/bin/nx" up.nx
chk "без пісочниці osEnv і nxPath є" "$(printf 'Ok\nFalse\nFalse')" "$W/bin/nx" env.nx
chk "httpServe (крок 5.2) - мережа заборонена" "Runtime Error: рядок 5: Пісочниця: мережевий доступ заборонено (NX_SANDBOX=1)" $S "$W/bin/nx" srv.nx
echo "пісочниця, import/osEnv/nxPath/httpServe: OK=$pass ПРОВАЛ=$fail"
[ $fail = 0 ]
