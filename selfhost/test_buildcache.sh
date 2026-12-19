#!/bin/bash
# Кеш збірки nxc (selfhost/buildcache.nx): --cache ТЕКА / $NXC_CACHE.
#   bash selfhost/test_buildcache.sh      (NXC=... - інший nxc; типово tests/common.sh)
# Перевіряє: вихід із кешем = вихід без кешу; повторна збірка (ті самі аргументи) - з кешу; зміна import-модуля, прелюдії чи
# аргументів - нова збірка; новий nx_modules/<пакет>, що затуляє бібліотеку, - нова збірка; помилка не
# кешується; кеш peephole (-O) після правки дає той самий вихід, що й збірка без кешу.
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir -p "$T/p/lib" "$T/c"
cp "$PRELUDE" "$T/prelude.nx"
cd "$T/p" || exit 1
cat > lib/mylib.nx <<'EOF'
func libMsg() -> ptr<uint8> {
    return "з бібліотеки"
}
EOF
cat > util.nx <<'EOF'
func twice(x: int64) -> int64 {
    var r: int64 = 0
    for i in 0..2 {
        r = r + x
    }
    return r
}
EOF
cat > main.nx <<'EOF'
import "util.nx"
import "mylib"
func main() -> int32 {
    print(twice(21))
    print(libMsg())
    var s: int64 = 0
    var i: int64 = 0
    while i < 10 {
        if i % 2 == 0 {
            s = s + i
        }
        i = i + 1
    }
    print(s)
    return 0
}
EOF
ok=0; bad=0
check() { if [ "$2" = "$3" ]; then ok=$((ok+1)); else bad=$((bad+1)); echo "❌ $1: очікувалось «$3», є «$2»"; fi; }
build() {   # build ВИХІД [ще аргументи] - з кешем, друкує рядок --time
    "$NXC" main.nx -o "$1" --elf --prelude "$T/prelude.nx" --lib "$T/p/lib" --cache "$T/c" --time "${@:2}" 2>&1 >/dev/null | grep '^nxc:'
}
fresh() {   # fresh ВИХІД [ще аргументи] - без кешу
    "$NXC" main.nx -o "$1" --elf --prelude "$T/prelude.nx" --lib "$T/p/lib" "${@:2}" >/dev/null 2>&1
}
hit() { case "$1" in "nxc: з кешу"*) echo так ;; *) echo ні ;; esac; }
same() { cmp -s "$1" "$2" && echo так || echo ні; }

r=$(build a1); check "перша збірка - не з кешу" "$(hit "$r")" ні
fresh f1; check "вихід із кешем = без кешу" "$(same a1 f1)" так
check "програма працює" "$(./a1 | tr '\n' ' ')" "42 з бібліотеки 20 "
rm -f a1
r=$(build a1); check "повторна збірка - з кешу" "$(hit "$r")" так
check "вихід із кешу = без кешу" "$(same a1 f1)" так
[ -x a1 ]; check "вихід із кешу - виконуваний" "$?" 0
r=$(build a2); check "інший вихідний файл - нова збірка" "$(hit "$r")" ні

sed -i 's/r = r + x/r = r + x + 1/' util.nx
r=$(build a3); check "змінено import-модуль - нова збірка" "$(hit "$r")" ні
check "нова збірка бачить зміну" "$(./a3 | head -1)" 44
r=$(build a3); check "і знову з кешу" "$(hit "$r")" так

echo "// кінець" >> "$T/prelude.nx"
r=$(build a4); check "змінено прелюдію - нова збірка" "$(hit "$r")" ні

r=$(build a5 -O); check "інші аргументи (-O) - нова збірка" "$(hit "$r")" ні
fresh f5 -O; check "-O з кешем = без кешу" "$(same a5 f5)" так

mkdir -p nx_modules/mylib
cat > nx_modules/mylib/main.nx <<'EOF'
func libMsg() -> ptr<uint8> {
    return "з пакета"
}
EOF
r=$(build a6); check "новий nx_modules/mylib - нова збірка" "$(hit "$r")" ні
check "і бере пакет" "$(./a6 | sed -n 2p)" "з пакета"
rm -rf nx_modules

echo 'func broken( {' > util.nx
"$NXC" main.nx -o a7 --elf --prelude "$T/prelude.nx" --lib "$T/p/lib" --cache "$T/c" >/dev/null 2>&1
check "помилка компіляції - код не 0" "$?" 1
"$NXC" main.nx -o a7 --elf --prelude "$T/prelude.nx" --lib "$T/p/lib" --cache "$T/c" >/dev/null 2>&1
check "помилка не кешується" "$?" 1

# кеш peephole: правка в одній функції зсуває номери міток решти - вихід має бути як без кешу
cat > util.nx <<'EOF'
func twice(x: int64) -> int64 {
    var r: int64 = 0
    for i in 0..2 {
        r = r + x
    }
    return r
}
EOF
build b1 -O >/dev/null
sed -i 's/    var r: int64 = 0/    var r: int64 = 0\n    if x < 0 {\n        r = 0\n    }/' util.nx
r=$(build b2 -O); fresh g2 -O
check "-O після правки = без кешу" "$(same b2 g2)" так
case "$r" in *"peephole з кешу: 0 з"*) echo "❌ кеш peephole не спрацював: $r"; bad=$((bad+1)) ;; *"peephole з кешу"*) ok=$((ok+1)) ;; *) echo "❌ нема рядка про peephole: $r"; bad=$((bad+1)) ;; esac
"$NXC" main.nx -o b3 -O --target windows-x64 --prelude "$ROOT/selfhost/prelude/X64WinPrelude.nx" --lib "$T/p/lib" --cache "$T/c" >/dev/null 2>&1
"$NXC" main.nx -o g3 -O --target windows-x64 --prelude "$ROOT/selfhost/prelude/X64WinPrelude.nx" --lib "$T/p/lib" >/dev/null 2>&1
check "Windows .s -O з кешем = без кешу" "$(same b3 g3)" так

# без --cache і $NXC_CACHE - кеш не з'являється
rm -rf "$T/c2"
"$NXC" main.nx -o z --elf --prelude "$T/prelude.nx" --lib "$T/p/lib" >/dev/null 2>&1
[ -e "$T/c2" ]; check "без --cache теки кешу нема" "$?" 1
NXC_CACHE="$T/c2" "$NXC" main.nx -o z --elf --prelude "$T/prelude.nx" --lib "$T/p/lib" >/dev/null 2>&1
[ -d "$T/c2" ]; check "\$NXC_CACHE вмикає кеш" "$?" 0
r=$(NXC_CACHE="$T/c2" "$NXC" main.nx -o z --elf --prelude "$T/prelude.nx" --lib "$T/p/lib" --no-cache --time 2>&1 >/dev/null)
check "--no-cache вимикає" "$(hit "$r")" ні

echo "кеш збірки: пройдено $ok, провалено $bad"
[ "$bad" = 0 ]
