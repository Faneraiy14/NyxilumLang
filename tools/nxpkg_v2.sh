#!/usr/bin/env bash
# nxpkg v2 (додаток до поведінки C#, якої в еталоні tools/nxpkg_cross.sh нема): короткі імена з індексу
# (nx install rama, nx install --list, nyxbus - уже в мові), приватні пакети з токеном (NX_GITHUB_TOKEN /
# GH_TOKEN / GITHUB_TOKEN, лише до api.github.com), вхід пакета з "main" (nx.json пакета чи індекс) і
# залежності з nx.json пакета. Мережа назовні не потрібна - той самий tools/pkgtest/fakehub.py.
#   tools/nxpkg_v2.sh   (NXC=... - інший nxc; NXBIN=тека з nx - ще й перевірка import "rama" наживо)
set -u
export TZ=UTC
umask 022
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
export NX_NO_CACHE=1 NX_LIB="$ROOT/lib"
T=${TMPDIR:-/tmp}/nxpkg_v2.$$
mkdir -p "$T/zips"
HUB=""
trap '[ -n "$HUB" ] && kill $HUB 2>/dev/null; rm -rf "$T"' EXIT
"$NXC" tools/nxpkg.nx -o "$T/nxpkg" --elf >/dev/null || { echo "nxc не зібрав nxpkg"; exit 1; }

cd "$T"
openssl ecparam -name prime256v1 -genkey -noout -out ca.key 2>/dev/null
openssl req -x509 -new -key ca.key -subj "/CN=ca" -days 30 -out ca.pem \
  -addext "basicConstraints=critical,CA:TRUE" -addext "keyUsage=critical,keyCertSign,cRLSign" 2>/dev/null
openssl ecparam -name prime256v1 -genkey -noout -out leaf.key 2>/dev/null
openssl req -new -key leaf.key -subj "/CN=github.com" -out leaf.csr 2>/dev/null
printf 'subjectAltName=DNS:github.com,DNS:api.github.com,DNS:codeload.github.com\nbasicConstraints=CA:FALSE\nkeyUsage=critical,digitalSignature\nextendedKeyUsage=serverAuth\n' > leaf.ext
openssl x509 -req -in leaf.csr -CA ca.pem -CAkey ca.key -CAcreateserial -days 20 -extfile leaf.ext -out leaf.pem 2>/dev/null

python3 -I - <<'PY' || { echo "не вдалося зробити архіви"; exit 1; }
import json, zipfile
def sha(c): return c * 40
def mk(name, root, files):
    z = zipfile.ZipFile("zips/%s.zip" % name, "w", zipfile.ZIP_DEFLATED)
    for path, data in files:
        zi = zipfile.ZipInfo(root + "/" + path, date_time=(2024, 5, 17, 13, 45, 22))
        zi.create_system = 3
        zi.external_attr = 0o100644 << 16
        z.writestr(zi, data)
    z.close()
# «Рама»: вхід src/rama.nx (main.nx нема, nx.json нема) - вхід з індексу за source
mk(sha("1"), "Faneraiy14-rama-1111111", [
    ("src/rama.nx", 'import "theme.nx"\nfunc ramaHello() {\n    return "привіт з Рами, " + ramaThemeName()\n}\n'),
    ("src/theme.nx", 'func ramaThemeName() {\n    return "тема"\n}\n'),
    ("README.md", "rama\n")])
mk(sha("a"), "hello-a", [("main.nx", 'func hello() {\n    return "hello main"\n}\n')])
mk(sha("0"), "hello-0", [("main.nx", 'func hello() {\n    return "hello v1"\n}\n')])
# пакет з nx.json: свій main і залежність
mk(sha("3"), "app-3", [("nx.json", json.dumps({"name": "app", "main": "src/app.nx", "dependencies": {"hello": "alice/hello@v1"}})),
                      ("src/app.nx", 'import "hello"\nfunc app() {\n    return "app + " + hello()\n}\n')])
mk(sha("4"), "badmain-4", [("nx.json", '{"main": "../../etc/passwd.nx"}'), ("x.nx", "")])
mk(sha("5"), "cyc-x", [("main.nx", ""), ("nx.json", '{"dependencies": {"y": "cyc/y"}}')])
mk(sha("6"), "cyc-y", [("main.nx", ""), ("nx.json", '{"dependencies": {"x": "cyc/x"}}')])
mk(sha("7"), "broken-7", [("main.nx", ""), ("nx.json", '{"dependencies": ')])
reg = {
  "Faneraiy14/rama": {"default_branch": "main", "refs": {"main": sha("1")}, "private": True, "token": "secret"},
  "alice/hello": {"default_branch": "main", "refs": {"main": sha("a"), "v1": sha("0")}},
  "alice/app": {"default_branch": "main", "refs": {"main": sha("3")}},
  "eve/badmain": {"default_branch": "main", "refs": {"main": sha("4")}},
  "cyc/x": {"default_branch": "main", "refs": {"main": sha("5")}},
  "cyc/y": {"default_branch": "main", "refs": {"main": sha("6")}},
  "bob/broken": {"default_branch": "main", "refs": {"main": sha("7")}},
}
json.dump(reg, open("reg.json", "w"))
PY
python3 -I "$ROOT/tools/pkgtest/fakehub.py" port reg.json zips leaf.pem leaf.key hub.log &
HUB=$!
for i in $(seq 50); do [ -s port ] && break; sleep 0.1; done
PORT=$(cat port 2>/dev/null)
[ -n "$PORT" ] && kill -0 $HUB 2>/dev/null || { echo "fakehub не запустився - зупиняюсь (щоб не піти в справжню мережу)"; exit 1; }

ok=0; bad=0
P="$T/proj"
fresh() { rm -rf "$P"; mkdir -p "$P"; }
# run "токен" аргументи... -> $OUT (вивід + [код N]), $REQ (запити)
run() {
  local tok=$1; shift
  : > "$T/hub.log"
  OUT=$( cd "$P"
    unset http_proxy https_proxy all_proxy ALL_PROXY no_proxy NO_PROXY NX_GITHUB_TOKEN GH_TOKEN GITHUB_TOKEN NX_PKG_INDEX
    export HTTPS_PROXY="http://127.0.0.1:$PORT" SSL_CERT_FILE="$T/ca.pem"
    [ -n "$tok" ] && export "$tok"
    timeout 60 "$T/nxpkg" "$@"; echo "[код $?]" )
  REQ=$(grep -v '^!' "$T/hub.log")
}
check() {   # опис умова...
  local what=$1; shift
  if "$@"; then ok=$((ok+1)); else bad=$((bad+1)); echo "ПРОВАЛ: $what"; echo "$OUT" | sed 's/^/    | /'; [ -n "$REQ" ] && echo "$REQ" | sed 's/^/    > /'; fi
}
has() { grep -qF -- "$1" <<< "$OUT"; }
hasnt() { ! grep -qF -- "$1" <<< "$OUT"; }
req() { grep -qF -- "$1" <<< "$REQ"; }
noreq() { [ -z "$REQ" ]; }
file_has() { [ -f "$P/$1" ] && grep -qF -- "$2" "$P/$1"; }

fresh; run "" install --list
check "--list показує індекс" bash -c '[[ "$0" == *"rama (Faneraiy14/rama, приватний"* && "$0" == *"nyxtheme (= rama)"* && "$0" == *"nyxbus (уже в мові)"* && "$0" == *"[код 0]"* ]]' "$OUT"
check "--list без мережі" noreq

fresh; run "" install nyxbus
check "nyxbus - уже в мові" has "уже в стандартній бібліотеці мови - ставити нічого: import \"nyxbus\""
check "nyxbus - код 0, без nx.json і запитів" bash -c '[[ "$0" == *"[код 0]" && ! -e "$1/nx.json" && -z "$2" ]]' "$OUT" "$P" "$REQ"

fresh; run "" install rama
check "rama без токена - зрозуміла помилка" has "Помилка встановлення: Пакет 'rama' (Faneraiy14/rama) приватний: потрібен токен GitHub"
check "rama без токена - код 1, без запитів" bash -c '[[ "$0" == *"[код 1]" && -z "$1" ]]' "$OUT" "$REQ"

fresh; run "GH_TOKEN=wrong" install rama
check "rama з чужим токеном - 404" has "404 (Not Found)"

fresh; run "NX_GITHUB_TOKEN=secret" install rama
check "rama з токеном - встановлено" has "Встановлено 'rama' (Faneraiy14/rama@1111111), додано в nx.json."
check "rama: main.nx з індексу" has "вхід пакета: src/rama.nx (main.nx створено)"
check "rama: main.nx імпортує вхід" file_has nx_modules/rama/main.nx 'import "src/rama.nx"'
check "rama: запис у nx.json" file_has nx.json '"rama": "Faneraiy14/rama@1111111111111111111111111111111111111111"'
check "токен - лише api.github.com" bash -c '[[ $(grep -c "AUTH=Bearer secret" <<< "$0") == 3 && $(grep "codeload" <<< "$0" | grep -c AUTH) == 0 ]]' "$REQ"
check "архів через api zipball" req "GET api.github.com /repos/Faneraiy14/rama/zipball/1111111111111111111111111111111111111111"
if [ -n "${NXBIN:-}" ] && [ -x "$NXBIN/nx" ]; then
  printf 'import "rama"\nprint(ramaHello())\n' > "$P/app.nx"
  OUT=$(cd "$P" && NX_PATH= "$NXBIN/nx" app.nx 2>&1); REQ=""
  check "nx: import \"rama\" з nx_modules працює" has "привіт з Рами, тема"
fi
# nx install з nx.json: main.nx знову з індексу (за source, без короткого імені)
rm -rf "$P/nx_modules"; run "GITHUB_TOKEN=secret" install
check "nx install з nx.json - rama знову з main.nx" file_has nx_modules/rama/main.nx 'import "src/rama.nx"'
check "nx install з nx.json - готово" has "Готово: 1 пакет(ів)."

fresh; run "NX_GITHUB_TOKEN=secret" install nyxtheme
check "nyxtheme - це Рама" has "'nyxtheme' - це пакет 'rama'."
check "nyxtheme ставить rama" bash -c '[ -f "$0/nx_modules/rama/main.nx" ] && [ ! -e "$0/nx_modules/nyxtheme" ]' "$P"

fresh; run "" install alice/app
check "app: main з nx.json пакета" has "вхід пакета: src/app.nx (main.nx створено)"
check "app: залежність hello@v1" has "залежність app -> hello (alice/hello@v1)"
check "app: hello встановлено (v1)" file_has nx_modules/hello/main.nx "hello v1"
check "app: у nx.json проєкту лише app" bash -c '! grep -q hello "$0/nx.json" && grep -q "\"app\": \"alice/app@3333" "$0/nx.json"' "$P"
check "без токена - старий шлях архіву" req "GET github.com /alice/app/archive/3333333333333333333333333333333333333333.zip"
check "без токена - жодного AUTH" bash -c '! grep -q AUTH <<< "$0"' "$REQ"
if [ -n "${NXBIN:-}" ] && [ -x "$NXBIN/nx" ]; then
  printf 'import "app"\nprint(app())\n' > "$P/run.nx"
  OUT=$(cd "$P" && NX_PATH= "$NXBIN/nx" run.nx 2>&1); REQ=""
  check "nx: пакет із залежністю працює" has "app + hello v1"
fi

# проєкт сам тримає hello (main) - залежність пакета його не перезаписує
fresh; printf '{"dependencies": {"hello": "alice/hello@%s"}}' "$(printf 'a%.0s' $(seq 40))" > "$P/nx.json"
run "" install alice/app
check "залежність з nx.json проєкту не чіпається" has "залежність hello: береться з nx.json проєкту"
check "hello не поставлено залежністю (його ставить проєкт)" bash -c '[ ! -e "$0/nx_modules/hello" ]' "$P"
run "" install
check "nx install: hello з проєкту (main), app з залежністю" bash -c 'grep -q "hello main" "$0/nx_modules/hello/main.nx" && [ -f "$0/nx_modules/app/main.nx" ]' "$P"

fresh; run "" install eve/badmain
check "main з .. - не створюється" has "вхід пакета '../../etc/passwd.nx' не знайдено чи шлях неприпустимий"
check "main з .. - стара пересторога" has "немає main.nx у корені"
check "main з .. - main.nx нема" bash -c '[ ! -e "$0/nx_modules/badmain/main.nx" ]' "$P"

fresh; run "" install cyc/x
check "цикл залежностей не зациклює" has "залежність x: уже встановлено"
check "цикл: обидва є" bash -c '[[ "$0" == *"[код 0]" && "$0" == *"залежність x -> y (cyc/y)"* ]]' "$OUT"
check "цикл: x не ставиться двічі" bash -c '[ "$(grep -c "Завантаження cyc/x" <<< "$0")" = 1 ]' "$OUT"

fresh; run "" install bob/broken
check "зіпсований nx.json пакета - пересторога, не помилка" has "nx.json пакета 'broken' не прочитано"
check "зіпсований nx.json пакета - встановлено" has "Встановлено 'broken'"

fresh; run "" install noslash
check "невідоме коротке ім'я - як раніше" has "Неправильний формат залежності 'noslash'"
printf '{"mine": {"source": "alice/hello", "about": "свій"}}' > "$T/idx.json"
fresh; run "NX_PKG_INDEX=$T/idx.json" install mine@v1
check "свій індекс NX_PKG_INDEX і @ref" has "Встановлено 'mine' (alice/hello@0000000), додано в nx.json."
fresh; run "NX_PKG_INDEX=$T/nonexist.json" install mine
check "зіпсований індекс - зрозуміла помилка" has "Не вдалося прочитати індекс пакетів"

echo "nxpkg v2: $ok перевірок пройшло, $bad провалено"
[ $bad = 0 ]
