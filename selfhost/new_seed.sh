#!/bin/sh
# H8 крок 12: нове насіння компілятора nxc (selfhost/SEED).
#   sh selfhost/new_seed.sh N             - перевірка: зібрати nxc і показати, що буде опубліковано
#   sh selfhost/new_seed.sh N --publish   - опублікувати реліз nxc-seed-N і переписати selfhost/SEED
#
# Коли потрібне: nxc.nx почав використовувати те, чого старе насіння не вміє зібрати (bootstrap.sh
# падає на «насіння не зібрало nxc.nx»), або просто щоб розкрутка не йшла від дуже старого nxc.
# Нове насіння = стадія 3 розкрутки ВІД ПОТОЧНОГО насіння (bootstrap.sh: стадії 2 і 3 однакові,
# tests/systems пройдені) - тобто ланцюжок довіри не рветься: кожне насіння зібране попереднім.
# Якщо старе насіння вже НЕ збирає nxc.nx - спершу nxc-seed-N з проміжного коміту (git worktree на
# останньому коміті, який воно ще збирало), потім звідти - далі.
# Після --publish: закомітити selfhost/SEED (CI selfhost-seed перевірить розкрутку з нового насіння).
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
N="${1:?номер насіння: sh selfhost/new_seed.sh N [--publish]}"
PUB="${2:-}"
TAG="nxc-seed-$N"
REPO="Faneraiy14/NyxilumLang"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT

echo "== розкрутка від поточного насіння ($(sed -n 's/^url: //p' "$ROOT/selfhost/SEED"))"
sh "$ROOT/selfhost/bootstrap.sh" "" "$T/b" | tail -3
cp "$T/b/nxc3" "$T/nxc"
SUM=$(sha256sum "$T/nxc" | cut -d' ' -f1)
URL="https://github.com/$REPO/releases/download/$TAG/nxc"
echo "== нове насіння: $(wc -c < "$T/nxc") байт, sha256 $SUM"
echo "   реліз: $TAG (prerelease, не Latest), файл nxc"

if [ "$PUB" != "--publish" ]; then
    echo "(перевірка; опублікувати: sh selfhost/new_seed.sh $N --publish)"
    exit 0
fi
if gh release view "$TAG" --repo "$REPO" >/dev/null 2>&1; then
    echo "реліз $TAG уже є - візьми інший номер"; exit 1
fi
gh release create "$TAG" "$T/nxc" --repo "$REPO" --prerelease --latest=false --title "$TAG" \
    --notes "Насіння компілятора nxc для selfhost/bootstrap.sh (Linux x86-64). Зібране розкруткою від попереднього насіння, коміт $(git -C "$ROOT" rev-parse --short HEAD). sha256: $SUM"
{
    sed -n '/^#/p' "$ROOT/selfhost/SEED"
    echo "url: $URL"
    echo "sha256: $SUM"
} > "$T/SEED"
cp "$T/SEED" "$ROOT/selfhost/SEED"
echo "== перевірка: розкрутка з нового насіння (завантаження + sha256)"
sh "$ROOT/selfhost/bootstrap.sh" "" "$T/c" | tail -2
echo "Готово: закоміть selfhost/SEED."
