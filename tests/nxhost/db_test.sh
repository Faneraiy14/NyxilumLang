#!/bin/bash
# db_test.sh - NyxilumDb у нативному nx (nxhost-nx/hostdb.nx поверх lib/sys/db) проти C-версії (nxhost/db.c).
# Однакові вивід скрипта і байти файлів бази, читання навхрест (записала C - читає Nyx і навпаки),
# тисячі ключів, перевідкриття, checkpoint, помилки хендла й ключів, зіпсовані й обрізані файли,
# повторне відкриття тієї самої бази.
# Запуск: NX_NEXT_C=/tmp/db-c/nx-next NX_NEXT_NX=/tmp/db-out/nx bash tests/nxhost/db_test.sh
# (NX_GC_STRESS=1 - те саме під GC-стресом.)
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
CB="${NX_NEXT_C:-$ROOT/nxhost/build/nx-next}"; NB="${NX_NEXT_NX:?NX_NEXT_NX}"
# Етап 4: без C nx його роль грає Nyx, а все, що «записала C» (вивід, sha256 файлів бази), звіряється із
# золотом C tests/golden/cref/db (cgold)
C="$CB"; CREF_TEST=db; . "$ROOT/tests/nxhost/cref.sh"
export NX_NO_CACHE=1
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
pass=0; fail=0
ok() { pass=$((pass+1)); echo "  OK    $1"; }
bad() { fail=$((fail+1)); echo "  ПРОВАЛ $1"; }
check() { if cmp -s "$2" "$3"; then ok "$1"; else bad "$1"; diff "$2" "$3" | head -8; fi; }
bin() { if [ "$1" = c ] && have_c; then echo "$CB"; else echo "$NB"; fi; }
# run <c|nx> <тека бази> <фаза> - вивід без шляху теки
run() { local who="$1" d="$2" ph="$3"; (cd "$W" && "$(bin "$who")" "$HERE/db_test.nx" "$d" "$ph" 2>&1) | sed "s#$W#W#g"; }
files() { for f in nyxilumdb.snap nyxilumdb.wal; do [ -f "$1/$f" ] && echo "$f $(sha256sum < "$1/$f" | cut -c1-16) $(stat -c %s "$1/$f")"; done; }
same_files() { files "$2" > "$W/f1"; files "$3" > "$W/f2"; check "$1" "$W/f1" "$W/f2"; }
gfiles() { files "$2" > "$W/gf"; cgold "$1" "$W/gf"; }   # файли бази, записані «C» - проти золота
fresh() { rm -rf "$W/$1"; mkdir -p "$W/$1"; }

for ph in ops many two crash; do
    echo "== фаза $ph: C і Nyx"
    for who in c nx; do rm -rf "$W/d_$who"; run $who "$W/d_$who" $ph > "$W/o_$who"; done
    sed -i "s#d_c#D#g; s#d_nx#D#g" "$W/o_c" "$W/o_nx"
    cgold "$ph.out" "$W/o_c"; gfiles "$ph.files" "$W/d_c"
    check "$ph: вивід скрипта" "$W/o_c" "$W/o_nx"
    same_files "$ph: файли бази побайтово" "$W/d_c" "$W/d_nx"
    # читання навхрест
    for wr in c nx; do for rd in c nx; do
        rm -rf "$W/x_$wr$rd"; cp -r "$W/d_$wr" "$W/x_$wr$rd"
        run $rd "$W/x_$wr$rd" dump | sed "s#x_$wr$rd#X#g" > "$W/r_$wr$rd"
    done; done
    cgold "$ph.read_cc" "$W/r_cc"; cgold "$ph.read_nxc" "$W/r_nxc"; gfiles "$ph.files_after_dump" "$W/x_cc"
    check "$ph: читає C те, що записала C == читає Nyx те, що записала C" "$W/r_cc" "$W/r_cnx"
    check "$ph: читає C те, що записав Nyx == читає Nyx те, що записав Nyx" "$W/r_nxc" "$W/r_nxnx"
    check "$ph: C->C == Nyx->Nyx" "$W/r_cc" "$W/r_nxnx"
    same_files "$ph: файли після dump (C читає C-базу / Nyx читає C-базу)" "$W/x_cc" "$W/x_cnx"
done

echo "== почергові сесії"
for first in c nx; do
    second=$([ $first = c ] && echo nx || echo c)
    fresh s; fresh s2
    run $first "$W/s/db" crash >/dev/null; run $second "$W/s/db" many >/dev/null; run $first "$W/s/db" crash >/dev/null
    cp -r "$W/s/db" "$W/s2/db"
    run c "$W/s/db" dump > "$W/p1"; run nx "$W/s2/db" dump > "$W/p2"
    cgold "sess-$first.dump" "$W/p1"; gfiles "sess-$first.files" "$W/s/db"
    check "$first-$second-$first: обидва бачать те саме" "$W/p1" "$W/p2"
    same_files "$first-$second-$first: файли" "$W/s/db" "$W/s2/db"
done

echo "== зіпсовані й обрізані файли"
python3 -I -c 'import random,sys; open(sys.argv[1],"wb").write(random.Random(5).randbytes(5000))' "$W/garbage"
fresh base
run c "$W/base/db" many >/dev/null; run c "$W/base/db" crash >/dev/null   # знімок + журнал
corrupt() {
    local name="$1" how="$2" who
    for who in c nx; do
        fresh "p_$who"; cp -r "$W/base/db" "$W/p_$who/db"
        (cd "$W/p_$who/db" && eval "$how")
        { run $who "$W/p_$who/db" dump; run $who "$W/p_$who/db" crash; run $who "$W/p_$who/db" dump; } | sed "s#p_$who#P#g" > "$W/co_$who"
    done
    local key; key=$(printf %s "$how" | cksum | cut -d' ' -f1)
    cgold "corrupt-$key.out" "$W/co_c"; gfiles "corrupt-$key.files" "$W/p_c/db"
    check "$name: вивід" "$W/co_c" "$W/co_nx"
    same_files "$name: файли" "$W/p_c/db" "$W/p_nx/db"
}
corrupt "обрізаний журнал (-5)" 'truncate -s -5 nyxilumdb.wal'
corrupt "журнал до 3 байтів" 'truncate -s 3 nyxilumdb.wal'
corrupt "журнал до 9 байтів" 'truncate -s 9 nyxilumdb.wal'
corrupt "зіпсований байт журналу" 'n=$(stat -c %s nyxilumdb.wal); printf "\xff" | dd of=nyxilumdb.wal bs=1 seek=$((n-3)) conv=notrunc 2>/dev/null'
corrupt "хибна сигнатура журналу" 'printf "XXXX" | dd of=nyxilumdb.wal bs=1 conv=notrunc 2>/dev/null'
corrupt "порожній журнал" 'truncate -s 0 nyxilumdb.wal'
corrupt "знімок обрізаний" 'truncate -s 17 nyxilumdb.snap'
corrupt "знімок: зіпсований футер" 'n=$(stat -c %s nyxilumdb.snap); printf "\x01" | dd of=nyxilumdb.snap bs=1 seek=$((n-2)) conv=notrunc 2>/dev/null'
corrupt "знімок: зіпсований запис" 'printf "\x01" | dd of=nyxilumdb.snap bs=1 seek=40 conv=notrunc 2>/dev/null'
corrupt "знімок: сміття замість файлу" 'cp "$W/garbage" nyxilumdb.snap'
corrupt "журнал: сміття замість файлу" 'cp "$W/garbage" nyxilumdb.wal'
corrupt "залишок .snap.tmp" 'head -c 100 nyxilumdb.snap > nyxilumdb.snap.tmp'
corrupt "журнал - тека" 'rm nyxilumdb.wal; mkdir nyxilumdb.wal'
corrupt "знімок - тека" 'rm nyxilumdb.snap; mkdir nyxilumdb.snap'

echo "== нема прав на теку"
if [ "$(id -u)" != 0 ]; then
    for who in c nx; do
        fresh "r_$who"; run $who "$W/r_$who/db" crash >/dev/null; chmod 000 "$W/r_$who/db/nyxilumdb.wal"
        run $who "$W/r_$who/db" dump | sed "s#r_$who#R#g" > "$W/ro_$who"; chmod 600 "$W/r_$who/db/nyxilumdb.wal"
    done
    cgold "noperm.out" "$W/ro_c"
    check "журнал без прав: вивід" "$W/ro_c" "$W/ro_nx"
fi

echo
echo "Підсумок: однаково $pass, провалів $fail"
[ $fail = 0 ]
