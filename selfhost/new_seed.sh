#!/bin/sh
# H8 крок 12: нове насіння компілятора nxc (selfhost/SEED).
#   sh selfhost/new_seed.sh N             - перевірка: зібрати nxc і показати, що буде опубліковано
#   sh selfhost/new_seed.sh N --publish   - опублікувати реліз nxc-seed-N і переписати selfhost/SEED
#   SEED_FILE=шлях - розкручувати від цього файлу, а не від selfhost/SEED (для перевірок)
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
# код виходу саме bootstrap.sh (через «| tail» його не видно): стадії 2≠3 чи провал tests/systems - стоп
if ! sh "$ROOT/selfhost/bootstrap.sh" "${SEED_FILE:-}" "$T/b" > "$T/b.log" 2>&1; then
    cat "$T/b.log"; echo "❌ розкрутка не пройшла - насіння не публікую"; exit 1
fi
tail -3 "$T/b.log"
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
if ! sh "$ROOT/selfhost/bootstrap.sh" "" "$T/c" > "$T/c.log" 2>&1; then
    cat "$T/c.log"
    echo "❌ розкрутка з НОВОГО насіння не пройшла: реліз $TAG уже є, а selfhost/SEED переписано -"
    echo "   поверни його: git checkout selfhost/SEED (і видали реліз: gh release delete $TAG --repo $REPO)"
    exit 1
fi
tail -2 "$T/c.log"
echo "Готово: закоміть selfhost/SEED."
