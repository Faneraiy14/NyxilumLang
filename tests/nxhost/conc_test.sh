#!/bin/bash
# ============================================================
# conc_test.sh - паралельність господаря (spawn, workerJoin, newChannel, channelSend, channelReceive):
# nx на Nyx (nxhost-nx/hostconc.nx) проти еталона на C (nxhost/concurrency.c). Вивід і код виходу
# збігаються побайтово:
#   1. conc_test.nx - значення різних типів, помилки воркера, тайм-аути, хибні аргументи, канали
#      (буфер 1500, багато продюсерів/споживачів, вкладений spawn);
#   2. exit() у воркері (процес завершується з кодом воркера), необроблена помилка, забутий воркер;
#   3. стрес conc_stress.nx: 200 воркерів одночасно, кожен викликає regex/zip/crypto/time/fs
#      (спільні таблиці lib/sys під замками) - за поясів UTC, Europe/Kyiv, America/New_York,
#      кілька прогонів nx (гонки), і з NX_GC_STRESS=1 (частина воркерів);
#   4. перевірка, що забутий воркер не тримає процес.
# Витоки (RSS після 2000 spawn+join) - leak_test.sh conc.
#
# Запуск:  NX_NEXT_C=/шлях/до/nx-next NX_NEXT_NX=/шлях/до/nx bash tests/nxhost/conc_test.sh
# ============================================================
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
C="${NX_NEXT_C:-$ROOT/nxhost/build/nx-next}"
N="${NX_NEXT_NX:?NX_NEXT_NX - nx на Nyx}"
# Етап 4: без C nx його вивід - золото tests/golden/cref/conc
CREF_TEST=conc; . "$ROOT/tests/nxhost/cref.sh"
[ -x "$N" ] || { echo "Не знайдено: $N"; exit 1; }
export NX_NO_CACHE=1 NX_HEADLESS=1
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
pass=0; fail=0
ok()  { pass=$((pass+1)); echo "  OK    $1"; }
bad() { fail=$((fail+1)); echo "  ПРОВАЛ $1"; }

# cmp_run <назва> <файл.nx> [аргументи...]: C і nx в одній теці, вивід+код однакові
cmp_run() {
    local name="$1" f="$2"; shift 2
    if have_c; then (cd "$W" && timeout 120 "$C" "$f" "$@" >"$W/c.out" 2>&1; echo "[код $?]" >>"$W/c.out"); fi
    cref "run-${f%.nx}" "$W/c.out"
    (cd "$W" && timeout 120 "$N" "$f" "$@" >"$W/n.out" 2>&1; echo "[код $?]" >>"$W/n.out")
    if cmp -s "$W/c.out" "$W/n.out"; then ok "$name ($(wc -l <"$W/c.out") рядків, $(tail -1 "$W/c.out"))"
    else bad "$name"; diff "$W/c.out" "$W/n.out" | head -8 | sed 's/^/        /'; fi
}

cp "$HERE/conc_test.nx" "$W/conc_test.nx"
cp "$HERE/conc_stress.nx" "$W/conc_stress.nx"

echo "-- основний сценарій"
cmp_run "conc_test.nx" conc_test.nx
grep -q "^кінець$" "$W/n.out" || bad "conc_test.nx: нема кінцевого рядка"
grep -q "помилка двічі" "$W/n.out" || bad "conc_test.nx: нема очікуваного рядка"

echo "-- exit у воркері, помилки, забутий воркер"
cat > "$W/e1.nx" <<'NXEOF'
func w() {
    print("воркер: перед exit")
    exit(7)
}
func main() {
    print("main: перед spawn")
    var h = spawn(w)
    workerJoin(h, 5000)
    print("main: сюди не дійдемо")
}
main()
NXEOF
cmp_run "exit(7) у воркері" e1.nx
cat > "$W/e2.nx" <<'NXEOF'
func w() {
    exit(0)
}
func main() {
    print("a")
    var h = spawn(w)
    sleep(3000)
    print("b - сюди не дійдемо")
}
main()
NXEOF
cmp_run "exit(0) у воркері, main спить" e2.nx
cat > "$W/e3.nx" <<'NXEOF'
func inner() {
    print("внутрішній exit")
    exit(3)
}
func outer() {
    var h = spawn(inner)
    workerJoin(h, 5000)
    return "не дійдемо"
}
func main() {
    print(workerJoin(spawn(outer), 8000))
}
main()
NXEOF
cmp_run "exit у вкладеному воркері" e3.nx
cat > "$W/e4.nx" <<'NXEOF'
func w() {
    throw "необроблена"
}
func main() {
    print("до")
    print(workerJoin(spawn(w)))
    print("після")
}
main()
NXEOF
cmp_run "необроблена помилка воркера -> Runtime Error, код 1" e4.nx
cat > "$W/e5.nx" <<'NXEOF'
func w() {
    var x = 0
    while x < 3 {
        print("тік " + toString(x))
        x = x + 1
    }
    return x
}
func main() {
    print(workerJoin(spawn(w)))
    print(workerJoin(spawn(w)))
    var ch = newChannel()
    channelSend(ch, "до exit")
    print(channelReceive(ch, 100))
    exit(5)
}
main()
NXEOF
cmp_run "exit(5) у main після воркерів" e5.nx
cat > "$W/e6.nx" <<'NXEOF'
func slow() {
    sleep(60000)
}
func main() {
    spawn(slow)
    spawn(slow)
    print("main завершився")
}
main()
NXEOF
t0=$(date +%s%N)
cmp_run "забутий воркер (sleep 60 с) не тримає процес" e6.nx
dt=$(( ($(date +%s%N) - t0) / 1000000 ))
[ "$dt" -lt 15000 ] && ok "обидва завершились за $dt мс" || bad "забутий воркер тримає процес ($dt мс)"

echo "-- стрес: 200 воркерів одночасно (regex, zip, crypto, time, fs)"
for tz in UTC Europe/Kyiv America/New_York; do
    rm -rf "$W/dc" "$W/dn"; mkdir -p "$W/dc" "$W/dn"
    if have_c; then (cd "$W" && TZ=$tz timeout 300 "$C" conc_stress.nx "$W/dc" 200 >"$W/sc.out" 2>&1; echo "[код $?]" >>"$W/sc.out"); fi
    cref "stress-${tz//\//_}" "$W/sc.out"
    good=1
    for run in 1 2 3; do
        rm -rf "$W/dn"; mkdir -p "$W/dn"
        (cd "$W" && TZ=$tz timeout 300 "$N" conc_stress.nx "$W/dn" 200 >"$W/sn.out" 2>&1; echo "[код $?]" >>"$W/sn.out")
        cmp -s "$W/sc.out" "$W/sn.out" || { good=0; diff "$W/sc.out" "$W/sn.out" | head -4 | sed 's/^/        /'; }
    done
    if [ $good = 1 ] && tail -2 "$W/sn.out" | head -1 | grep -q "^готово 200$"; then ok "стрес 200 воркерів, TZ=$tz: 3 прогони nx = C ($(wc -l <"$W/sc.out") рядків)"
    else bad "стрес 200 воркерів, TZ=$tz"; fi
done
echo "-- стрес під NX_GC_STRESS=1 (30 воркерів) і зі спільним каталогом"
rm -rf "$W/dc" "$W/dn"; mkdir -p "$W/dc" "$W/dn"
if have_c; then (cd "$W" && NX_GC_STRESS=1 TZ=Europe/Kyiv timeout 300 "$C" conc_stress.nx "$W/dc" 30 >"$W/sc.out" 2>&1; echo "[код $?]" >>"$W/sc.out"); fi
cref stress-gc "$W/sc.out"
(cd "$W" && NX_GC_STRESS=1 TZ=Europe/Kyiv timeout 300 "$N" conc_stress.nx "$W/dn" 30 >"$W/sn.out" 2>&1; echo "[код $?]" >>"$W/sn.out")
if cmp -s "$W/sc.out" "$W/sn.out" && grep -q "^готово 30$" "$W/sn.out"; then ok "GC-стрес, 30 воркерів: nx = C"
else bad "GC-стрес, 30 воркерів"; diff "$W/sc.out" "$W/sn.out" | head -4 | sed 's/^/        /'; fi
cat > "$W/g1.nx" <<'NXEOF'
func w(i) {
    var a = []
    var k = 0
    while k < 50 {
        append(a, [k, toString(i)])
        k = k + 1
    }
    return len(a) + i
}
func main() {
    var ws = []
    var i = 0
    while i < 40 {
        append(ws, spawn(w, i))
        i = i + 1
    }
    var s = 0
    for h in ws {
        s = s + workerJoin(h)
    }
    var ch = newChannel()
    i = 0
    while i < 200 {
        channelSend(ch, [i, "x" + toString(i)])
        i = i + 1
    }
    var t = 0
    while true {
        var v = channelReceive(ch, 0)
        if v == null {
            break
        }
        t = t + v[0]
    }
    print(s)
    print(t)
}
main()
NXEOF
if have_c; then (cd "$W" && NX_GC_STRESS=1 timeout 120 "$C" g1.nx >"$W/c.out" 2>&1; echo "[код $?]" >>"$W/c.out"); fi
cref gc-g1 "$W/c.out"
(cd "$W" && NX_GC_STRESS=1 timeout 120 "$N" g1.nx >"$W/n.out" 2>&1; echo "[код $?]" >>"$W/n.out")
cmp -s "$W/c.out" "$W/n.out" && ok "GC-стрес: воркери й канал ($(tr '\n' ' ' <"$W/n.out"))" || bad "GC-стрес: воркери й канал"

echo "Разом: OK $pass, провалів $fail"
[ "$fail" = 0 ] && echo "паралельність: усе збігається" || echo "ПРОВАЛІВ: $fail"
exit $((fail > 0))
