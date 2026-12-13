#!/bin/bash
# app_bundle_check.sh - режим програми нового nx (nxhost-nx/main.nx, nhAppBundle): копія nx під іменем «myapp» з
# myapp.nxb поруч запускає байткод з усіма аргументами, scriptDir - тека програми; без .nxb чи з файлом без підпису
# NXB перейменований nx працює як звичайний nx; сам «nx» поруч з nx.nxb не підхоплює його.
# Запуск: NX_NEXT_NX=/шлях/nx bash tests/nxhost/app_bundle_check.sh
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
NB="${NX_NEXT_NX:?NX_NEXT_NX}"
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
fail=0
ok() { if [ "$2" = "$3" ]; then echo "  OK $1"; else echo "  ПРОВАЛ $1: «$2», чекали «$3»"; fail=1; fi; }
mkdir -p "$W/app dir"
"$NB" build --bytecode "$HERE/app_bundle.nx" -o "$W/app dir/myapp.nxb" >/dev/null || { echo "app_bundle: не зібрався байткод"; exit 1; }
cp "$NB" "$W/app dir/myapp"
out=$(cd / && "$W/app dir/myapp" один "два три" 2>&1)
ok "програма запускає свій .nxb з аргументами" "$out" "$(printf 'dir=%s\nargs=один,два три' "$W/app dir")"
cp "$NB" "$W/app dir/other"
ok "перейменований без .nxb - звичайний nx" "$("$W/app dir/other" --version 2>&1 | head -c 3)" "Nx "
printf 'not bytecode' > "$W/app dir/fake.nxb"
cp "$NB" "$W/app dir/fake"
ok "файл без підпису NXB не запускається" "$("$W/app dir/fake" --version 2>&1 | head -c 3)" "Nx "
cp "$NB" "$W/app dir/nx"
cp "$W/app dir/myapp.nxb" "$W/app dir/nx.nxb"
ok "сам nx не підхоплює nx.nxb" "$("$W/app dir/nx" --version 2>&1 | head -c 3)" "Nx "
if [ $fail = 0 ]; then echo "app_bundle: OK"; else echo "app_bundle: ПРОВАЛ"; exit 1; fi
