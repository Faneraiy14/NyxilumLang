#!/bin/bash
# Однакові програми на nx, Python і JavaScript: найкращий із REPEAT запусків, мілісекунди (разом зі стартом).
# Відповіді звіряються. nx-0 - без машинного коду (NX_FAST=0).
#   NX=шлях/nx bash tests/bench/speed/run.sh
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
NX="${NX:-nx}"; REPEAT="${REPEAT:-5}"; W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
export NX_NO_CACHE=1
best() {
    local b="" t s
    for ((k = 0; k < REPEAT; k++)); do
        s=$(date +%s%N); "$@" > "$W/out" 2>&1; t=$((($(date +%s%N) - s) / 1000000))
        if [ -z "$b" ] || [ "$t" -lt "$b" ]; then b=$t; fi
    done
    if [ ! -f "$W/ref" ]; then cp "$W/out" "$W/ref"; elif ! cmp -s "$W/out" "$W/ref"; then b="РІЗНЕ"; fi
    printf "%s" "$b"
}
echo "$(grep -m1 'model name' /proc/cpuinfo | sed 's/.*: //'); $("$NX" --version | head -1); $(python3 --version); node $(node --version 2>/dev/null)"
echo "програма nx-0 nx python node"
for f in *.nx; do
    n="${f%.nx}"; rm -f "$W/ref"
    z=$(NX_FAST=0 best "$NX" "$f"); [ -f "$W/ref" ] || cp "$W/out" "$W/ref"
    echo "$n $z $(best "$NX" "$f") $(best python3 "$n.py") $(command -v node > /dev/null && best node "$n.js")"
done
