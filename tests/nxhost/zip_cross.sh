#!/bin/bash
# ============================================================
# zip_cross.sh — Фаза H3.2 (SELFHOST_ROADMAP.md): zip у nx-next (nxhost/zip.c,
# deflate.c) проти C#-nx (System.IO.Compression) і стандартного unzip.
#
#  1. Одне й те саме дерево (вкладені й порожні теки, порожній файл,
#     UTF-8 імена, стисливий текст на кілька МБ, випадкові байти, права
#     0755/0600, дата до 1980) пакують обидва; байти архівів різні (свій
#     компресор), але: обидва архіви проходять unzip -t і Python zipfile;
#     C#-nx розпаковує архів nx-next, а nx-next - архів C#-nx, з тим самим
#     виводом zipEntries/zipExtract/zipExtractEntry, тим самим вмістом,
#     правами й часом файлів; unzip дає той самий вміст.
#  2. Сторонні архіви (Python zipfile: deflate, без стиснення, ZIP64,
#     zip-slip "../", абсолютний шлях) - той самий вивід і ті самі файли.
#  ZIP_BIG=1 - ще файл понад 4 ГБ (ZIP64; ~1,5 хв і ~5 ГБ вільного місця в $TMPDIR).
#
# Запуск:  NX_EXE=.../Nx NX_NEXT=.../nx-next bash tests/nxhost/zip_cross.sh
# ============================================================
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
. "$ROOT/tests/common.sh"
NEXT="${NX_NEXT:-$ROOT/nxhost/build/nx-next}"
[ -x "$NEXT" ] || { echo "Не знайдено: $NEXT"; exit 1; }
# H8: без C#-nx роль cs грає теж nx-next - лишаються сторонні еталони (unzip -t, Python
# zipfile, сторонні архіви) і узгодженість nx-next із собою. Архіви тут пакуються з
# випадкових даних, тож заморозити вивід C# не можна; живе порівняння з C# - за наявності C#.
nx_have_cs || echo "(C#-nx нема: сторона cs - теж nx-next)"
export NX_NO_CACHE=1
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
fail=0; pass=0
bin() { if [ "$1" = cs ] && nx_have_cs; then echo "$NX"; else echo "$NEXT"; fi; }
run() {   # run <cs|nn> <скрипт> <аргументи...>
    local who="$1" s="$2"; shift 2
    (cd "$W" && "$(bin "$who")" "$HERE/$s" "$@" 2>&1) | sed "s#$W#W#g"
}
ok() { pass=$((pass + 1)); echo "  OK    $1"; }
bad() { fail=$((fail + 1)); echo "  ПРОВАЛ $1"; }
check() { if cmp -s "$2" "$3"; then ok "$1"; else bad "$1"; diff "$2" "$3" | head -10; fi; }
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

echo "== 1. Дерево -> архів обома -> розпакування навхрест"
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
for who in cs nn; do run $who zip_make.nx "$W/$who.zip" "$S" > "$W/make_$who"; done
check "zipCreate: однаковий вивід" "$W/make_cs" "$W/make_nn"
for who in cs nn; do
    if unzip -tq "$W/$who.zip" >/dev/null 2>&1; then ok "unzip -t архіву $who"; else bad "unzip -t архіву $who"; fi
    if python3 -I -c 'import sys,zipfile; z=zipfile.ZipFile(sys.argv[1]); sys.exit(1 if z.testzip() else 0)' "$W/$who.zip"; then
        ok "Python zipfile архіву $who"; else bad "Python zipfile архіву $who"; fi
done
for z in cs nn; do for who in cs nn; do
    rm -rf "$W/x_${z}_$who" "$W/one_${z}_$who"
    run $who zip_read.nx "$W/$z.zip" "$W/x_${z}_$who" "a/b/c/run.sh" "$W/one_${z}_$who/run.sh" > "$W/read_${z}_$who"
    tree "$W/x_${z}_$who" > "$W/tree_${z}_$who"
    tree "$W/one_${z}_$who" >> "$W/tree_${z}_$who"
done; done
check "nn читає архів cs == cs читає архів cs (вивід)" "$W/read_cs_cs" "$W/read_cs_nn"
check "cs читає архів nn == cs читає архів cs (вивід)" "$W/read_cs_cs" "$W/read_nn_cs"
check "nn читає архів nn == cs читає архів cs (вивід)" "$W/read_cs_cs" "$W/read_nn_nn"
check "файли: nn з архіву cs == cs з архіву cs" "$W/tree_cs_cs" "$W/tree_cs_nn"
check "файли: cs з архіву nn == cs з архіву cs" "$W/tree_cs_cs" "$W/tree_nn_cs"
check "файли: nn з архіву nn == cs з архіву cs" "$W/tree_cs_cs" "$W/tree_nn_nn"
content "$S" | grep -v '^\./old' > "$W/c_src"
for z in cs nn; do
    rm -rf "$W/u_$z"; mkdir -p "$W/u_$z"
    (cd "$W/u_$z" && unzip -q "$W/$z.zip")
    content "$W/u_$z" | grep -v '^\./old' > "$W/c_u_$z"
    check "unzip архіву $z: вміст як у джерела" "$W/c_src" "$W/c_u_$z"
done
cat "$W/read_cs_cs"
ls -l "$W/cs.zip" "$W/nn.zip" | awk '{print "  розмір " $9 ": " $5}' | sed "s#$W/##"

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
PY
for z in p_deflate p_stored p_zip64 p_slip p_abs; do
    for who in cs nn; do
        rm -rf "$W/x_$who" "$W/one_$who"
        run $who zip_read.nx "$W/$z.zip" "$W/x_$who" "a.txt" "$W/one_$who/a.txt" > "$W/r_$who"
        { tree "$W/x_$who"; [ -d "$W/one_$who" ] && tree "$W/one_$who"; } >> "$W/r_$who" 2>/dev/null
        sed -i "s#x_$who#x_WHO#g; s#one_$who#one_WHO#g" "$W/r_$who"
    done
    check "$z: однаковий вивід і файли" "$W/r_cs" "$W/r_nn"
done

if [ "${ZIP_BIG:-0}" = 1 ]; then
    echo "== 3. Файл понад 4 ГБ (ZIP64)"
    mkdir -p "$W/big"
    truncate -s 4400000000 "$W/big/huge.bin"
    printf 'tail' >> "$W/big/huge.bin"
    for who in cs nn; do run $who zip_make.nx "$W/big_$who.zip" "$W/big" > /dev/null; done
    for z in cs nn; do
        other=$([ $z = cs ] && echo nn || echo cs)
        if unzip -tq "$W/big_$z.zip" >/dev/null 2>&1; then ok "unzip -t ZIP64 архіву $z"; else bad "unzip -t ZIP64 архіву $z"; fi
        rm -rf "$W/xb"
        run $other zip_read.nx "$W/big_$z.zip" "$W/xb" "нема.bin" "$W/xb1" > "$W/rb_$z"
        if cmp -s "$W/big/huge.bin" "$W/xb/huge.bin"; then ok "$other розпакував ZIP64 архів $z"; else bad "$other розпакував ZIP64 архів $z"; fi
        rm -rf "$W/xb" "$W/xb1"
    done
    check "ZIP64: однаковий вивід читання" "$W/rb_cs" "$W/rb_nn"
fi

echo
echo "Підсумок: однаково $pass, провалів $fail"
[ $fail = 0 ]
