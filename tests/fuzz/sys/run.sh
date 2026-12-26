#!/bin/bash
# tests/fuzz/sys/run.sh [СКІЛЬКИ] [СІМ'Я] - кожен файл із seeds/ псується СКІЛЬКИ разів (типово 300) і йде у свій
# розбирач lib/sys. Падіння, тайм-аут чи «жодна спроба не розібралась» - провал; номер спроби друкується, повторити:
#   run.sh 1 НОМЕР      (VERBOSE=1 - рядок на кожен файл, FUZZ_LIB=/повний/шлях - інша lib)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
HERE="$PWD"; ROOT="$(cd ../../.. && pwd)"
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
[ -n "${FUZZ_LIB:-}" ] && LIB="$FUZZ_LIB"
N="${1:-300}"; S="${2:-1}"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
ulimit -c 0
python3 mkfence.py "$PRELUDE" "$W/pre.nx" || exit 1
"$NXC" fuzz.nx -o "$W/fuzz" --elf -O --prelude "$W/pre.nx" --lib "$LIB" || exit 1
# огорожа справді ловить: запис на байт за кінець блока має впасти
printf 'func main() -> int32 {\n    var p: ptr<uint8> = asptr(alloc(10))\n    p[int64(argCount()) + 9] = 1\n    return 0\n}\n' > "$W/ov.nx"
"$NXC" "$W/ov.nx" -o "$W/ov" --elf --prelude "$W/pre.nx" || exit 1
bash -c '"$0"; exit $?' "$W/ov" 2>/dev/null
[ $? = 139 ] || { echo "огорожа не ловить вихід за межі"; exit 1; }
mkdir "$W/o"; cd "$W" || exit 1
bad=0; n=0
for f in "$HERE"/seeds/* "$ROOT/src/NyxilumLang/Runtime/Canvas/Fonts/NotoSans-Regular.ttf"; do
    case "$f" in
        *.jpg | *.png | *.webp) k=img ;; *.tar | *.gz) k=tar ;; *.der) k=x509 ;; *) k="${f##*.}" ;;
    esac
    # архіви розпаковуються на диск - порціями, з прибиранням між ними
    step=$N; case $k in tar | zip) [ "$N" -gt 1000 ] && step=1000 ;; esac
    i=0
    while [ $i -lt "$N" ]; do
        [ $((N - i)) -lt "$step" ] && step=$((N - i))
        out=$(timeout $((60 + step / 100)) ./fuzz "$k" "$f" "$step" $((S + i)) mark 2>&1); code=$?
        rm -rf ./o; mkdir o
        [ $code = 0 ] || break
        i=$((i + step))
    done
    n=$((n + 1))
    if [ $code != 0 ] || { [ "$N" -ge 300 ] && [[ "$out" == *"розібрано 0,"* ]] && [ "${f##*.}" != gz ]; }; then
        bad=$((bad + 1)); echo "ПРОВАЛ $(basename "$f") ($k): код $code, спроба $(od -An -td8 -N8 mark | tr -d ' '): $(tail -c 200 <<< "$out")"
    elif [ -n "${VERBOSE:-}" ]; then echo "$(basename "$f") ($k): $out"; fi
done
echo "фазинг lib/sys: файлів $n, по $N спроб, провалів $bad"
[ $bad = 0 ]
