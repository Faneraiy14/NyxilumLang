#!/bin/bash
# S9/S10: sys/sound на Windows (waveOut) під wine. Нічого не звучить: аудіодрайвери wine вимкнено (пристрій "null");
# NX_SOUND_TEST=1 додатково відкриває справжній waveOut - ЛИШЕ в ALSA-конфігурації з пристроєм null (див. нижче).
#   bash tests/systems/win_sound.sh      (NXC=... - інший nxc)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
cd "$ROOT" || exit 1   # nxc шукає selfhost/prelude відносно теки запуску
export NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}" NX_NO_CACHE=1
command -v wine >/dev/null || { echo "win_sound: нема wine - пропущено"; exit 0; }
WS=wineserver; [ -x /usr/lib/x86_64-linux-gnu/wine/wineserver ] && WS=/usr/lib/x86_64-linux-gnu/wine/wineserver
W="$(mktemp -d)"; trap 'WINEPREFIX="${WINEPREFIX:-$W/pfx}" $WS -k 2>/dev/null; rm -rf "$W"' EXIT
"$NXC" tests/systems/win_sound.nx -o "$W/win_sound.exe" --pe --target windows-x64 || { echo "❌ win_sound не зібрався"; exit 1; }
wr() { (cd "$W" && env -u DISPLAY -u WAYLAND_DISPLAY WINEPREFIX="${WINEPREFIX:-$W/pfx}" WINEDEBUG=-all "$@" timeout 300 wine win_sound.exe 2>/dev/null | tr -d '\r'); }
out=$(WINEDLLOVERRIDES="mscoree,mshtml=;winealsa.drv,winepulse.drv=d" wr env -u NX_SOUND_TEST)
[ "$out" == "OK" ] || { echo "❌ win_sound: $out"; exit 1; }
# справжній waveOut на «порожньому» ALSA (pcm null) - тиша, лише з NX_SOUND_TEST=1
if [ -n "${NX_SOUND_TEST:-}" ]; then
    printf 'pcm.!default { type null }\nctl.!default { type hw card 0 }\n' > "$W/alsa.conf"
    out=$(ALSA_CONFIG_PATH="$W/alsa.conf" NX_SOUND_TEST=1 WINEDLLOVERRIDES="mscoree,mshtml=;winepulse.drv=d" wr env)
    [ "$out" == $'waveOut OK\nOK' ] || { echo "❌ win_sound (waveOut): $out"; exit 1; }
fi
echo "✅ win_sound"
