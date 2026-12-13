#!/bin/bash
# Структурний диференційний фазинг корутин (аудит 13.12.2026): coro_gen.py -> .nxb, кожен - у nyxvm-nx
# і в C nyxvm з ASan/UBSan (NX_GC_STRESS=2 - збирач на кожному кроці, ловить оживлення знятих слотів).
# Провал: помилка ASan/UBSan, падіння nyxvm-nx (сигнал) або різний вивід. Знайдене - у tests/fuzz/regress/vm-*.nxb.
#   NYXVM_NX=/tmp/nyxvm-nx [CVM=зібрана-C-nyxvm-з-ASan] bash tests/fuzz/coro_fuzz.sh [КІЛЬКІСТЬ=300] [ПОЧАТОК=1]
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
N=${1:-300}; S=${2:-1}
NX="${NYXVM_NX:?NYXVM_NX=шлях до nyxvm-nx}"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
ulimit -c 0
# CVM - уже зібрана C nyxvm з ASan (у CI linux її збирають до того, як C сховано); інакше - зібрати тут
if [ -n "${CVM:-}" ]; then cp "$CVM" "$W/cvm"
else "${CC:-cc}" -std=c11 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -o "$W/cvm" "$ROOT"/nyxvm/src/*.c "$ROOT"/nyxvm/tools/nyxvm_main.c -lm || { echo "❌ C nyxvm з ASan не зібралась"; exit 1; }; fi
mkdir -p "$W/fz"; python3 "$ROOT/tests/fuzz/coro_gen.py" "$S" $((S + N)) "$W/fz" || exit 1
export NX_GC_STRESS=2
bad=0; tmo=0
for ((i = S; i < S + N; i++)); do
    f="$W/fz/$i.nxb"
    oc=$(timeout 5 "$W/cvm" "$f" 2>&1 </dev/null | head -c 20000; echo "[код ${PIPESTATUS[0]}]")
    on=$(timeout 5 "$NX" "$f" 2>&1 </dev/null | head -c 20000; echo "[код ${PIPESTATUS[0]}]")
    rc=${oc##*\[код }; rc=${rc%\]}; rn=${on##*\[код }; rn=${rn%\]}
    if [[ "$oc" == *Sanitizer* || "$oc" == *"runtime error"* ]]; then echo "❌ $i: ASan/UBSan у C nyxvm"; printf '%s\n' "$oc" | grep -m3 "ERROR\|runtime error\|#[0-3] "; bad=$((bad + 1))
    elif [ "$rn" -gt 128 ] && [ "$rn" != 124 ] && [ "$rn" != 141 ]; then echo "❌ $i: nyxvm-nx упала (код $rn)"; bad=$((bad + 1))
    elif [ "$rc" = 124 ] || [ "$rn" = 124 ]; then tmo=$((tmo + 1))
    elif [ "$oc" != "$on" ]; then echo "❌ $i: вивід різний"; diff <(echo "$oc") <(echo "$on") | head -4; bad=$((bad + 1)); fi
done
if [ $bad = 0 ]; then echo "✅ coro_fuzz: $N .nxb (зерна $S..$((S + N - 1)), тайм-аутів $tmo) - nyxvm-nx = C+ASan"
else echo "❌ coro_fuzz: $bad з $N"; exit 1; fi
