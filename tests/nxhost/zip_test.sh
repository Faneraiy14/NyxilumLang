#!/bin/bash
# zip_test.sh - zip у нативному nx (nxhost-nx/hostzip.nx поверх lib/sys/zip) проти C-версії (nxhost/zip.c).
# Однакові вихід скрипта і байти архіву, читання навхрест, зіпсовані архіви, Zip Slip, великі файли.
# Запуск: NX_NEXT_C=/tmp/zip-c/nx-next NX_NEXT_NX=/tmp/zip-out/nx bash tests/nxhost/zip_test.sh
# (NX_GC_STRESS=1 - те саме під GC-стресом.)
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CB="${NX_NEXT_C:?NX_NEXT_C}"; NB="${NX_NEXT_NX:?NX_NEXT_NX}"
export NX_NO_CACHE=1
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
pass=0; fail=0
ok() { pass=$((pass+1)); echo "  OK    $1"; }
bad() { fail=$((fail+1)); echo "  ПРОВАЛ $1"; }
check() { if cmp -s "$2" "$3"; then ok "$1"; else bad "$1"; diff "$2" "$3" | head -5; fi; }
run() { local b="$1" s="$2"; shift 2; (cd "$W" && "$b" "$HERE/$s" "$@" 2>&1) | sed "s#$W#W#g"; }
tree() { (cd "$1" 2>/dev/null && find . -mindepth 1 | LC_ALL=C sort | while IFS= read -r f; do
    if [ -d "$f" ]; then echo "D $f"; else echo "F $f $(stat -c '%a %s %Y' "$f" | awk '$2 == 0 {$3 = "-"} {print}') $(sha1sum < "$f" | cut -c1-16)"; fi; done); }  # час порожніх (недописаних) файлів - "зараз", не порівнюємо
S="$W/src"; mkdir -p "$S/a/b" "$S/порожня" "$S/тека 2"
: > "$S/empty.txt"
printf 'привіт' > "$S/тека 2/файл ї.txt"
for i in $(seq 1 30); do cat "$HERE/../../nxhost/"*.c; done | head -c 5000000 > "$S/a/text.txt"
head -c 3000000 /dev/urandom > "$S/a/b/random.bin"
printf '#!/bin/sh\n' > "$S/a/run.sh"; chmod 755 "$S/a/run.sh"
touch -d '2024-02-29 23:59:58' "$S/a/b/random.bin"
for who in c nx; do
    b=$CB; [ $who = nx ] && b=$NB
    run "$b" zip_make.nx "$W/$who.zip" "$S" > "$W/make_$who"
done
check "zipCreate: вивід" "$W/make_c" "$W/make_nx"
# байти: записи-теки несуть "зараз" (як у .NET) і залежать від секунди, тож порівнюємо дерево без порожніх тек
cp -a "$S" "$W/src2"; rmdir "$W/src2/порожня"
run "$CB" zip_make.nx "$W/c2.zip" "$W/src2" >/dev/null; run "$NB" zip_make.nx "$W/nx2.zip" "$W/src2" >/dev/null
check "zipCreate: архіви побайтово однакові" "$W/c2.zip" "$W/nx2.zip"
unzip -tq "$W/nx.zip" >/dev/null 2>&1 && ok "unzip -t архіву Nyx" || bad "unzip -t архіву Nyx"
# читання навхрест
for z in c nx; do for who in c nx; do
    b=$CB; [ $who = nx ] && b=$NB
    rm -rf "$W/x_${z}_$who" "$W/o_${z}_$who"
    run "$b" zip_read.nx "$W/$z.zip" "$W/x_${z}_$who" "a/run.sh" "$W/o_${z}_$who/r.sh" > "$W/r_${z}_$who"
    sed -i "s#x_${z}_$who#X#g; s#o_${z}_$who#O#g" "$W/r_${z}_$who"
    { tree "$W/x_${z}_$who"; tree "$W/o_${z}_$who"; } > "$W/t_${z}_$who"
done; done
for k in c_nx nx_c nx_nx; do
    check "читання $k == c_c: вивід" "$W/r_c_c" "$W/r_$k"
    check "читання $k == c_c: файли" "$W/t_c_c" "$W/t_$k"
done
# порожній архів/тека
mkdir "$W/empty_dir"
for who in c nx; do b=$CB; [ $who = nx ] && b=$NB
    run "$b" zip_make.nx "$W/e_$who.zip" "$W/empty_dir" > "$W/em_$who"
    run "$b" zip_read.nx "$W/e_$who.zip" "$W/ex_$who" "x" "$W/ey_$who" >> "$W/em_$who"
    sed -i "s#ex_$who#EX#g; s#ey_$who#EY#g" "$W/em_$who"
done
check "порожня тека: вивід" "$W/em_c" "$W/em_nx"
cmp -s "$W/e_c.zip" "$W/e_nx.zip" && ok "порожній архів: байти" || bad "порожній архів: байти"
# зіпсовані архіви
python3 -I - "$W" <<'PY'
import sys, zipfile, os, struct, zlib
w = sys.argv[1]
src = open(os.path.join(w, 'c.zip'), 'rb').read()
open(os.path.join(w, 'bad_trunc.zip'), 'wb').write(src[:len(src)//2])
open(os.path.join(w, 'bad_tail.zip'), 'wb').write(src[:-10])
open(os.path.join(w, 'bad_garbage.zip'), 'wb').write(os.urandom(5000))
open(os.path.join(w, 'bad_empty.zip'), 'wb').write(b'')
# неправильний CRC і зіпсований потік
with zipfile.ZipFile(os.path.join(w, 'p.zip'), 'w', zipfile.ZIP_DEFLATED) as z:
    z.writestr('a.txt', b'hello world ' * 500); z.writestr('b.txt', b'second' * 100)
d = bytearray(open(os.path.join(w, 'p.zip'), 'rb').read())
d[14] ^= 0xff
open(os.path.join(w, 'bad_crc.zip'), 'wb').write(d)
d = bytearray(open(os.path.join(w, 'p.zip'), 'rb').read())
for i in range(40, 60): d[i] ^= 0x5a
open(os.path.join(w, 'bad_data.zip'), 'wb').write(d)
# Zip Slip і дивні імена
with zipfile.ZipFile(os.path.join(w, 'slip.zip'), 'w') as z:
    z.writestr('ok.txt', b'ok'); z.writestr('../evil.txt', b'evil'); z.writestr('a/../../evil2.txt', b'e')
with zipfile.ZipFile(os.path.join(w, 'abs.zip'), 'w') as z:
    z.writestr('/tmp/nx_zip_test_abs.txt', b'abs')
with zipfile.ZipFile(os.path.join(w, 'uni.zip'), 'w') as z:
    z.writestr('юнікод/файл.txt', b'u'); z.writestr('dir/', b'')
PY
for z in bad_trunc bad_tail bad_garbage bad_empty bad_crc bad_data slip abs uni nonexist; do
    for who in c nx; do b=$CB; [ $who = nx ] && b=$NB
        rm -rf "$W/xx_$who" "$W/oo_$who"
        run "$b" zip_read.nx "$W/$z.zip" "$W/xx_$who" "a.txt" "$W/oo_$who/a.txt" > "$W/q_$who"
        { tree "$W/xx_$who"; tree "$W/oo_$who"; } >> "$W/q_$who"
        sed -i "s#xx_$who#XX#g; s#oo_$who#OO#g" "$W/q_$who"
    done
    check "$z: однаково" "$W/q_c" "$W/q_nx"
    grep -q 'ПОМИЛКА\|Zip Slip' "$W/q_nx" && echo "        ($(grep -m1 'ПОМИЛКА' "$W/q_nx" | cut -c1-90))"
done
[ ! -e "$W/evil.txt" ] && ok "Zip Slip: файл поза текою не створено" || bad "Zip Slip: створено evil.txt"
[ ! -e /tmp/nx_zip_test_abs.txt ] || { bad "абсолютний шлях записано в /tmp"; }
echo; echo "Підсумок: однаково $pass, провалів $fail"; [ $fail = 0 ]
