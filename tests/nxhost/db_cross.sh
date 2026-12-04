#!/bin/bash
# ============================================================
# db_cross.sh — Фаза H3.2 (SELFHOST_ROADMAP.md): база NyxilumDb у nx-next
# (nxhost/db.c) проти C#-nx (бібліотека NyxilumDb) — формат файлів спільний.
#
#  1. Записав C#-nx — прочитав nx-next, і навпаки (закрита база - знімок;
#     «падіння» без dbClose - лише журнал; понад 4 МБ - компакція посередині;
#     почергові сесії cs -> nn -> cs в одній базі).
#  2. Той самий запис обома дає побайтово однакові файли бази.
#  3. Пошкодження (як у тестах самої бібліотеки): обрізаний кадр у кінці
#     журналу, зіпсований байт в останньому записі, сміття в кінці, зіпсований
#     футер знімка, хибна сигнатура журналу, журнал коротший за заголовок -
#     обидва відновлюють те саме (той самий вивід, ті самі тексти помилок),
#     а файли після відкриття-закриття однакові побайтово.
#
# Запуск:  NX_EXE=.../Nx NX_NEXT=.../nx-next bash tests/nxhost/db_cross.sh
# ============================================================
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
. "$ROOT/tests/common.sh"
NEXT="${NX_NEXT:-$ROOT/nxhost/build/nx-next}"
[ -x "$NEXT" ] || { echo "Не знайдено: $NEXT"; exit 1; }
# H8: без C#-nx роль cs грає теж nx-next (секції 1, 2, 4 - узгодженість nx-next із собою),
# а сумісність із C# перевіряє секція 0 - заморожене золото tests/golden/db/ (sha256 файлів
# бази, які пише C#, і його дамп). NX_GOLDEN_WRITE=1 з C# - перезаписати золото.
G="$ROOT/tests/golden/db"
export NX_NO_CACHE=1
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
cp "$HERE/db_write.nx" "$HERE/db_dump.nx" "$W/"
fail=0; pass=0
bin() { if [ "$1" = cs ] && nx_have_cs; then echo "$NX"; else echo "$NEXT"; fi; }

# run <cs|nn> <тека-роботи> <скрипт> <аргументи...> - вивід без тек роботи
run() {
    local who="$1" dir="$2" s="$3"; shift 3
    (cd "$dir" && "$(bin "$who")" "$W/$s" "$@" 2>&1) | sed "s#$dir#DIR#g"
}

check() {   # check <назва> <файл1> <файл2>
    if cmp -s "$2" "$3"; then pass=$((pass + 1)); echo "  OK    $1"
    else fail=$((fail + 1)); echo "  ПРОВАЛ $1"; diff "$2" "$3" | head -10; fi
}

same_files() {   # same_files <назва> <тека1> <тека2>
    local ok=1
    for f in nyxilumdb.snap nyxilumdb.wal; do
        if [ -e "$2/$f" ] || [ -e "$3/$f" ]; then cmp -s "$2/$f" "$3/$f" || ok=0; fi
    done
    if [ $ok = 1 ]; then pass=$((pass + 1)); echo "  OK    $1"
    else fail=$((fail + 1)); echo "  ПРОВАЛ $1"; ls -l "$2" "$3"; fi
}

fresh() { rm -rf "$W/$1"; mkdir -p "$W/$1"; }

echo "== 0. Формат бази = C# (золото: sha256 файлів і дамп)"
hashes() { (cd "$1" && for f in nyxilumdb.snap nyxilumdb.wal; do [ -e "$f" ] && echo "$f $(sha256sum < "$f" | cut -c1-64)"; done); }
for mode in close crash; do
    for set in a big; do
        k="${mode}_$set"; fresh g
        if [ -n "${NX_GOLDEN_WRITE:-}" ]; then
            nx_have_cs || { echo "NX_GOLDEN_WRITE потребує C#-nx"; exit 1; }
            mkdir -p "$G"
            run cs "$W/g" db_write.nx db $mode $set >/dev/null
            hashes "$W/g/db" > "$G/$k.sha256"
            run cs "$W/g" db_dump.nx db > "$G/$k.dump"
        fi
        [ -f "$G/$k.sha256" ] || { fail=$((fail + 1)); echo "  ПРОВАЛ нема золота tests/golden/db/$k.*"; continue; }
        fresh g
        run nn "$W/g" db_write.nx db $mode $set >/dev/null
        hashes "$W/g/db" > "$W/h"
        check "nx-next пише ті самі байти, що C# ($mode, $set)" "$G/$k.sha256" "$W/h"
        run nn "$W/g" db_dump.nx db > "$W/d"
        check "nx-next читає так само, як C# ($mode, $set)" "$G/$k.dump" "$W/d"
    done
done
nx_have_cs || echo "  (C#-nx нема: у секціях 1, 2, 4 обидві сторони - nx-next)"

echo "== 1. Запис одним - читання іншим"
for mode in close crash; do
    for set in a big; do
        for wr in cs nn; do
            rd=$([ $wr = cs ] && echo nn || echo cs)
            fresh w1; fresh w2
            run $wr "$W/w1" db_write.nx db $mode $set >/dev/null
            cp -r "$W/w1/db" "$W/w2/db"
            run $wr "$W/w1" db_dump.nx db > "$W/o1"
            run $rd "$W/w2" db_dump.nx db > "$W/o2"
            check "$wr пише ($mode, $set) -> $rd читає" "$W/o1" "$W/o2"
            same_files "$wr/$rd: файли після закриття однакові ($mode, $set)" "$W/w1/db" "$W/w2/db"
        done
    done
done

echo "== 2. Почергові сесії в одній базі (cs -> nn -> cs і навпаки)"
for first in cs nn; do
    second=$([ $first = cs ] && echo nn || echo cs)
    fresh s
    run $first "$W/s" db_write.nx db crash a >/dev/null
    run $second "$W/s" db_write.nx db crash b >/dev/null
    run $first "$W/s" db_write.nx db close big >/dev/null
    run cs "$W/s" db_dump.nx db > "$W/o1"
    run nn "$W/s" db_dump.nx db > "$W/o2"
    check "сесії $first-$second-$first: обидва бачать те саме" "$W/o1" "$W/o2"
done

echo "== 3. Той самий запис - однакові байти"
for mode in close crash; do
    fresh c; fresh n
    run cs "$W/c" db_write.nx db $mode a >/dev/null
    run nn "$W/n" db_write.nx db $mode a >/dev/null
    same_files "файли бази cs == nn ($mode)" "$W/c/db" "$W/n/db"
done

echo "== 4. Пошкоджені файли"
# corrupt <назва> <команда над теками>: база з журналом (crash) і знімком
corrupt() {
    local name="$1" how="$2"
    fresh base
    run cs "$W/base" db_write.nx db close a >/dev/null      # знімок
    run cs "$W/base" db_write.nx db crash b >/dev/null      # + журнал
    (cd "$W/base/db" && eval "$how")
    for who in cs nn; do
        fresh "p_$who"
        cp -r "$W/base/db" "$W/p_$who/db"
        run $who "$W/p_$who" db_dump.nx db > "$W/out_$who"
        run $who "$W/p_$who" db_write.nx db close b >/dev/null 2>&1   # дописати після відновлення
        run $who "$W/p_$who" db_dump.nx db >> "$W/out_$who"
    done
    check "$name: однакове відновлення" "$W/out_cs" "$W/out_nn"
    same_files "$name: однакові файли після" "$W/p_cs/db" "$W/p_nn/db"
}
corrupt "обрізаний кадр у кінці журналу" 'truncate -s -5 nyxilumdb.wal'
corrupt "зіпсований байт в останньому записі" 'n=$(stat -c %s nyxilumdb.wal); printf "\xff" | dd of=nyxilumdb.wal bs=1 seek=$((n - 3)) conv=notrunc 2>/dev/null'
corrupt "зіпсований байт посередині журналу" 'n=$(stat -c %s nyxilumdb.wal); printf "\x00" | dd of=nyxilumdb.wal bs=1 seek=$((n / 2)) conv=notrunc 2>/dev/null'
corrupt "сміття в кінці журналу" 'printf "garbage\x01\x02\x03\xff\xff\xff\xff\x00" >> nyxilumdb.wal'
corrupt "абсурдна довжина кадру" 'printf "\xff\xff\xff\x7f\x00\x00\x00\x00" >> nyxilumdb.wal'
corrupt "зіпсований футер знімка" 'n=$(stat -c %s nyxilumdb.snap); printf "\x01" | dd of=nyxilumdb.snap bs=1 seek=$((n - 2)) conv=notrunc 2>/dev/null'
corrupt "зіпсований запис знімка" 'printf "\x01" | dd of=nyxilumdb.snap bs=1 seek=30 conv=notrunc 2>/dev/null'
corrupt "обрізаний знімок" 'truncate -s 15 nyxilumdb.snap'
corrupt "хибна сигнатура журналу" 'printf "XWAL" | dd of=nyxilumdb.wal bs=1 seek=0 conv=notrunc 2>/dev/null'
corrupt "журнал коротший за заголовок" 'truncate -s 3 nyxilumdb.wal'
corrupt "порожній журнал" 'truncate -s 0 nyxilumdb.wal'
corrupt "залишок .snap.tmp від обірваної компакції" 'head -c 100 nyxilumdb.snap > nyxilumdb.snap.tmp'

echo
echo "Підсумок: однаково $pass, провалів $fail"
[ $fail = 0 ]
