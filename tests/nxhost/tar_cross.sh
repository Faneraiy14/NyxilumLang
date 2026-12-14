#!/bin/bash
# ============================================================
# tar_cross.sh - tarExtract/tarEntries (tar, tar.gz) у всіх виконавцях: C#-nx, nx-next (C або
# nxhost-nx) і, з TAR_SY=1, системний режим (lib/sys/tar) - проти системного tar і між собою.
#
#  1. Дерево (вкладені теки, порожня тека, порожній файл, UTF-8 імена, ім'я понад 100 і понад 255
#     символів, виконуваний файл, права 0600, символічне й жорстке посилання, стисливий текст і
#     випадкові байти) пакує системний tar у форматах gnu/ustar/pax/posix, звичайно й з gzip:
#     кожен виконавець дає той самий вивід, те саме дерево (вміст, біт виконання, посилання), що й
#     `tar xf`.
#  2. Зловмисні й зіпсовані архіви (tar_gen.py): ../, абсолютний шлях, "C:", '\', посилання назовні,
#     запис крізь посилання (у т.ч. наявне в теці призначення), бомби (ліміт, розмір заголовка,
#     службовий запис, 200001 запис), переповнення розміру, зіпсована контрольна сума, обрізаний tar
#     і gzip, без кінцевих блоків, сміття: усі відхиляються з очікуваним текстом, однаково в усіх
#     виконавців, і нічого не створено поза текою призначення.
#  TAR_BIG=1 - ще замір на великому синтетичному tar.gz (~100 МБ розпакованого): час і пам'ять.
#
# Запуск:  NX_EXE=.../Nx NX_NEXT=.../nx-next [TAR_SY=1] bash tests/nxhost/tar_cross.sh
# ============================================================
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
. "$ROOT/tests/common.sh"
NEXT="${NX_NEXT:-$ROOT/nxhost/build/nx-next}"
[ -x "$NEXT" ] || { echo "Не знайдено: $NEXT"; exit 1; }
for t in tar gzip python3 sha1sum; do command -v $t >/dev/null || { echo "$t не знайдено"; exit 1; }; done
nx_have_cs || echo "(C#-nx нема: сторона cs - теж nx-next)"
export NX_NO_CACHE=1 NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}"
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
fail=0; pass=0
ROLES="cs nn"
if [ -n "${TAR_SY:-}" ]; then
    nxc_elf "$ROOT/tests/systems/tar/tar_read.nx" "$W/sy_tar_read" >/dev/null || { echo "компіляція tar_read.nx (sys) не вдалась"; exit 1; }
    ROLES="cs sy nn"
fi
run() {   # run <cs|nn|sy> <архів> <тека> [ліміт]
    local who="$1"; shift
    case $who in
        cs) if nx_have_cs; then (cd "$W" && timeout 300 "$NX" "$HERE/tar_read.nx" "$@" 2>&1); else (cd "$W" && timeout 300 "$NEXT" "$HERE/tar_read.nx" "$@" 2>&1); fi ;;
        nn) (cd "$W" && timeout 300 "$NEXT" "$HERE/tar_read.nx" "$@" 2>&1) ;;
        sy) (cd "$W" && timeout 300 "$W/sy_tar_read" "$@" 2>&1) ;;
    esac | sed -E "s#$W#W#g; s/рядок [0-9]+: //"
}
ok() { pass=$((pass + 1)); echo "  OK    $1"; }
bad() { fail=$((fail + 1)); echo "  ПРОВАЛ $1"; }
check() { if cmp -s "$2" "$3"; then ok "$1"; else bad "$1"; diff "$2" "$3" | head -10; fi; }
# дерево: тип, шлях, права (лише біт виконання), розмір, sha1 / ціль посилання
tree() {
    (cd "$1" && find . -mindepth 1 | LC_ALL=C sort | while IFS= read -r f; do
        if [ -L "$f" ]; then echo "L $f -> $(readlink "$f")"
        elif [ -d "$f" ]; then echo "D $f"
        else
            x=n; [ -x "$f" ] && x=x
            echo "F $f $x $(stat -c %s "$f") $(sha1sum < "$f" | cut -c1-16)"
        fi
    done)
}

echo "== 1. Дерево -> системний tar -> усі виконавці"
S="$W/src"
L1="$(printf 'd%.0s' $(seq 1 60))"; L2="$(printf 'e%.0s' $(seq 1 60))"; L3="$(printf 'f%.0s' $(seq 1 60))"
mkdir -p "$S/a/b/c" "$S/порожня" "$S/тека з пробілом" "$S/long/$L1/$L2/$L3" "$S/bin"
python3 -I - "$S/a/text.txt" <<'PY'
import sys, random
r = random.Random(7)
w = ["func", "var", "return", "if", "while", "{", "}", "nyx", "буфер", "привіт", "0x1f", "(", ")"]
t = []; n = 0
while n < 3000000:
    x = r.choice(w) + (" " if r.random() < 0.85 else "\n"); t.append(x); n += len(x.encode())
open(sys.argv[1], "wb").write("".join(t).encode()[:3000000])
PY
head -c 1500000 /dev/urandom > "$S/a/b/random.bin"
: > "$S/empty.txt"
printf 'привіт' > "$S/тека з пробілом/файл ї.txt"
printf '#!/bin/sh\necho hi\n' > "$S/bin/java"; chmod 755 "$S/bin/java"
printf 'secret' > "$S/a/private.txt"; chmod 600 "$S/a/private.txt"
printf 'deep' > "$S/long/$L1/$L2/$L3/файл-з-дуже-довгим-шляхом-понад-двісті-п'ятдесят-п'ять-символів.txt"
ln -s ../bin/java "$S/a/link_java"
ln -s a/b/random.bin "$S/link_file"
ln "$S/bin/java" "$S/bin/java_hard"
ln "$S/a/b/random.bin" "$S/a/b/random_hard.bin"
mkdir -p "$W/arch"
n=0
for fmt in gnu ustar posix pax; do
    n=$((n + 1))
    if [ $fmt = ustar ]; then
        # ustar не вміщає довгі імена: окреме дерево без них
        continue
    fi
    tar --format=$fmt -cf "$W/arch/$fmt.tar" -C "$S" . 2>/dev/null
    tar --format=$fmt -czf "$W/arch/$fmt.tar.gz" -C "$S" . 2>/dev/null
done
# ustar: лише короткі імена (prefix/name до 255 розділяється по '/')
mkdir -p "$W/short/x/y" && printf 'u' > "$W/short/x/y/z.txt" && printf '#!/bin/sh\n' > "$W/short/run" && chmod 755 "$W/short/run" && ln -s x/y/z.txt "$W/short/l"
mkdir -p "$W/short/$L1/$L2" && printf 'pfx' > "$W/short/$L1/$L2/prefixed.txt"
tar --format=ustar -cf "$W/arch/ustar.tar" -C "$W/short" . 2>/dev/null
tar --format=ustar -czf "$W/arch/ustar.tar.gz" -C "$W/short" . 2>/dev/null
# без префікса ./ і з нетиповим gzip: -n, найвищий рівень
tar --format=gnu -cf - -C "$S" bin a | gzip -9n > "$W/arch/noprefix.tar.gz"
tar --format=gnu -cf "$W/arch/ctrl.tar" -C "$S" bin a
for a in "$W"/arch/*.tar "$W"/arch/*.tar.gz; do
    b="$(basename "$a")"
    rm -rf "$W/ref_$b" && mkdir "$W/ref_$b" && tar -xf "$a" -C "$W/ref_$b" 2>/dev/null
    tree "$W/ref_$b" > "$W/reftree_$b"
    first=
    for who in $ROLES; do
        rm -rf "$W/x_${who}_$b"
        run $who "$a" "$W/x_${who}_$b" > "$W/out_${who}_$b"
        tree "$W/x_${who}_$b" > "$W/tree_${who}_$b"
        # дерево збігається з tar xf (жорсткі посилання tar xf робить посиланнями, ми - копіями: вміст той самий)
        check "$b: $who - дерево як у tar xf" "$W/reftree_$b" "$W/tree_${who}_$b"
        if [ -z "$first" ]; then first=$who; else check "$b: вивід $who = $first" "$W/out_${first}_$b" "$W/out_${who}_$b"; fi
    done
done
# кількість файлів: файли + жорсткі посилання, без тек і символічних посилань
if grep -q "^extract: 9$" "$W/out_cs_gnu.tar.gz" 2>/dev/null; then ok "gnu.tar.gz: 9 файлів"; else bad "gnu.tar.gz: кількість файлів ($(grep extract "$W/out_cs_gnu.tar.gz"))"; fi
# повторне розпакування поверх (перезапис файлів і посилань)
for who in $ROLES; do
    run $who "$W/arch/gnu.tar.gz" "$W/x_${who}_gnu.tar.gz" > "$W/again_$who"
    tree "$W/x_${who}_gnu.tar.gz" > "$W/tree_again_$who"
    check "повторне розпакування $who" "$W/reftree_gnu.tar.gz" "$W/tree_again_$who"
done
# права: bin/java виконуваний, private.txt - ні
for who in $ROLES; do
    d="$W/x_${who}_gnu.tar.gz"
    if [ -x "$d/bin/java" ] && [ "$(stat -c %a "$d/bin/java")" = 755 ] && [ "$(stat -c %a "$d/a/private.txt")" = 644 ] && [ "$(stat -c %a "$d/a/b")" = 755 ]; then ok "права $who: java 755, private 644, теки 755"; else bad "права $who: $(stat -c %a "$d/bin/java" "$d/a/private.txt" "$d/a/b" | tr '\n' ' ')"; fi
done

echo "== 2. Зловмисні й зіпсовані архіви"
VICTIM="$W/victim_outside"
mkdir -p "$W/evil"
python3 -I "$HERE/tar_gen.py" "$W/evil" "$VICTIM" || { echo "tar_gen.py не вдався"; exit 1; }
while IFS=$'\t' read -r a kw lim flag; do
    rm -rf "$W/box" && mkdir -p "$W/box"
    first=; good=1
    for who in $ROLES; do
        rm -rf "$W/box/dest_$who"
        run $who "$W/evil/$a" "$W/box/dest_$who" $([ "$lim" != 0 ] && echo "$lim") > "$W/bo_${who}"
        # ent: лише рядок entries (extract за такого архіву впирається в обмеження ОС на довжину імені)
        if [ "$flag" = ent ]; then grep '^entries' "$W/bo_${who}" > "$W/bo_${who}.t"; mv "$W/bo_${who}.t" "$W/bo_${who}"; pfx=entries; cls=tarEntries; else pfx=extract; cls=tarExtract; fi
        # nocs: C#-nx (справжній) може не відхилити - тоді його вивід не перевіряємо й не порівнюємо
        if [ "$flag" = nocs ] && [ "$who" = cs ] && nx_have_cs; then continue; fi
        if ! grep -q "^$pfx ПОМИЛКА: .*$cls: .*$kw" "$W/bo_${who}"; then bad "$a: $who не відхилив з '$kw': $(grep "^$pfx" "$W/bo_${who}" | head -c 200)"; good=0; fi
        if [ "$flag" = any ]; then continue; fi
        if [ -z "$first" ]; then first=$who; else
            if ! cmp -s "$W/bo_$first" "$W/bo_$who"; then bad "$a: вивід $who != $first"; diff "$W/bo_$first" "$W/bo_$who" | head -6; good=0; fi
        fi
    done
    # поза текою призначення нічого не з'явилось
    extra="$(cd "$W/box" && ls -A | grep -v '^dest_' )"
    if [ -n "$extra" ] || [ -e "$VICTIM" ] || [ -e "$W/evil.txt" ] || [ -e "$W/evil_abs.txt" ] || [ -e "/evil_abs.txt" ]; then
        bad "$a: щось з'явилось поза текою призначення ($extra)"; good=0
    fi
    [ $good = 1 ] && ok "$a"
done < "$W/evil/cases.txt"
# архіви, які мають бути прийняті (чистий EOF на межі запису, кілька gzip-членів, hard t -> t, швидкість)
while IFS=$'\t' read -r a ents ext; do
    first=; good=1
    for who in $ROLES; do
        rm -rf "$W/box" && mkdir -p "$W/box"
        run $who "$W/evil/$a" "$W/box/dest" > "$W/ok_$who"
        if { [ "$ents" != "*" ] && [ "$(grep '^entries' "$W/ok_$who")" != "$ents" ]; } || [ "$(grep '^extract' "$W/ok_$who")" != "$ext" ]; then bad "$a: $who: $(head -c 300 "$W/ok_$who")"; good=0; fi
        if [ -z "$first" ]; then first=$who; else cmp -s "$W/ok_$first" "$W/ok_$who" || { bad "$a: вивід $who != $first"; good=0; }; fi
    done
    [ $good = 1 ] && ok "прийнято: $a"
done < "$W/evil/ok.txt"
for who in $ROLES; do
    rm -rf "$W/box" && mkdir -p "$W/box"; run $who "$W/evil/hard_same.tar" "$W/box/dest" >/dev/null
    if [ "$(cat "$W/box/dest/t")" = hello ]; then ok "hard t -> t не обнуляє файл ($who)"; else bad "hard t -> t: вміст '$(cat "$W/box/dest/t")' ($who)"; fi
done
# наявне в destDir жорстке посилання на чужий файл не перезаписує чужий файл; файл 0444 і запущений-подібний замінюються
for who in $ROLES; do
    rm -rf "$W/box" && mkdir -p "$W/box/dest"
    printf KEEP > "$W/box/foreign"; ln "$W/box/foreign" "$W/box/dest/f"
    printf OLD > "$W/box/dest/g"; chmod 444 "$W/box/dest/g"
    printf '#!/bin/sh\n' > "$W/box/dest/x.sh"; chmod 755 "$W/box/dest/x.sh"
    run $who "$W/evil/over.tar" "$W/box/dest" > "$W/over_$who"
    if [ "$(cat "$W/box/foreign")" = KEEP ] && [ "$(cat "$W/box/dest/f")" = new_f ] && [ "$(cat "$W/box/dest/g")" = new_g ] && [ "$(cat "$W/box/dest/x.sh")" = new_x ]; then ok "перезапис: чужий hardlink, 0444, виконуваний ($who)"; else bad "перезапис ($who): foreign=$(cat "$W/box/foreign") f=$(cat "$W/box/dest/f") g=$(cat "$W/box/dest/g") $(head -c 200 "$W/over_$who")"; fi
done
# наявне посилання назовні в теці призначення: файл крізь нього - відхилити, ціль не чіпати
for who in $ROLES; do
    rm -rf "$W/box" "$W/outside_t" && mkdir -p "$W/box/dest" "$W/outside_t" && ln -s "$W/outside_t" "$W/box/dest/a"
    run $who "$W/evil/pre.tar" "$W/box/dest" > "$W/bo_pre_$who"
    if grep -q "^extract ПОМИЛКА: .*tarExtract: .*проходить крізь" "$W/bo_pre_$who" && [ -z "$(ls -A "$W/outside_t")" ]; then ok "наявне посилання назовні в destDir ($who)"; else bad "наявне посилання назовні в destDir ($who): $(cat "$W/bo_pre_$who" | head -3) / $(ls -A "$W/outside_t")"; fi
done

if [ -n "${TAR_BIG:-}" ]; then
    echo "== 3. Великий синтетичний tar.gz"
    python3 -I - "$W/big.tar.gz" <<'PY'
import sys, random, tarfile, gzip, os
r = random.Random(1)
words = [b"func", b"var", b"return", b"if", b"while", b"nyx", b"class", b"import", b"0x1f", b"\n"]
with tarfile.open(sys.argv[1], "w:gz", format=tarfile.GNU_FORMAT, compresslevel=3) as t:
    import io
    for i in range(400):
        if i % 2:
            data = os.urandom(256 * 1024)
        else:
            data = b" ".join(r.choice(words) for _ in range(40000))[:256 * 1024]
        ti = tarfile.TarInfo("jre/lib/part%03d.%s" % (i, "bin" if i % 2 else "txt"))
        ti.size = len(data); ti.mode = 0o755 if i % 50 == 0 else 0o644
        t.addfile(ti, io.BytesIO(data))
PY
    ls -l "$W/big.tar.gz" | awk '{print "  архів: " $5 " байтів"}'
    for who in $ROLES; do
        rm -rf "$W/bigx_$who"
        case $who in
            cs) if nx_have_cs; then cmd="$NX $HERE/tar_read.nx"; else cmd="$NEXT $HERE/tar_read.nx"; fi ;;
            nn) cmd="$NEXT $HERE/tar_read.nx" ;;
            sy) cmd="$W/sy_tar_read" ;;
        esac
        (cd "$W" && /usr/bin/time -f "  $who: %e с, пік пам'яті %M КБ" $cmd "$W/big.tar.gz" "$W/bigx_$who" | tail -1)
        du -sb "$W/bigx_$who" | awk '{print "  розпаковано: " $1 " байтів"}'
    done
    rm -rf "$W/refbig" && mkdir "$W/refbig" && tar -xf "$W/big.tar.gz" -C "$W/refbig"
    for who in $ROLES; do
        if diff -r "$W/refbig" "$W/bigx_$who" >/dev/null; then ok "великий архів: $who = tar xf"; else bad "великий архів: $who != tar xf"; fi
    done
fi

echo "Успішно: $pass | Провалено: $fail"
[ $fail = 0 ]
