#!/bin/bash
# Диференційне тестування (SELFHOST_ROADMAP Q3): випадкові програми з
# gen_program.py виконуються кількома шляхами, і вивід та код виходу мають
# збігатися побайтово:
#   nyxvm з .nxb (nxc --bytecode) | nyxvm з .nx (вшитий компілятор E8) |
#   nyxvm-nx з тим самим .nxb | nx-next з .nx (якщо є) | C#-VM з .nx і з .nxb (якщо є C#-nx)
#   bash tests/fuzz/run_diff.sh [кількість, типово 200] [перше зерно, типово 1]
# Потрібен NYXVM (зібраний nyxvm). H8: .NET не потрібен - .nxb і nyxvm-nx робить nxc
# (tests/common.sh). Необов'язково: NYXVM_NX (готова nyxvm-nx, інакше збирається; NYXVM_NX=- -
# без неї), NX_NEXT (типово nxhost/build/nx-next, якщо є), NX_EXE (C#-nx; NX_NO_CS=1 - без нього).
# Розбіжність - код 1, файли лишаються в робочій теці (FUZZ_WORK або mktemp).
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
. "$ROOT/tests/common.sh"
N="${1:-200}"; FIRST="${2:-1}"
VM="${NYXVM:?вкажіть NYXVM=шлях до nyxvm}"
W="${FUZZ_WORK:-$(mktemp -d)}"; mkdir -p "$W"
PY=python3; command -v python3 >/dev/null || PY=python
export NX_NO_CACHE=1 NX_HEADLESS=1
nx_need_nxc || exit 1
VMNX="${NYXVM_NX:-}"
if [ -z "$VMNX" ]; then
    VMNX="$W/nyxvm-nx"
    (cd "$ROOT" && nxc_elf nyxvm-nx/nyxvm.nx "$VMNX" >/dev/null) || { echo "nyxvm-nx не зібралась (nxc)"; exit 1; }
fi
[ "$VMNX" = - ] && VMNX=""
NEXT="${NX_NEXT:-$ROOT/nxhost/build/nx-next}"; [ -x "$NEXT" ] || NEXT=""
paths="nyxvm.nxb nyxvm.nx${VMNX:+ nyxvm-nx.nxb}${NEXT:+ nx-next.nx}$(nx_have_cs && echo ' C#.nx C#.nxb')"
echo "шляхи: $paths"

same=0; bad=0; slow=0
for ((s = FIRST; s < FIRST + N; s++)); do
    p="$W/p$s.nx"; b="$W/p$s.nxb"
    $PY "$ROOT/tests/fuzz/gen_program.py" "$s" > "$p"
    nxb "$p" "$b" > /dev/null 2>&1
    timeout 30 "$VM" "$b" > "$W/a$s.txt" 2>&1; ra=$?
    if [ $ra = 124 ]; then slow=$((slow + 1)); rm -f "$p" "$b" "$W/a$s.txt"; continue; fi   # задовга програма - вада генератора, не VM
    codes="nyxvm.nxb=$ra"; ok=1
    run() {   # run мітка файл-виводу команда...
        local m="$1" o="$2"; shift 2
        timeout 60 "$@" > "$o" 2>&1; local r=$?
        codes="$codes $m=$r"
        { [ $r = $ra ] && cmp -s "$W/a$s.txt" "$o"; } || ok=0
    }
    run nyxvm.nx "$W/b$s.txt" "$VM" "$p"
    [ -n "$VMNX" ] && run nyxvm-nx.nxb "$W/c$s.txt" "$VMNX" "$b"
    [ -n "$NEXT" ] && run nx-next.nx "$W/d$s.txt" "$NEXT" "$p"
    if nx_have_cs; then
        run C#.nx "$W/e$s.txt" "$NX" "$p"
        run C#.nxb "$W/f$s.txt" "$NX" "$b"
    fi
    if [ $ok = 1 ]; then
        same=$((same + 1)); rm -f "$p" "$b" "$W/"[abcdef]$s.txt
    else
        bad=$((bad + 1))
        echo "РІЗНЕ: зерно $s (коди $codes), $p"
    fi
done
echo "однаково: $same, різне: $bad, задовгі: $slow (тека $W)"
[ $bad = 0 ]
