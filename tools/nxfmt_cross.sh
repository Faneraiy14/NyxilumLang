#!/usr/bin/env bash
# `nx format` (tools/nxfmt.nx): 1) tools/cases/fmt/NAME.nx -> NAME.expected; 2) кожен .nx репо форматується (або чесно
# «не розбирається»), і друге форматування нічого не міняє; 3) -w. Що токени лишились ті самі, перевіряє сам nxfmt.
# До 26.12.2026 еталоном був C# `nx format`, який не вмів ні коментарів, ні присвоєнь; звідси й назва скрипта.
#   tools/nxfmt_cross.sh [файли...]   (NXC=... - інший nxc; з файлами - лише пункт 2)
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
T=${TMPDIR:-/tmp}/nxfmt_cross.$$
mkdir -p "$T"
trap 'rm -rf "$T"' EXIT
"$NXC" tools/nxfmt.nx -o "$T/nxfmt" --elf >/dev/null || { echo "nxc не зібрав nxfmt"; exit 1; }
ok=0; bad=0
good() { ok=$((ok + 1)); }
fail() { bad=$((bad + 1)); echo "ПОГАНО: $1"; [ -n "${2:-}" ] && printf '%s\n' "$2" | head -8; }
if [ $# -gt 0 ]; then FILES=("$@"); else
  for e in tools/cases/fmt/*.expected; do
    f="${e%.expected}.nx"
    if d=$("$T/nxfmt" "$f" 2>&1 | diff "$e" -); then good; else fail "$f" "$d"; fi
  done
  cp tools/cases/fmt/style.nx "$T/w.nx"
  if "$T/nxfmt" -w "$T/w.nx" >/dev/null && cmp -s "$T/w.nx" tools/cases/fmt/style.expected && [ -z "$("$T/nxfmt" -w "$T/w.nx")" ]; then good; else fail "-w"; fi
  printf 'var = = 3\n' > "$T/bad.nx"; "$T/nxfmt" -w "$T/bad.nx" 2>/dev/null; c=$?
  if [ $c = 1 ] && [ "$(cat "$T/bad.nx")" = "var = = 3" ]; then good; else fail "-w чіпає файл, що не розбирається"; fi
  if "$T/nxfmt" "$T/немає.nx" >/dev/null 2>&1; then fail "неіснуючий файл - код 0"; else good; fi
  FILES=(tests/*.nx lib/*.nx lib/sys/*.nx programs/*.nx tests/*/*.nx tests/systems/*/*.nx selfhost/*.nx compiler/*.nx tools/*.nx tools/cases/fmt/*.nx)
fi
for f in "${FILES[@]}"; do
  [ -e "$f" ] || continue
  "$T/nxfmt" "$f" > "$T/a.nx" 2> "$T/err"; c=$?
  if [ $c != 0 ]; then
    if grep -q 'не розбирається' "$T/err"; then good; else fail "$f" "$(cat "$T/err")"; fi
    continue
  fi
  "$T/nxfmt" "$T/a.nx" > "$T/b.nx" 2>&1
  if cmp -s "$T/a.nx" "$T/b.nx"; then good; else fail "$f: друге форматування інше" "$(diff "$T/a.nx" "$T/b.nx")"; fi
done
echo "nxfmt: $ok добре, $bad погано"
[ $bad = 0 ]
