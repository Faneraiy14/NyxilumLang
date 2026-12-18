#!/usr/bin/env bash
# H7: `nx install / uninstall / update` (C# PackageManager.cs) = tools/nxpkg.nx (зібраний nxc):
# той самий сценарій з ~30 кроків у тій самій теці проєкту - спершу C#, потім nxpkg; після кожного
# кроку порівнюються вивід і код виходу, дерево файлів (шляхи, права, вміст, час зміни розпакованого)
# і запити до «GitHub». Мережа назовні не потрібна: tools/pkgtest/fakehub.py (лише тест) - локальний
# HTTP-проксі з CONNECT і TLS на тестовому сертифікаті (openssl), обидва клієнти ходять через
# HTTPS_PROXY і довіряють тестовому CA через SSL_CERT_FILE.
#   tools/nxpkg_cross.sh   (NXC=... - інший nxc; NX=... - C#-nx для живого еталону)
# H8: без C#-nx (або NX_USE_GOLDEN=1) результати кроків C# (вивід, дерево, запити) беруться із
# заморожених tests/golden/nxpkg/; NX_GOLDEN_WRITE=1 з C# - перезаписати. Тимчасова тека і порт
# у результатах нормалізуються (@T@, @PORT@).
set -u
export TZ=UTC   # час у zip - місцевий, без поясу: mtime розпакованих файлів залежить від TZ
umask 022   # права тек/файлів у результатах (дерево) не мають залежати від машини
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
G="$ROOT/tests/golden/nxpkg"
export NX_NO_CACHE=1 NX_LIB="$ROOT/lib"
T=${TMPDIR:-/tmp}/nxpkg_cross.$$
mkdir -p "$T/zips" "$T/res"
HUB=""
trap '[ -n "$HUB" ] && kill $HUB 2>/dev/null; rm -rf "$T"' EXIT
"$NXC" tools/nxpkg.nx -o "$T/nxpkg" --elf >/dev/null || { echo "nxc не зібрав nxpkg"; exit 1; }

# --- тестовий CA і сертифікат для github.com, api.github.com, codeload.github.com ---
cd "$T"
mkca() {
  openssl ecparam -name prime256v1 -genkey -noout -out "$1.key" 2>/dev/null
  openssl req -x509 -new -key "$1.key" -subj "/CN=$1" -days 30 -out "$1.pem" \
    -addext "basicConstraints=critical,CA:TRUE" -addext "keyUsage=critical,keyCertSign,cRLSign" 2>/dev/null
}
mkca ca; mkca otherca
openssl ecparam -name prime256v1 -genkey -noout -out leaf.key 2>/dev/null
openssl req -new -key leaf.key -subj "/CN=github.com" -out leaf.csr 2>/dev/null
printf 'subjectAltName=DNS:github.com,DNS:api.github.com,DNS:codeload.github.com\nbasicConstraints=CA:FALSE\nkeyUsage=critical,digitalSignature\nextendedKeyUsage=serverAuth\n' > leaf.ext
openssl x509 -req -in leaf.csr -CA ca.pem -CAkey ca.key -CAcreateserial -days 20 -extfile leaf.ext -out leaf.pem 2>/dev/null
cat leaf.pem ca.pem > chain.pem

# --- «репозиторії»: архіви як у GitHub (корінь repo-sha/) і крайні випадки ---
python3 -I - <<'PY' || { echo "не вдалося зробити архіви"; exit 1; }
import json, zipfile, time
def sha(c): return c * 40
def mk(name, files, create_system=3):
    z = zipfile.ZipFile("zips/%s.zip" % name, "w", zipfile.ZIP_DEFLATED)
    for path, data, mode in files:
        zi = zipfile.ZipInfo(path, date_time=(2024, 5, 17, 13, 45, 22))
        zi.create_system = create_system
        zi.compress_type = zipfile.ZIP_STORED if path.endswith("/") else zipfile.ZIP_DEFLATED
        zi.external_attr = (mode << 16) | (0x10 if path.endswith("/") else 0)
        z.writestr(zi, data)
    z.close()
r = "hello-" + sha("a")
mk(sha("a"), [(r + "/", "", 0o40755), (r + "/main.nx", 'print("hello")\n', 0o100644),
              (r + "/sub/util.nx", "func f() { }\n" * 50, 0o100644), (r + "/run.sh", "#!/bin/sh\necho hi\n", 0o100755),
              (r + "/empty/", "", 0o40755), (r + "/порожній.txt", "", 0o100600), (r + "/дані/файл.nx", "var x = 1\n", 0o100644)])
mk(sha("0"), [("hello-old/", "", 0o40755), ("hello-old/main.nx", 'print("old")\n', 0o100644)])
mk(sha("2"), [("hello-feat/main.nx", 'print("feature")\n', 0o100644)])
mk(sha("b"), [("nomain-b/", "", 0o40755), ("nomain-b/lib.nx", "func g() { }\n", 0o100644)])
mk(sha("e"), [("evil-e/", "", 0o40755), ("evil-e/main.nx", "x\n", 0o100644), ("evil-e/../../escape.txt", "pwned\n", 0o100644)])
mk(sha("c"), [("main.nx", 'print("flat")\n', 0o100644), ("lib/a.nx", "a\n", 0o100644), ("b.nx", "b\n", 0o100644)])
mk(sha("d"), [("win-d/", "", 0), ("win-d/main.nx", "w\n", 0), ("win-d/a\\b.nx", "ab\n", 0)], create_system=0)
mk("abc", [("short-abc/main.nx", "s\n", 0o100644)])
open("zips/%s.zip" % sha("f"), "wb").write(b"PK\x03\x04 not a zip at all")
reg = {
  "alice/hello": {"default_branch": "main", "refs": {"main": sha("a"), "v1": sha("0"), "feature/x": sha("2")}},
  "bob/nomain": {"default_branch": "trunk", "refs": {"trunk": sha("b")}},
  "eve/evil": {"default_branch": "main", "refs": {"main": sha("e")}},
  "carol/flat": {"default_branch": None, "refs": {"main": sha("c")}},
  "dave/win": {"default_branch": "main", "refs": {"main": sha("d")}},
  "dave/broken": {"default_branch": "main", "refs": {"main": sha("f")}},
  "frank/down": {"status": 500, "reason": "Internal Server Error"},
  "mallory/short": {"default_branch": "main", "refs": {"main": "abc"}},
  "mallory/nozip": {"default_branch": "main", "refs": {"main": sha("9")}},
}
json.dump(reg, open("reg.json", "w"))
import os
os.makedirs("json", exist_ok=True)
J = {
  "esc": '{"name": "при<>&\'+`\\"\\\\ \\u0001\\t/é😀", "DEPENDENCIES": {"hello": "alice/hello", "дуже": "a/b<c>", "hello": "alice/hello@1234", "z": "q/z"}, "extra": 5}',
  "depsnull": '{"Dependencies": null}',
  "null": 'null',
  "flat": '{"Name": null, "dependencies": {"flat": "carol/flat@main", "bad": "../x"}}',
}
for k, v in J.items():
    open("json/" + k, "w").write(v)
PY
python3 -I "$ROOT/tools/pkgtest/fakehub.py" port reg.json zips chain.pem leaf.key hub.log &
HUB=$!
for i in $(seq 50); do [ -s port ] && break; sleep 0.1; done
PORT=$(cat port 2>/dev/null)
[ -n "$PORT" ] && kill -0 $HUB 2>/dev/null || { echo "fakehub не запустився - зупиняюсь (щоб не піти в справжню мережу)"; exit 1; }
cd "$ROOT"

# --- сценарій: рядок = крок; "@json ім'я" - покласти nx.json з $T/json/; "@env ..." - змінні лише для кроку ---
STEPS=(
  "install"
  "update"
  "install alice/hello"
  "install bob/nomain"
  "install alice/hello@v1"
  "update hello"
  "update"
  "install alice/hello@feature/x"
  "install"
  "install carol/flat"
  "install dave/win"
  "install eve/evil"
  "install dave/broken"
  "install frank/down"
  "install nobody/nothing"
  "install alice/hello@nosuchref"
  "install mallory/short"
  "install mallory/nozip"
  "install noslash"
  "install a/b/c"
  "install a/.."
  "install a/ "
  "uninstall"
  "uninstall nosuch"
  "uninstall ../x"
  "uninstall nomain"
  "update nosuch"
  "@env SSL_CERT_FILE=$T/otherca.pem|install alice/hello"
  "@env HTTPS_PROXY=http://127.0.0.1:1|install alice/hello"
  "@json esc"
  "uninstall z"
  "update hello"
  "@json depsnull"
  "install"
  "uninstall x"
  "@json null"
  "install"
  "@json flat"
  "install"
  "update flat"
)

run_side() {   # $1 = a (C#) | b (nxpkg)
  local side=$1 P="$T/proj" n=0
  rm -rf "$P"; mkdir -p "$P"
  for st in "${STEPS[@]}"; do
    n=$((n+1)); local envs="" cmd="$st"
    if [[ "$st" == @json* ]]; then cp "$T/json/${st#@json }" "$P/nx.json"; continue; fi
    if [[ "$st" == @env* ]]; then envs="${st#@env }"; envs="${envs%%|*}"; cmd="${st#*|}"; fi
    local -a argv; read -r -a argv <<< "$cmd"
    [ "$cmd" = "install a/ " ] && argv=(install "a/ ")
    : > "$T/hub.log"
    ( cd "$P"
      unset http_proxy https_proxy all_proxy ALL_PROXY no_proxy NO_PROXY NX_GITHUB_TOKEN GH_TOKEN GITHUB_TOKEN NX_PKG_INDEX
      export HTTPS_PROXY="http://127.0.0.1:$PORT" SSL_CERT_FILE="$T/ca.pem"
      [ -n "$envs" ] && export "$envs"
      if [ $side = a ]; then timeout 60 "$NX" "${argv[@]}"; else timeout 60 "$T/nxpkg" "${argv[@]}"; fi
      echo "[код $?]" ) > "$T/res/$side.$n.out" 2>/dev/null
    grep -v '^!' "$T/hub.log" | LC_ALL=C sort > "$T/res/$side.$n.req"   # "!" - помилки на боці сервера (як саме клієнт рве TLS)
    ( cd "$P" && find . -mindepth 1 -printf '%y %m %p\n' | LC_ALL=C sort
      find . -type f | LC_ALL=C sort | while read -r f; do
        printf '%s %s' "$f" "$(sha256sum < "$f" | cut -c1-16)"
        case "$f" in ./nx_modules/*) printf ' %s' "$(stat -c %Y "$f")";; esac; echo
      done ) > "$T/res/$side.$n.tree"
  done
}
normres() {   # шляхи й порт у результатах кроків сторони $1 -> мітки
  local f
  for f in "$T/res/$1".*; do sed -i -e "s#$T#@T@#g" -e "s#127.0.0.1:$PORT#127.0.0.1:@PORT@#g" -e "s#:$PORT\b#:@PORT@#g" "$f"; done
}
if [ -n "${NX_GOLDEN_WRITE:-}" ] || { nx_have_cs && [ -z "${NX_USE_GOLDEN:-}" ]; }; then
  run_side a; normres a
  [ -n "${NX_GOLDEN_WRITE:-}" ] && { rm -rf "$G"; mkdir -p "$G"; cp "$T/res"/a.* "$G/"; }
else
  [ -d "$G" ] || { echo "нема ні C#-nx, ні золота tests/golden/nxpkg/"; exit 1; }
  cp "$G"/a.* "$T/res/"
fi
run_side b; normres b
ok=0; bad=0; n=0
for st in "${STEPS[@]}"; do
  n=$((n+1)); [[ "$st" == @json* ]] && continue
  if cmp -s "$T/res/a.$n.out" "$T/res/b.$n.out" && cmp -s "$T/res/a.$n.tree" "$T/res/b.$n.tree" && cmp -s "$T/res/a.$n.req" "$T/res/b.$n.req"; then
    ok=$((ok+1)); [ -n "${VERBOSE:-}" ] && { echo "== $st"; cat "$T/res/a.$n.out"; }
  else
    bad=$((bad+1)); echo "РІЗНИЦЯ на кроці $n: $st"
    diff "$T/res/a.$n.out" "$T/res/b.$n.out" | head -6
    diff "$T/res/a.$n.tree" "$T/res/b.$n.tree" | head -6
    diff "$T/res/a.$n.req" "$T/res/b.$n.req" | head -6
  fi
done
echo "nxpkg: $ok кроків однакові, $bad різні"
[ $bad = 0 ]
