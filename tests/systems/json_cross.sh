#!/bin/bash
# Перехресна перевірка sys/json (системний режим, lib/sys/json.nx) проти toJson/fromJson динамічної
# мови: тисячі текстів JSON (ручні крайні випадки, випадкові правильні й зіпсовані - json_cross.py),
# розбір + запис нашим модулем = розбір + запис у C#-VM. Неправильний JSON наш розбір мусить
# відхилити (C# поблажливіший - лише рахуємо). Запуск: bash tests/systems/json_cross.sh [seed...]
# (без аргументів - seed 1 2 3). H8: драйвер збирає nxc (tests/common.sh); вивід C# - наживо, якщо
# C#-nx є (NX=...), інакше золото tests/golden/json_cross/ (для типових зерен).
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"; . "$ROOT/tests/common.sh"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
nxc_elf json_cross.nx "$W/drv" >/dev/null || { echo "❌ json_cross.nx не скомпілювався"; exit 1; }
rc=0
for seed in ${@:-1 2 3}; do
    python3 json_cross.py gen "$W/cases.txt" "$W/kinds.txt" "$seed" || { echo "❌ seed $seed: генератор упав"; rc=1; continue; }
    "$W/drv" "$W/cases.txt" > "$W/ours.txt" || { echo "❌ seed $seed: наш розбір упав"; rc=1; continue; }
    # вивід C# - хешами рядків (json_cross.py hash): так і наживо, і в золоті
    golden_gz "json_cross/seed_$seed" "$W/cs.txt" bash -c 'set -o pipefail; "$1" json_cross_cs.nx "$2" | python3 json_cross.py hash' _ "$NX" "$W/cases.txt" ||
        { echo "❌ seed $seed: C# упав (або нема золота)"; rc=1; continue; }
    if r=$(python3 json_cross.py cmp "$W/kinds.txt" "$W/ours.txt" "$W/cs.txt"); then echo "✅ JSON = C#, seed $seed: $r"
    else echo "❌ JSON != C#, seed $seed:"; printf '%s\n' "$r" | sed 's/^/    /'; rc=1; fi
done
exit $rc
