#!/bin/bash
# H5: sys/zip на Windows (wine) навхрест із Linux. Драйвери zip/zip_make.nx і zip/zip_read.nx
# збираються двічі - ELF (compile-native) і .exe (nxc --pe, .s = C#); далі:
#   1. архів, створений на Windows, проходить unzip -t і Python zipfile, а розпакований на Linux дає
#      те саме дерево (вміст, порожні теки, час зміни з точністю DOS - 2 с);
#   2. архів, створений на Linux, розпаковує Windows-версія - те саме дерево й час;
#   3. сторонні архіви Python zipfile (deflate, без стиснення, ZIP64, zip-slip) - Windows і Linux
#      дають однаковий вивід zipEntries/zipExtract/zipExtractEntry і однакові файли.
# unzip і Python - лише еталон перевірки. Без wine - ⚠️ і вихід 0. Вікон не відкриває.
# H8: .NET не потрібен - nxc з tests/common.sh (NXC=...); «.s = C#» - лише якщо є C#-nx (NX=...).
# Запуск: bash tests/systems/zip_win_cross.sh
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
ROOT="$(pwd)"
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
export NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}" NX_NO_CACHE=1
command -v wine >/dev/null || { echo "⚠️  wine немає - sys/zip на Windows не перевірено"; exit 0; }
for t in unzip python3; do command -v $t >/dev/null || { echo "⚠️  $t не знайдено"; exit 1; }; done
W="$(mktemp -d)"; trap 'WINEPREFIX="$W/pfx" wineserver -k 2>/dev/null; rm -rf "$W"' EXIT
wrun() { env -u DISPLAY -u WAYLAND_DISPLAY WINEPREFIX="$W/pfx" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=" timeout 300 wine "$@"; }
pass=0; fail=0
ok() { echo "✅ $1"; pass=$((pass + 1)); }
bad() { echo "❌ $1"; [ -n "$2" ] && printf '%s\n' "$2" | head -12 | sed 's/^/    /'; fail=$((fail + 1)); }
check() { if cmp -s "$2" "$3"; then ok "$1"; else bad "$1" "$(diff "$2" "$3")"; fi; }

cp "$NXC" "$W/nxc" || exit 1
for f in zip_make zip_read; do
    nxc_elf "tests/systems/zip/$f.nx" "$W/sy_$f" >/dev/null 2>&1 || bad "компіляція $f (Linux)"
    "$W/nxc" "tests/systems/zip/$f.nx" -o "$W/$f.s" --target windows-x64 >/dev/null 2>&1
    if nx_have_cs; then
        "$NX" compile-native "tests/systems/zip/$f.nx" -o "$W/$f.cs.s" --target windows-x64 >/dev/null 2>&1
        if cmp -s "$W/$f.s" "$W/$f.cs.s"; then ok "$f: .s для Windows від nxc = C#"; else bad "$f: .s від nxc != C#"; fi
    fi
    "$W/nxc" --asm "$W/$f.s" -o "$W/$f.exe" --pe || bad "$f: PE"
done
[ $fail = 0 ] || { echo "Успішно: $pass | Провалено: $fail"; exit 1; }

# дерево: теки, файли з вмістом (sha1) і часом зміни, округленим униз до 2 с (точність DOS)
tree() {
    (cd "$1" && find . -mindepth 1 | LC_ALL=C sort | while IFS= read -r f; do
        if [ -d "$f" ]; then echo "D $f"
        else echo "F $f $(stat -c %s "$f") $(( $(stat -c %Y "$f") / 2 * 2 )) $(sha1sum < "$f" | cut -c1-16)"; fi
    done)
}

S="$W/src"
mkdir -p "$S/a/b/c" "$S/порожня" "$S/a/порожня2" "$S/тека з пробілом"
for i in $(seq 1 20); do cat "$ROOT/lib/sys/"*.nx; done | head -c 3000000 > "$S/a/text.txt"
head -c 500000 /dev/urandom > "$S/a/b/random.bin"
: > "$S/empty.txt"
printf 'привіт' > "$S/тека з пробілом/файл ї.txt"
printf '#!/bin/sh\necho hi\n' > "$S/a/b/c/run.sh"
touch -d '2024-02-29 23:59:58' "$S/a/b/random.bin"
touch -d '2026-07-15 12:34:56' "$S/a/b/c/run.sh"
tree "$S" > "$W/tree_src"

echo "== 1. Архів з Windows -> Linux"
(cd "$W" && wrun zip_make.exe win.zip src 2>/dev/null | tr -d "\r") > "$W/make_win"
if [ ! -s "$W/make_win" ] && [ -f "$W/win.zip" ]; then ok "zipCreate на Windows"; else bad "zipCreate на Windows" "$(cat "$W/make_win")"; fi
if unzip -tq "$W/win.zip" >/dev/null 2>&1; then ok "unzip -t архіву з Windows"; else bad "unzip -t архіву з Windows" "$(unzip -t "$W/win.zip" 2>&1 | tail -5)"; fi
if python3 -I -c 'import sys,zipfile; z=zipfile.ZipFile(sys.argv[1]); sys.exit(1 if z.testzip() else 0)' "$W/win.zip"; then
    ok "Python zipfile: архів з Windows, CRC усіх записів"; else bad "Python zipfile: архів з Windows"; fi
(cd "$W" && ./sy_zip_read win.zip x_lin a/b/c/run.sh one_lin/run.sh) > "$W/read_lin" 2>&1
tree "$W/x_lin" > "$W/tree_x_lin"
check "Linux розпакував архів з Windows: те саме дерево й час" "$W/tree_src" "$W/tree_x_lin"
mkdir -p "$W/x_unzip"; unzip -q "$W/win.zip" -d "$W/x_unzip"
diff <(cut -d' ' -f1-3,5 "$W/tree_src") <(tree "$W/x_unzip" | cut -d' ' -f1-3,5) >/dev/null && ok "unzip розпакував архів з Windows: той самий вміст" || bad "unzip: вміст архіву з Windows"

echo "== 2. Архів з Linux -> Windows"
(cd "$W" && ./sy_zip_make lin.zip src) > "$W/make_lin" 2>&1
(cd "$W" && wrun zip_read.exe lin.zip x_win a/b/c/run.sh one_win/run.sh 2>/dev/null | tr -d "\r") > "$W/read_win"
tree "$W/x_win" > "$W/tree_x_win"
check "Windows розпакував архів з Linux: те саме дерево й час" "$W/tree_src" "$W/tree_x_win"
if cmp -s "$W/one_win/run.sh" "$S/a/b/c/run.sh"; then ok "zipExtractEntry на Windows"; else bad "zipExtractEntry на Windows"; fi
(cd "$W" && ./sy_zip_read lin.zip x_lin2 a/b/c/run.sh one_lin2/run.sh) > "$W/read_lin2" 2>&1
# порядок записів у двох архівах різний (порядок теки в ОС), тож вивід порівнюємо відсортованим
norm() { tr -d '[]' | tr ',' '\n' | sed 's/^ //' | LC_ALL=C sort; }
check "вивід zip_read (Windows) = Linux на тому самому архіві" "$W/read_lin2" "$W/read_win"
check "списки записів обох архівів однакові" <(head -1 "$W/read_lin" | norm) <(head -1 "$W/read_win" | norm)

echo "== 3. Сторонні архіви (Python zipfile): Windows = Linux"
python3 -I - "$W" <<'PY'
import sys, zipfile, os
w = sys.argv[1]
def mk(name, entries, comp=zipfile.ZIP_DEFLATED, z64=False):
    with zipfile.ZipFile(os.path.join(w, name), 'w', comp) as z:
        for n, d in entries:
            zi = zipfile.ZipInfo(n, (2021, 3, 4, 5, 6, 8))
            zi.compress_type = comp
            zi.external_attr = (0o100640 << 16) if not n.endswith('/') else (0o40755 << 16) | 0x10
            with z.open(zi, 'w', force_zip64=z64) as f:
                f.write(d)
mk('p_deflate.zip', [('a.txt', b'hello ' * 1000), ('d/', b''), ('d/b.txt', os.urandom(5000))])
mk('p_stored.zip', [('a.txt', b'stored'), ('e.txt', b'')], zipfile.ZIP_STORED)
mk('p_zip64.zip', [('a.txt', b'z64 ' * 10000)], z64=True)
mk('p_slip.zip', [('ok.txt', b'ok'), ('../evil.txt', b'evil')])
mk('p_slip2.zip', [('ok.txt', b'ok'), ('..\\evil2.txt', b'evil')])
open(os.path.join(w, 'p_notzip.zip'), 'wb').write(b'PK\x03\x04 not really a zip archive' * 3)
PY
for z in p_deflate p_stored p_zip64 p_slip p_notzip; do
    rm -rf "$W/xl" "$W/xw" "$W/ol" "$W/ow"
    (cd "$W" && ./sy_zip_read $z.zip xl a.txt ol/a.txt 2>&1) | sed "s#$W/##g; s#xl#X#g; s#ol/#O/#g" > "$W/r_lin"
    (cd "$W" && wrun zip_read.exe $z.zip xw a.txt ow/a.txt 2>/dev/null | tr -d "\r") | sed "s#/Z:$W/##g; s#xw#X#g; s#ow/#O/#g" > "$W/r_win"
    { [ -d "$W/xl" ] && tree "$W/xl"; [ -d "$W/ol" ] && tree "$W/ol"; } >> "$W/r_lin" 2>/dev/null
    { [ -d "$W/xw" ] && tree "$W/xw"; [ -d "$W/ow" ] && tree "$W/ow"; } >> "$W/r_win" 2>/dev/null
    check "$z: вивід і файли на Windows = Linux" "$W/r_lin" "$W/r_win"
done
# "..\" - роздільник лише на Windows: там це zip-slip, файла за межами теки бути не повинно
rm -rf "$W/xw"
(cd "$W" && wrun zip_read.exe p_slip2.zip xw a.txt ow/a.txt 2>/dev/null | tr -d "\r") > "$W/r_slip2"
if grep -q "Zip Slip" "$W/r_slip2" && [ ! -e "$W/evil2.txt" ]; then ok "p_slip2: '..\\' на Windows зупинено як zip-slip"; else bad "p_slip2: '..\\' на Windows" "$(cat "$W/r_slip2")"; fi

echo "======================================"
echo "Успішно: $pass | Провалено: $fail"
[ $fail = 0 ]
