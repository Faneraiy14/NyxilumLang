#!/bin/bash
# win_cross.sh - H5: Windows-ціль nxc (PE32+, kernel32) під wine.
#  1. nxc.exe (зібраний nxc на Linux) під Windows збирає сам себе: стадії 1, 2, 3 однакові,
#     а його .s = C# (compile-native --target windows-x64);
#  2. системні тести (без мережі й процесів - їх на Windows ще нема): .s від nxc = C#, .exe під
#     wine дає той самий вивід, що .expected.
# wine - лише засіб перевірки (як GNU as для звіряння асемблера). Без wine - ⚠️ і вихід 0.
# Вікон не відкриває: без DISPLAY/WAYLAND_DISPLAY, свій тимчасовий WINEPREFIX.
# H8: .NET не потрібен - nxc з tests/common.sh (NXC=...); «.s = C#» - лише якщо є C#-nx (NX=...),
# інакше .s розкрутки під wine звіряється з .s від Linux-nxc.
# Запуск: bash tests/systems/win_cross.sh
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
ROOT="$(pwd)"
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
export NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}" NX_NO_CACHE=1
command -v wine >/dev/null || { echo "⚠️  wine немає - Windows-ціль nxc не перевірено"; exit 0; }
W="$(mktemp -d)"; trap 'WINEPREFIX="$W/pfx" wineserver -k 2>/dev/null; rm -rf "$W"' EXIT
wrun() { env -u DISPLAY -u WAYLAND_DISPLAY WINEPREFIX="$W/pfx" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=" timeout 300 wine "$@"; }
fail=0
cp "$NXC" "$W/nxc" || exit 1
"$W/nxc" selfhost/nxc.nx -o "$W/nxc1.exe" --pe --target windows-x64 || { echo "❌ nxc1.exe"; exit 1; }
wrun "$W/nxc1.exe" selfhost/nxc.nx -o "$W/nxc2.exe" --pe --target windows-x64 >/dev/null 2>&1
wrun "$W/nxc2.exe" selfhost/nxc.nx -o "$W/nxc3.exe" --pe --target windows-x64 >/dev/null 2>&1
wrun "$W/nxc3.exe" selfhost/nxc.nx -o "$W/nxc3.s" --target windows-x64 >/dev/null 2>&1
if nx_have_cs; then REF="C#"; "$NX" compile-native selfhost/nxc.nx -o "$W/nxc_ref.s" --target windows-x64 >/dev/null 2>&1
else REF="Linux-nxc"; "$W/nxc" selfhost/nxc.nx -o "$W/nxc_ref.s" --target windows-x64 >/dev/null 2>&1; fi
if cmp -s "$W/nxc1.exe" "$W/nxc2.exe" && cmp -s "$W/nxc2.exe" "$W/nxc3.exe" && cmp -s "$W/nxc3.s" "$W/nxc_ref.s"; then
    echo "✅ nxc на Windows збирає сам себе: стадії 1 = 2 = 3 ($(stat -c %s "$W/nxc1.exe") байт), .s = $REF"
else
    echo "❌ розкрутка nxc на Windows: стадії різні або .s != $REF"; fail=1
fi
ok=0; n=0
for f in tests/systems/[0-9][0-9]_*.nx; do
    b=$(basename "$f" .nx)
    case $b in 03_*|06_*) continue ;; esac   # лінкуються з C
    [ -f "tests/systems/c/$b.c" ] && continue   # (і решта з c/NN_*.c)
    grep -q '^// only-linux-x64' "$f" && continue   # sys/dyn, sys/sound - лише Linux x86-64
    case " ${WIN_SKIP:-} " in *" $b "*) continue ;; esac   # WIN_SKIP="NN_x ..." - пропустити тести
    n=$((n + 1))
    "$W/nxc" "$f" -o "$W/$b.s" --target windows-x64 >/dev/null 2>&1
    if nx_have_cs; then
        "$NX" compile-native "$f" -o "$W/$b.cs.s" --target windows-x64 >/dev/null 2>&1
        if ! cmp -s "$W/$b.s" "$W/$b.cs.s"; then echo "  ❌ $b: .s від nxc != C#"; fail=1; continue; fi
    fi
    "$W/nxc" --asm "$W/$b.s" -o "$W/$b.exe" --pe || { echo "  ❌ $b: PE"; fail=1; continue; }
    mkdir -p "$W/run_$b"; cp "$W/$b.exe" "$W/run_$b/"
    out=$(cd "$W/run_$b" && NX_TEST_VAR=значення wrun "$b.exe" "перший аргумент" two 2>&1); code=$?
    out=$(printf '%s' "$out" | tr -d '\r')
    want=$(grep -oP '^// expect-exit: \K[0-9]+' "$f"); want=${want:-0}
    if [ "$code" != "$want" ]; then echo "  ❌ $b: код виходу $code, очікувався $want"; fail=1; continue; fi
    exp=tests/systems/$b.expected; [ -f tests/systems/$b.win.expected ] && exp=tests/systems/$b.win.expected
    if [ "$out" == "$(cat $exp)" ]; then ok=$((ok + 1)); else echo "  ❌ $b: вивід на Windows інший"; fail=1; fi
done
[ $fail -eq 0 ] && echo "✅ системні тести на Windows (wine): $ok з $n - $(nx_have_cs && echo ".s = C#, ")вивід = .expected" || { echo "❌ Windows-ціль: є розбіжності"; exit 1; }
