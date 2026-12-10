#!/bin/bash
# webcrypto_test.sh - lib/webcrypto.nx (nx) проти справжнього WebCrypto (Node; та сама модель, що в браузері
# Обрію) в обидва боки (Етап 5.1): ключі pkcs8/spki/jwk/raw побайтово, ECDH, ECDSA (підписи WebCrypto приймаємо,
# наші приймає WebCrypto), AES-GCM 128/256, HKDF, PBKDF2; pkcs8 від nx імпортує WebCrypto.
#   NX_NEXT_NX=/tmp/hn/nx bash tests/nxhost/webcrypto_test.sh   (N=... випадків, типово 30)
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
NB="${NX_NEXT_NX:?NX_NEXT_NX}"
command -v node >/dev/null || { echo "⚠️  node немає - пропущено"; exit 0; }
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
D="$ROOT/tests/webcrypto"
node "$D/gen.mjs" "${N:-30}" "${SEED:-1}" > "$W/cases.json" || { echo "❌ gen.mjs"; exit 1; }
out=$(NX_PATH="$ROOT/lib" NX_NO_CACHE=1 "$NB" "$D/check.nx" "$W/cases.json" "$W/out.json" 2>&1)
if [ "$out" != "ok ${N:-30}" ]; then echo "$out" | head -20; echo "❌ nx не збігся з WebCrypto"; exit 1; fi
node "$D/gen.mjs" --check "$W/cases.json" "$W/out.json" > "$W/chk.log" || { cat "$W/chk.log" | head -20; echo "❌ WebCrypto не прийняв те, що зробив nx"; exit 1; }
# Argon2id через функцію скрипту (у Node 22 його нема - еталон Python cryptography / OpenSSL): параметри Обрію
if python3 -c "from cryptography.hazmat.primitives.kdf.argon2 import Argon2id" 2>/dev/null; then
    printf 'import "webcrypto"\nprint(bytesToHex(argon2id(utf8Encode("пароль Обрію"), hexToBytes("000102030405060708090a0b0c0d0e0f"), 3, 65536, 1, 64)))\n' > "$W/a2.nx"
    got=$(NX_PATH="$ROOT/lib" NX_NO_CACHE=1 "$NB" "$W/a2.nx" 2>&1)
    want=$(python3 -c "from cryptography.hazmat.primitives.kdf.argon2 import Argon2id as A; print(A(salt=bytes(range(16)), length=64, iterations=3, lanes=1, memory_cost=65536).derive('пароль Обрію'.encode()).hex())")
    [ "$got" = "$want" ] || { echo "❌ argon2id у скрипті != OpenSSL: $got"; exit 1; }
fi
echo "✅ webcrypto = WebCrypto (Node): ${N:-30} випадків в обидва боки - pkcs8/spki/jwk/raw, ECDH, ECDSA, AES-GCM, HKDF, PBKDF2; Argon2id = OpenSSL"
