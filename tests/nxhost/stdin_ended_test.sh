#!/bin/bash
# stdinEnded() в обох хостах (прохання сесії Обрію 12.12): readLine() дає "" і для порожнього рядка, і в кінці вводу.
#   NX_NEXT_C=.../nx-next NX_NEXT_NX=.../nx bash tests/nxhost/stdin_ended_test.sh  (без C - лише nx)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
want=$'0:[a] False\n1:[] False\n2:[b] False\nкінець після 3'
rc=0
for exe in ${NX_NEXT_C:-} ${NX_NEXT_NX:?NX_NEXT_NX: шлях до nx на мові}; do
    got=$(printf 'a\n\nb' | NX_NO_CACHE=1 "$exe" stdin_ended.nx 2>&1)
    if [ "$got" = "$want" ]; then echo "  OK    $exe"; else echo "  ПРОВАЛ $exe: $got"; rc=1; fi
    got=$(NX_NO_CACHE=1 "$exe" stdin_ended.nx </dev/null 2>&1)
    if [ "$got" = "кінець після 0" ]; then echo "  OK    $exe (порожній ввід)"; else echo "  ПРОВАЛ $exe (порожній ввід): $got"; rc=1; fi
done
[ $rc = 0 ] && echo "✅ stdinEnded: обидва хости" || echo "❌ stdinEnded"
exit $rc
