#!/bin/bash
# Перехресна перевірка sys/json (системний режим, lib/sys/json.nx) проти toJson/fromJson динамічної
# мови: тисячі текстів JSON (ручні крайні випадки, випадкові правильні й зіпсовані - json_cross.py),
# розбір + запис нашим модулем = розбір + запис у C#-VM. Неправильний JSON наш розбір мусить
# відхилити (C# поблажливіший - лише рахуємо). Запуск: bash tests/systems/json_cross.sh [seed...]
# (NX=... - інший nx; без аргументів - seed 1 2 3)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
NX="${NX:-nx}"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
"$NX" compile-native json_cross.nx -o "$W/drv" --target linux-x64 >/dev/null || { echo "❌ json_cross.nx не скомпілювався"; exit 1; }
rc=0
for seed in ${@:-1 2 3}; do
    python3 json_cross.py gen "$W/cases.txt" "$W/kinds.txt" "$seed" || { echo "❌ seed $seed: генератор упав"; rc=1; continue; }
    "$W/drv" "$W/cases.txt" > "$W/ours.txt" || { echo "❌ seed $seed: наш розбір упав"; rc=1; continue; }
    "$NX" json_cross_cs.nx "$W/cases.txt" > "$W/cs.txt" || { echo "❌ seed $seed: C# упав"; rc=1; continue; }
    if r=$(python3 json_cross.py cmp "$W/kinds.txt" "$W/ours.txt" "$W/cs.txt"); then echo "✅ JSON = C#, seed $seed: $r"
    else echo "❌ JSON != C#, seed $seed:"; printf '%s\n' "$r" | sed 's/^/    /'; rc=1; fi
done
exit $rc
