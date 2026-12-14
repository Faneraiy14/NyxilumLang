#!/bin/bash
# Кольорові емодзі (nxhost-nx/hostemoji.nx): фікстури CBDT+GSUB і COLR v0 (tests/nxhost/emoji/gen_fonts.py) + системний шрифт, якщо є.
#   NX_NEXT_NX=/tmp/hn/nx bash tests/nxhost/emoji_check.sh   (без вікна: NX_HEADLESS=1)
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
N="${NX_NEXT_NX:-/tmp/hn/nx}"
[ -x "$N" ] || { echo "нема $N"; exit 1; }
export NX_NO_CACHE=1 NX_HEADLESS=1 NX_PATH="$ROOT/lib"
cd "$ROOT/tests/nxhost" || exit 1
fail=0
for k in cbdt colr; do
    out=$("$N" --env "NX_EMOJI_FONT=$ROOT/tests/nxhost/emoji/emoji_$k.ttf" emoji_test.nx $k 2>&1)
    if [ "$out" = "OK: emoji $k" ]; then echo "✅ emoji $k"; else echo "❌ emoji $k: $out"; fail=1; fi
done
out=$("$N" emoji_test.nx system 2>&1)
case "$out" in
    "OK: emoji system") echo "✅ emoji system" ;;
    SKIP*) echo "➖ emoji system: $out" ;;
    *) echo "❌ emoji system: $out"; fail=1 ;;
esac
exit $fail
