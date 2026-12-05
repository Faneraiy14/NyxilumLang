#!/bin/bash
# Перехресні тести sys/zip і sys/deflate (H4.2, системний режим x86-64) проти C#-nx (ZipFile з .NET),
# unzip, Python zipfile і zip (Info-ZIP):
#   1. одне дерево (вкладені й порожні теки, порожній файл, UTF-8 імена, стисливий текст на кілька МБ,
#      випадкові байти, права 0755/0600, дата до 1980) пакують C#-nx і ми; наш архів проходить
#      unzip -t і Python zipfile; C#-nx розпаковує наш архів, а ми - архів C#-nx, з тим самим
#      виводом zipEntries/zipExtract/zipExtractEntry, вмістом, правами й часом файлів; unzip дає той
#      самий вміст;
#   2. сторонні архіви (Python zipfile: deflate, без стиснення, ZIP64, zip-slip "../", абсолютний
#      шлях; zip -r з розширеними полями) - той самий вивід і файли, що в C#-nx;
#   3. є nx-next (NX_NEXT=... або nxhost/build/nx-next) - наш архів побайтово такий самий, як у nx-next
#      (крім часу записів-тек: це «зараз»), а наш deflate - як deflate nx-next;
#   ZIP_BIG=1 - ще файл понад 4 ГБ (ZIP64; ~5 ГБ вільного місця в $TMPDIR).
# Запуск: bash tests/systems/zip_sys_cross.sh   (NX=... - C#-nx; без нього сторона cs - теж nx-next, H8)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
HERE="$(pwd)"
ROOT="$(cd ../.. && pwd)"
. "$ROOT/tests/common.sh"
NEXT="${NX_NEXT:-$ROOT/nxhost/build/nx-next}"
export NX_LIB="$ROOT/lib" NX_NO_CACHE=1
# C#-nx бере sys/* з lib/ поруч із собою (копія при збірці); NX_PATH - щоб брати з репозиторію й без перезбирання
export NX_PATH="${NX_PATH:-$ROOT/lib}"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
pass=0; fail=0
ok() { echo "✅ $1"; pass=$((pass + 1)); }
bad() { echo "❌ $1"; [ -n "$2" ] && printf '%s\n' "$2" | head -12 | sed 's/^/    /'; fail=$((fail + 1)); }
check() { if cmp -s "$2" "$3"; then ok "$1"; else bad "$1" "$(diff "$2" "$3")"; fi; }
for t in unzip zip python3; do command -v $t >/dev/null || { echo "⚠️  $t не знайдено"; exit 1; }; done

for f in zip_make zip_read; do
    if ! out=$(nxc_elf "zip/$f.nx" "$W/sy_$f" 2>&1); then bad "компіляція zip/$f.nx" "$out"; fi
done
[ $fail = 0 ] || { echo "Успішно: $pass | Провалено: $fail"; exit 1; }

# run <cs|sy|nn> <make|read> <аргументи...> - з теки $W, шлях $W у виводі -> W
run() {
    local who="$1" what="$2"; shift 2
    case $who in
        cs) (cd "$W" && "$(nx_have_cs && echo "$NX" || echo "$NEXT")" "$ROOT/tests/nxhost/zip_$what.nx" "$@" 2>&1) ;;
        nn) (cd "$W" && "$NEXT" "$ROOT/tests/nxhost/zip_$what.nx" "$@" 2>&1) ;;
        sy) (cd "$W" && "$W/sy_zip_$what" "$@" 2>&1) ;;
    esac | sed "s#$W#W#g"
}
# список дерева: шлях, права, розмір, час зміни, sha1
tree() {
    (cd "$1" && find . -mindepth 1 | LC_ALL=C sort | while IFS= read -r f; do
        if [ -d "$f" ]; then echo "D $f"
        else echo "F $f $(stat -c '%a %s %Y' "$f") $(sha1sum < "$f" | cut -c1-16)"; fi
    done)
}
content() {   # лише вміст (unzip ставить свої права)
    (cd "$1" && find . -type f | LC_ALL=C sort | while IFS= read -r f; do echo "$f $(sha1sum < "$f" | cut -c1-16)"; done)
}

echo "== 1. Дерево -> архів (C#-nx і ми) -> розпакування навхрест"
S="$W/src"
mkdir -p "$S/a/b/c" "$S/порожня" "$S/a/порожня2" "$S/тека з пробілом"
# стисливий текст 6 МБ (раніше - nxhost/*.c, які Етап 4 прибирає): слова з насінням
python3 -I - "$S/a/text.txt" <<'PY'
import sys, random
r = random.Random(42)
w = ["func", "var", "return", "if", "while", "{", "}", "nyx", "буфер", "привіт", "0x1f", "(", ")"]
t = []; n = 0
while n < 6000000:
    x = r.choice(w) + (" " if r.random() < 0.85 else "\n"); t.append(x); n += len(x.encode())
open(sys.argv[1], "wb").write("".join(t).encode()[:6000000])
PY
head -c 2000000 /dev/urandom > "$S/a/b/random.bin"
: > "$S/empty.txt"
printf 'привіт' > "$S/тека з пробілом/файл ї.txt"
printf '#!/bin/sh\necho hi\n' > "$S/a/b/c/run.sh"; chmod 755 "$S/a/b/c/run.sh"
printf 'secret' > "$S/a/private.txt"; chmod 600 "$S/a/private.txt"
printf 'old' > "$S/old.txt"; touch -d '1975-06-01 12:00:00' "$S/old.txt"
touch -d '2024-02-29 23:59:58' "$S/a/b/random.bin"
touch -d '2026-10-25 03:30:00' "$S/a/b/c/run.sh"      # година, що повторюється при переведенні годинника
for who in cs sy; do run $who make "$W/$who.zip" "$S" > "$W/make_$who"; done
check "zipCreate: вивід як у C#-nx" "$W/make_cs" "$W/make_sy"
if unzip -tq "$W/sy.zip" >/dev/null 2>&1; then ok "unzip -t нашого архіву"; else bad "unzip -t нашого архіву" "$(unzip -t "$W/sy.zip" 2>&1 | tail -5)"; fi
if python3 -I -c 'import sys,zipfile; z=zipfile.ZipFile(sys.argv[1]); sys.exit(1 if z.testzip() else 0)' "$W/sy.zip"; then
    ok "Python zipfile: наш архів, CRC усіх записів"; else bad "Python zipfile: наш архів"; fi
for z in cs sy; do for who in cs sy; do
    rm -rf "$W/x_${z}_$who" "$W/one_${z}_$who"
    run $who read "$W/$z.zip" "$W/x_${z}_$who" "a/b/c/run.sh" "$W/one_${z}_$who/run.sh" > "$W/read_${z}_$who"
    tree "$W/x_${z}_$who" > "$W/tree_${z}_$who"
    tree "$W/one_${z}_$who" >> "$W/tree_${z}_$who"
done; done
check "ми читаємо архів C#-nx == C#-nx читає свій (вивід)" "$W/read_cs_cs" "$W/read_cs_sy"
check "C#-nx читає наш архів == C#-nx читає свій (вивід)" "$W/read_cs_cs" "$W/read_sy_cs"
check "ми читаємо наш архів == C#-nx читає свій (вивід)" "$W/read_cs_cs" "$W/read_sy_sy"
check "файли: ми з архіву C#-nx == C#-nx зі свого (права, час, вміст)" "$W/tree_cs_cs" "$W/tree_cs_sy"
check "файли: C#-nx з нашого архіву == C#-nx зі свого" "$W/tree_cs_cs" "$W/tree_sy_cs"
check "файли: ми з нашого архіву == C#-nx зі свого" "$W/tree_cs_cs" "$W/tree_sy_sy"
content "$S" | grep -v '^\./old' > "$W/c_src"
mkdir -p "$W/u_sy"; (cd "$W/u_sy" && unzip -q "$W/sy.zip")
content "$W/u_sy" | grep -v '^\./old' > "$W/c_u_sy"
check "unzip нашого архіву: вміст як у джерела" "$W/c_src" "$W/c_u_sy"
python3 -I - "$W/sy.zip" "$W/py_list" <<'PY'
import sys, zipfile
with open(sys.argv[2], 'w') as o:
    for i in zipfile.ZipFile(sys.argv[1]).infolist():
        print(i.filename, i.compress_type, i.file_size, oct(i.external_attr >> 16), i.flag_bits & 0x800, file=o)
PY
python3 -I - "$W/cs.zip" "$W/py_list_cs" <<'PY'
import sys, zipfile
with open(sys.argv[2], 'w') as o:
    for i in zipfile.ZipFile(sys.argv[1]).infolist():
        print(i.filename, i.compress_type, i.file_size, oct(i.external_attr >> 16), i.flag_bits & 0x800, file=o)
PY
check "записи (порядок, метод, розмір, права, прапорець UTF-8) як у C#-nx" "$W/py_list_cs" "$W/py_list"
cat "$W/read_cs_cs" | sed 's/^/    /'
ls -l "$W/cs.zip" "$W/sy.zip" | awk '{print "    розмір " $9 ": " $5}' | sed "s#$W/##"

echo "== 2. Сторонні архіви"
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
mk('p_stored.zip', [('s.txt', b'stored'), ('e.txt', b'')], zipfile.ZIP_STORED)
mk('p_zip64.zip', [('big.txt', b'z64 ' * 10000)], z64=True)
mk('p_slip.zip', [('ok.txt', b'ok'), ('../evil.txt', b'evil')])
mk('p_abs.zip', [('/tmp/nx_zip_cross_abs.txt', b'abs')])
# зіпсовані: обрізаний потік deflate, хибні дані deflate посередині великого запису, не архів
data = open(os.path.join(w, 'src/a/text.txt'), 'rb').read()[:1500000]
mk('p_bad.zip', [('a.txt', data)])
b = bytearray(open(os.path.join(w, 'p_bad.zip'), 'rb').read())
for i in range(200000, 200040): b[i] = 0xFF
open(os.path.join(w, 'p_bad.zip'), 'wb').write(b)
mk('p_cut.zip', [('a.txt', data)])
b = bytearray(open(os.path.join(w, 'p_cut.zip'), 'rb').read())   # стиснений розмір у каталозі - удвічі менший
cd = b.rindex(b'PK\x01\x02'); cs = int.from_bytes(b[cd + 20:cd + 24], 'little')
b[cd + 20:cd + 24] = (cs // 2).to_bytes(4, 'little')
open(os.path.join(w, 'p_cut.zip'), 'wb').write(b)
open(os.path.join(w, 'p_notzip.zip'), 'wb').write(b'PK\x03\x04 not really a zip archive' * 3)
PY
# zip (Info-ZIP): розширені поля часу й UID/GID, теки-записи
mkdir -p "$W/iz/tека/під" "$W/iz/порожня"; printf 'info-zip ' > "$W/iz/tека/під/f.txt"; head -c 300000 "$S/a/text.txt" > "$W/iz/t.txt"
(cd "$W/iz" && zip -qr "$W/p_infozip.zip" .)
for z in p_deflate p_stored p_zip64 p_slip p_abs p_bad p_cut p_notzip p_infozip; do
    for who in cs sy; do
        rm -rf "$W/x_$who" "$W/one_$who"
        ent="a.txt"; [ $z = p_infozip ] && ent="./t.txt"
        run $who read "$W/$z.zip" "$W/x_$who" "$ent" "$W/one_$who/a.txt" > "$W/r_$who"
        { tree "$W/x_$who"; [ -d "$W/one_$who" ] && tree "$W/one_$who"; } >> "$W/r_$who" 2>/dev/null
        sed -i "s#x_$who#x_WHO#g; s#one_$who#one_WHO#g" "$W/r_$who"
        # зіпсований deflate: скільки байтів встигло записатись до помилки - залежить від zlib у .NET
        # (на CI змінилось 12.2026 без змін у коді) - порівнюємо наявність і права, не розмір і вміст
        [ $z = p_bad ] && awk '$1 == "F" { $4 = "*"; $5 = "*"; $6 = "*" } { print }' "$W/r_$who" > "$W/r_$who.m" && mv "$W/r_$who.m" "$W/r_$who"
    done
    check "$z: вивід і файли як у C#-nx" "$W/r_cs" "$W/r_sy"
done

echo "== 3. Побайтово як nx-next"
if [ -x "$NEXT" ]; then
    run nn make "$W/nn.zip" "$S" > "$W/make_nn"
    check "zipCreate: вивід як у nx-next" "$W/make_nn" "$W/make_sy"
    # однакові байти, крім DOS-часу записів-тек (у них - час створення архіву)
    if r=$(python3 -I - "$W/nn.zip" "$W/sy.zip" <<'PY'
import sys, zipfile
a, b = (open(p, 'rb').read() for p in sys.argv[1:3])
if len(a) != len(b): print('розмір', len(a), len(b)); sys.exit(1)
skip = set()
cd = a.rindex(b'PK\x05\x06'); cd = int.from_bytes(a[cd + 16:cd + 20], 'little')
z = zipfile.ZipFile(sys.argv[1]); p = cd
for i in z.infolist():
    if i.filename.endswith('/'):
        skip.update(range(i.header_offset + 10, i.header_offset + 14)); skip.update(range(p + 12, p + 16))
    p += 46 + len(i.orig_filename.encode()) + len(i.extra) + len(i.comment)
diff = [k for k in range(len(a)) if a[k] != b[k] and k not in skip]
if diff: print('різниця з', diff[0], 'байтів', len(diff)); sys.exit(1)
print(len(a))
PY
    ); then ok "наш архів = архів nx-next ($r байтів, крім часу тек)"; else bad "наш архів != архів nx-next" "$r"; fi
else echo "⚠️  nx-next не знайдено ($NEXT) - побайтове порівняння пропущено"; fi

if [ "${ZIP_BIG:-0}" = 1 ]; then
    echo "== 4. Файл понад 4 ГБ (ZIP64)"
    mkdir -p "$W/big"
    truncate -s 4400000000 "$W/big/huge.bin"
    printf 'tail' >> "$W/big/huge.bin"
    for who in cs sy; do run $who make "$W/big_$who.zip" "$W/big" > /dev/null; done
    if unzip -tq "$W/big_sy.zip" >/dev/null 2>&1; then ok "unzip -t нашого ZIP64"; else bad "unzip -t нашого ZIP64"; fi
    for z in cs sy; do
        other=$([ $z = cs ] && echo sy || echo cs)
        rm -rf "$W/xb"
        run $other read "$W/big_$z.zip" "$W/xb" "нема.bin" "$W/xb1" > "$W/rb_$z"
        if cmp -s "$W/big/huge.bin" "$W/xb/huge.bin"; then ok "$other розпакував ZIP64 архів $z"; else bad "$other розпакував ZIP64 архів $z"; fi
        rm -rf "$W/xb" "$W/xb1"
    done
    check "ZIP64: однаковий вивід читання" "$W/rb_cs" "$W/rb_sy"
    rm -f "$W/big_cs.zip" "$W/big_sy.zip" "$W/big/huge.bin"
fi
echo "======================================"
echo "Успішно: $pass | Провалено: $fail"
[ $fail = 0 ]
