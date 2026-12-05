# Етап 4 (SELFHOST_ROADMAP): еталон «nx на C» (nxhost/) - заморожені файли tests/golden/cref/ТЕСТ/КЛЮЧ.
# Підключення: CREF_TEST=назва; C=шлях до C nx-next (може не існувати); . tests/nxhost/cref.sh
#   C є і не NX_NO_C=1 - C запускається наживо (NX_GOLDEN_WRITE=1 - ще й перезаписує золото);
#   C нема - його вихідні файли беруться з золота (cref КЛЮЧ ФАЙЛ), а сам прогін пропускається (have_c).
CREF_DIR="$ROOT/tests/golden/cref/$CREF_TEST"
# однакові умови для золота на будь-якій машині: права нових файлів і пояс (тести, яким пояс важливий,
# задають TZ самі)
umask 022
export TZ="${TZ:-UTC}"
have_c() { [ -z "${NX_NO_C:-}" ] && [ -n "${C:-}" ] && [ -x "$C" ]; }
# cref КЛЮЧ ШЛЯХ - викликати там, де C щойно мав створити ШЛЯХ (файл або теку)
cref() {
    local g="$CREF_DIR/$1"
    if have_c; then
        if [ -n "${NX_GOLDEN_WRITE:-}" ]; then
            mkdir -p "$(dirname "$g")"; rm -rf "$g"; cp -a "$2" "$g"
        fi
    elif [ -e "$g" ]; then
        rm -rf "$2"; mkdir -p "$(dirname "$2")"; cp -a "$g" "$2"
    else
        echo "[нема золота: tests/golden/cref/$CREF_TEST/$1]" > "$2"; return 3
    fi
}
# cgold КЛЮЧ ФАЙЛ - для тестів, де без C його роль грає сам Nyx (ФАЙЛ тоді створив Nyx «за C»):
#   C є - нічого (NX_GOLDEN_WRITE=1 - записати золото); C нема - ФАЙЛ має збігтися із золотом C.
cgold() {
    local g="$CREF_DIR/$1"
    if have_c; then
        if [ -n "${NX_GOLDEN_WRITE:-}" ]; then mkdir -p "$(dirname "$g")"; cp "$2" "$g"; fi
        return 0
    fi
    if [ ! -f "$g" ]; then echo "  ПРОВАЛ нема золота tests/golden/cref/$CREF_TEST/$1"; fail=$((fail + 1)); return 1; fi
    if cmp -s "$g" "$2"; then pass=$((pass + 1)); echo "  OK    = золото C: $1"
    else fail=$((fail + 1)); echo "  ПРОВАЛ != золото C: $1"; diff "$g" "$2" | head -8; return 1; fi
}
