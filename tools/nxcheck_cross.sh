#!/usr/bin/env bash
# H8 крок 10: `nx check` і `nx ast` (C#) = tools/nxcheck.nx (зібраний nxc) - вивід і код виходу
# на всіх .nx репозиторію (+ неіснуючий файл).
#   tools/nxcheck_cross.sh [файли...]   (NXC=... - інший nxc; NX=... - C#-nx для живого еталону)
# Еталон C# - наживо, якщо C#-nx є, інакше золото tests/golden/nxcheck/ (NX_GOLDEN_WRITE=1 - перезаписати).
# JSON від `ast` у золоті - sha256 (файли великі). Відома хиба C#: на довгих ланцюжках else-if
# System.Text.Json падає «maximum allowed depth of 64» - там nxcheck має дати валідний JSON (код 0).
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
export NX_NO_CACHE=1
T=${TMPDIR:-/tmp}/nxcheck_cross.$$
mkdir -p "$T"
trap 'rm -rf "$T"' EXIT
# шляхи -> @T@; JSON-рядок -> sha256 (рядок помилки C# про глибину лишається як є)
filt() {
  sed "s#$T#@T@#g" | while IFS= read -r l; do
    case "$l" in
      '{"type":"Root"'*) printf 'json sha256 %s\n' "$(printf '%s\n' "$l" | sha256sum | cut -c1-32)" ;;
      *) printf '%s\n' "$l" ;;
    esac
  done
}
GOLDEN_FILTER=filt
"$NXC" tools/nxcheck.nx -o "$T/nxcheck" --elf >/dev/null || { echo "nxc не зібрав nxcheck"; exit 1; }
if [ $# -gt 0 ]; then printf '%s\n' "$@" > "$T/files"; else
  git -c core.quotePath=false ls-files '*.nx' | grep -v '^tests/systems/learn/' | while IFS= read -r nf; do grep -q '^// friendly-only: C# не знає' "$nf" || printf '%s\n' "$nf"; done > "$T/files"; echo "$T/немає.nx" >> "$T/files"
fi
ok=0; bad=0; depth=0
while IFS= read -r f; do
  for v in check ast; do
    m=""; [ $v = ast ] && m="--ast"
    golden "nxcheck/$v/${f#"$T/"}" bash -c 'timeout 60 "$1" "$2" "$3" 2>/dev/null' _ "$NX" "$v" "$f" > "$T/a"
    { timeout 60 "$T/nxcheck" $m "$f" 2>/dev/null; echo "[код $?]"; } > "$T/raw"
    filt < "$T/raw" > "$T/b"
    if cmp -s "$T/a" "$T/b"; then ok=$((ok+1))
    elif grep -q 'maximum allowed depth' "$T/a" && [ "$(tail -1 "$T/b")" = "[код 0]" ] &&
         head -n -1 "$T/raw" | python3 -c 'import json,sys; json.load(sys.stdin)' 2>/dev/null; then depth=$((depth+1))
    else bad=$((bad+1)); echo "РІЗНИЦЯ: $v $f ($(tail -1 "$T/a") / $(tail -1 "$T/b"))"; diff "$T/a" "$T/b" | head -4
    fi
  done
done < "$T/files"
echo "nxcheck: $ok однакових, $bad різних, $depth - хиба C# (глибина JSON 64), nxcheck дав валідний JSON"
[ $bad = 0 ]
