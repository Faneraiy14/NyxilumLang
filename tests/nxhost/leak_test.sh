#!/bin/bash
# leak_test.sh - регресія витоків пам'яті в обгортках господаря нативного nx (nxhost-nx/*.nx):
# довгий скрипт викликає функції господаря тисячі разів - RSS не повинен рости. Для кожної групи
# (os, oslist=osProcessList, fs, time, crypto, zip, regex, db, proc, conc=spawn/канали, surface; пам'ять самої VM:
# grow - рядки довшають, keep - дещо з них лишається, vms - кілька VM водночас) скрипт leak_test.nx крутить
# виклики N разів у прогріві, збирає сміття VM (gc_collect), знімає VmRSS і крутить ще N разів;
# приріст > порога - провал. Купа VM спершу накачується до сталого рівня (pump), тож сміття самої
# VM витік не імітує; решта приросту - пам'ять господаря (alloc без free).
# Запуск: NX_NEXT_NX=/tmp/lk-out/nx bash tests/nxhost/leak_test.sh [група ...]
# Без груп - усі, ~40 с. Пороги - у КБ (запас на кроки зростання купи VM).
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
NB="${NX_NEXT_NX:?NX_NEXT_NX}"
export NX_NO_CACHE=1 NX_HEADLESS=1 TZ=UTC
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
echo hello > "$W/f.txt"
mkdir -p "$W/zsrc/a"; echo xx > "$W/zsrc/a/x.txt"
cat > "$W/mkzip.nx" <<'NXEOF'
func main() { var a = scriptArgs(); zipCreate(a[0], a[1]) }
main()
NXEOF
"$NB" "$W/mkzip.nx" "$W/t.zip" "$W/zsrc" || { echo "не вдалося створити тестовий zip"; exit 1; }
# група:ітерації:поріг(КБ)
GROUPS_ALL="os:8000:5120 oslist:25:1500 fs:6000:5120 time:8000:5120 crypto:20000:5120 zip:8000:2560 regex:20000:5120 db:3000:5120 proc:400:1500 conc:1000:2560 surface:3000:5120 grow:25:10240 keep:25:30720 vms:6:15360"
want="$*"
fail=0
for spec in $GROUPS_ALL; do
    IFS=: read -r g n lim <<< "$spec"
    if [ -n "$want" ] && [[ " $want " != *" $g "* ]]; then continue; fi
    out="$("$NB" "$HERE/leak_test.nx" "$g" "$W" "$n" 2>&1 | tail -1)"
    read -r tag r0 r1 <<< "$out"
    if [ "$tag" != RSS ] || [ -z "$r1" ]; then
        fail=$((fail+1)); echo "  ПРОВАЛ $g: скрипт не дав результату: $out"; continue
    fi
    d=$((r1 - r0))
    if [ "$d" -gt "$lim" ]; then
        fail=$((fail+1)); echo "  ПРОВАЛ $g: RSS $r0 -> $r1 КБ (+$d КБ за $n ітерацій, поріг $lim)"
    else
        echo "  OK    $g: RSS $r0 -> $r1 КБ (+$d КБ за $n ітерацій, поріг $lim)"
    fi
done
[ "$fail" = 0 ] && echo "витоків немає" || echo "ПРОВАЛІВ: $fail"
exit $((fail > 0))
