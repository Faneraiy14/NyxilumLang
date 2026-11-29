#!/bin/bash
# Диференційне тестування (SELFHOST_ROADMAP Q3): випадкові програми з
# gen_program.py виконуються чотирма шляхами, і вивід та код виходу мають
# збігатися побайтово:
#   C#-VM з .nx | C#-VM з .nxb | nyxvm з тим самим .nxb | nyxvm з .nx (вшитий компілятор)
#   bash tests/fuzz/run_diff.sh [кількість, типово 200] [перше зерно, типово 1]
# Потрібні NX_EXE (C# nx) і NYXVM (зібраний nyxvm). Розбіжність - код 1,
# файли лишаються в робочій теці (FUZZ_WORK або mktemp).
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
N="${1:-200}"; FIRST="${2:-1}"
NX="${NX_EXE:-$ROOT/src/NyxilumLang/bin/Release/net10.0/Nx}"
VM="${NYXVM:?вкажіть NYXVM=шлях до nyxvm}"
W="${FUZZ_WORK:-$(mktemp -d)}"; mkdir -p "$W"
PY=python3; command -v python3 >/dev/null || PY=python
export NX_NO_CACHE=1
same=0; bad=0; slow=0
for ((s = FIRST; s < FIRST + N; s++)); do
    p="$W/p$s.nx"
    $PY "$ROOT/tests/fuzz/gen_program.py" "$s" > "$p"
    timeout 30 "$NX" "$p" > "$W/a$s.txt" 2>&1; ra=$?
    if [ $ra = 124 ]; then slow=$((slow + 1)); continue; fi   # задовга програма - вада генератора, не VM
    "$NX" build --bytecode "$p" -o "$W/p$s.nxb" > /dev/null 2>&1
    timeout 30 "$NX" "$W/p$s.nxb" > "$W/b$s.txt" 2>&1; rb=$?
    timeout 30 "$VM" "$W/p$s.nxb" > "$W/c$s.txt" 2>&1; rc=$?
    timeout 60 "$VM" "$p" > "$W/d$s.txt" 2>&1; rd=$?
    if [ "$ra$rb$rc$rd" = "$ra$ra$ra$ra" ] && cmp -s "$W/a$s.txt" "$W/b$s.txt" &&
       cmp -s "$W/a$s.txt" "$W/c$s.txt" && cmp -s "$W/a$s.txt" "$W/d$s.txt"; then
        same=$((same + 1)); rm -f "$p" "$W/p$s.nxb" "$W/"[abcd]$s.txt
    else
        bad=$((bad + 1))
        echo "РІЗНЕ: зерно $s (коди C#.nx=$ra C#.nxb=$rb nyxvm.nxb=$rc nyxvm.nx=$rd), $p"
    fi
done
echo "однаково: $same, різне: $bad, задовгі: $slow (тека $W)"
[ $bad = 0 ]
