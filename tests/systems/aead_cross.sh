#!/bin/bash
# Перехресна перевірка AEAD системного режиму (lib/sys/chacha.nx, lib/sys/aesgcm.nx) проти OpenSSL
# через Python cryptography (ChaCha20Poly1305, AESGCM) як еталон - лише в тесті (H4.3, спосіб 2):
# тисячі випадкових ключів, nonce, AAD і текстів (усі крайні довжини 0, 1, 15, 16, 17, 63, 64, 65 ...
# до 8 КБ) - побайтово той самий шифротекст і тег, те саме відкриття і відхилення підробок
# (біт у шифротексті, тезі, AAD, nonce, ключі; обрізання; зайвий байт).
# Запуск: bash tests/systems/aead_cross.sh [seed...]   (NXC=... - інший nxc; без аргументів - seed 1 2)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
. "$ROOT/tests/common.sh"
if ! python3 -c "import cryptography.hazmat.primitives.ciphers.aead" 2>/dev/null; then
    echo "⚠️  немає Python cryptography (pip install cryptography) - звіряння AEAD з OpenSSL пропущено"; exit 0
fi
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
nxc_elf aead_cross.nx "$W/drv" >/dev/null || { echo "❌ aead_cross.nx не скомпілювався"; exit 1; }
rc=0
for seed in ${@:-1 2}; do
    python3 aead_cross.py gen "$W/cases.txt" "$W/exp.txt" "$seed" || { echo "❌ seed $seed: генератор упав"; rc=1; continue; }
    # двічі: як вирішить процесор (AES-NI, де вони є) і лише програмно
    for how in "" soft; do
        t0=$(date +%s.%N)
        "$W/drv" "$W/cases.txt" $how > "$W/ours.txt" || { echo "❌ seed $seed $how: aead_cross упав"; rc=1; continue; }
        t=$(echo "$(date +%s.%N) - $t0" | bc)
        if r=$(python3 aead_cross.py cmp "$W/cases.txt" "$W/exp.txt" "$W/ours.txt"); then echo "✅ AEAD = OpenSSL, seed $seed${how:+, програмно}: $r, ${t:0:5} с"
        else echo "❌ AEAD != OpenSSL, seed $seed $how:"; printf '%s\n' "$r" | sed 's/^/    /'; rc=1; fi
    done
done
exit $rc
