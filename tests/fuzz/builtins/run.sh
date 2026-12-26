#!/bin/bash
# tests/fuzz/builtins/run.sh NX [СІМЕЙ] [ПЕРША] [ВИКЛИКІВ] - gen.py складає програму з викликів вбудованих функцій з дивними
# аргументами; падіння nx, зависання чи незавершена програма - провал, друкується винний виклик. Повторити: run.sh NX 1 СІМ'Я
# FENCE=1 - спершу зібрати nx із прелюдією-«огорожею» (tests/fuzz/sys/mkfence.py): вихід за блок пам'яті хоч на байт - падіння
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"; ROOT="$(cd "$HERE/../../.." && pwd)"
NX="$(realpath "${1:?шлях до nx}")"; N="${2:-20}"; S="${3:-1}"; C="${4:-600}"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
ulimit -c 0
if [ -n "${FENCE:-}" ]; then
    . "$ROOT/tests/common.sh"
    nx_need_nxc || exit 1
    python3 "$ROOT/tests/fuzz/sys/mkfence.py" "$PRELUDE" "$W/pre.nx" || exit 1
    "$NXC" "$ROOT/nxhost-nx/main.nx" -o "$W/nx" --elf -O --prelude "$W/pre.nx" --lib "$ROOT/lib" || exit 1
    NX="$W/nx"
fi
cd "$W" || exit 1
bad=0
for ((k = S; k < S + N; k++)); do
    python3 "$HERE/gen.py" "$k" "$C" > p.nx || exit 1
    echo -1 > mark
    NX_HEADLESS=1 NX_NO_CACHE=1 timeout "${NX_TIMEOUT:-60}" "$NX" p.nx > out 2>&1; code=$?
    m="$(cat mark)"
    if [ $code != 0 ] || [ "$m" != $((C - 1)) ]; then
        bad=$((bad + 1))
        echo "ПРОВАЛ сім'я $k, код $code, виклик $m: $(grep -A2 "mark($m)\$" p.nx | tail -1 | cut -c1-200) | $(tail -c 200 out | tr '\n' ' ')"
    fi
done
echo "фазинг вбудованих функцій: програм $N по $C викликів, провалів $bad"
[ $bad = 0 ]
