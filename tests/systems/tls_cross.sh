#!/bin/bash
# tls_cross.sh - свій клієнт TLS 1.3 (sys/tls) проти `openssl s_server` як еталонного сервера
# (OpenSSL - лише тут, у тесті): усі набори шифрів, сертифікати RSA/P-256/P-384/Ed25519 з
# проміжним CA, HelloRetryRequest; і відмова на поганих ланцюжках (протермінований, чуже ім'я,
# без проміжного, чужий підпис, лист як видавець, чужий корінь).
# Запуск: bash tests/systems/tls_cross.sh   (NXC=...)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
. "$ROOT/tests/common.sh"
export NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}"
python3 -c "import cryptography" 2>/dev/null && command -v openssl >/dev/null || { echo "⚠️  немає cryptography або openssl - TLS проти OpenSSL пропущено"; exit 0; }
W="$(mktemp -d)"; SP=""; trap '[ -n "$SP" ] && kill $SP 2>/dev/null; rm -rf "$W"' EXIT
nxc_elf tls_get.nx "$W/tg" >"$W/build.log" 2>&1 || { cat "$W/build.log"; echo "❌ tls_get.nx не скомпілювався"; exit 1; }
python3 tls_pki.py "$W" || exit 1
PORT=$((40000 + RANDOM % 20000)); fail=0; n=0
# який набір клієнт ставить першим: з інструкціями AES у процесорі - AES-128-GCM, без них - ChaCha20
MY=4867; [ "$(uname -m)" = x86_64 ] && grep -qw aes /proc/cpuinfo && grep -qw pclmulqdq /proc/cpuinfo && grep -qw ssse3 /proc/cpuinfo && MY=4865
SOFT=""
run() {  # назва очікуване сертифікат ключ корінь [аргументи openssl...]
    local name=$1 want=$2 c=$3 k=$4 ca=$5; shift 5
    local extra=(); [ -s "$W/$c.chain" ] && extra=(-cert_chain "$W/$c.chain")
    local out="" try
    # порожній вивід - сервер не встиг піднятися чи порт зайнятий (бувало в CI): ще спроба на іншому порту
    for try in 1 2 3; do
        openssl s_server -quiet -accept 127.0.0.1:$PORT -cert "$W/$c.leaf" -key "$W/$k.key" "${extra[@]}" -tls1_3 -www "$@" </dev/null >"$W/srv.log" 2>&1 &
        SP=$!
        for _ in $(seq 100); do (exec 3<>/dev/tcp/127.0.0.1/$PORT) 2>/dev/null && break; sleep 0.1; done
        out=$(timeout 20 "$W/tg" localhost $PORT "$W/$ca.pem" "" "" $SOFT 2>&1 | grep -aE "^suite|TLS ERR|^HTTP/1.0 200|^group" | tr '\n' ' ')
        kill $SP 2>/dev/null; wait $SP 2>/dev/null; SP=""
        PORT=$((PORT + 1))
        [ -n "$out" ] && break
        echo "  ⚠️  $name: порожній вивід (спроба $try), сервер: $(head -c 300 "$W/srv.log" | tr '\n' ' ')"
    done
    n=$((n + 1))
    if [[ "$out" != *"$want"* ]]; then echo "  ❌ $name: очікувалось «$want», маємо «$out»"; fail=$((fail + 1)); fi
}
ok="HTTP/1.0 200"
run "RSA-2048"   "suite $MY $ok" rsa  rsa  root
run "P-256"      "suite $MY $ok" p256 p256 root
run "P-384"      "suite $MY $ok" p384 p384 root
run "Ed25519"    "suite $MY $ok" ed   ed   root
run "AES-256-GCM" "suite 4866 $ok" p256 p256 root -ciphersuites TLS_AES_256_GCM_SHA384
run "ChaCha20"   "suite 4867 $ok" rsa  rsa  root -ciphersuites TLS_CHACHA20_POLY1305_SHA256
run "HelloRetryRequest" "suite $MY $ok" p256 p256 root -groups P-256:X25519
# те саме без інструкцій AES: першим - ChaCha20, а AES-GCM - програмний
SOFT=soft
run "без AES у процесорі" "suite 4867 $ok" p256 p256 root
run "програмний AES-128-GCM" "suite 4865 $ok" p256 p256 root -ciphersuites TLS_AES_128_GCM_SHA256
run "програмний AES-256-GCM, HRR" "suite 4866 $ok" p256 p256 root -ciphersuites TLS_AES_256_GCM_SHA384 -groups P-256:X25519
SOFT=""
run "без EKU (дозволено)" "$ok" noeku p256 root

run "протермінований" "TLS ERR сертифікат протерміновано" expired p256 root
run "чуже ім'я"  "TLS ERR сертифікат не для цього імені" wrongname p256 root
run "без проміжного" "TLS ERR ланцюжок не веде" nointer p256 root
run "чужий підпис" "TLS ERR ланцюжок не веде" badsig p256 root
run "лист як видавець" "TLS ERR ланцюжок не веде" leafissuer p256 root
run "чужий корінь" "TLS ERR ланцюжок не веде" p256 p256 other
# сервер без X25519 (як MySQL 8.4): HelloRetryRequest -> ключ secp256r1 (05.12.2026; до того - відмова)
run "лише P-256 (без X25519): HRR -> secp256r1" "suite $MY HTTP/1.0 200" p256 p256 root -groups P-256
# постквантовий гібрид X25519MLKEM768 (08.12.2026): OpenSSL >= 3.5 його вміє - сервер обирає гібрид;
# старший OpenSSL - лише x25519 (тоді гібрид не перевіряємо, але x25519 із двома частками - так)
run "лише X25519 (гібрид не обрано)" "group 29" p256 p256 root -groups X25519
if openssl list -kem-algorithms 2>/dev/null | grep -qi 'ML-KEM-768'; then
    run "X25519MLKEM768" "group 4588" p256 p256 root -groups X25519MLKEM768
    run "X25519MLKEM768 + AES-256-GCM" "group 4588" p256 p256 root -groups X25519MLKEM768:X25519 -ciphersuites TLS_AES_256_GCM_SHA384
    run "сервер хоче лише ML-KEM-768 без кривої - відмова" "TLS ERR" p256 p256 root -groups MLKEM768
else
    echo "  ⚠️  OpenSSL без ML-KEM - сценарії X25519MLKEM768 пропущено"
fi
# сервер просить сертифікат клієнта необов'язково - порожній Certificate, з'єднання далі
run "CertificateRequest (необов'язковий сертифікат клієнта)" "suite $MY HTTP/1.0 200" p256 p256 root -verify 1
# сертифікат клієнта обов'язковий - сервер розриває (сертифіката в нас нема)
run "сертифікат клієнта обов'язковий" "TLS ERR" p256 p256 root -Verify 1
if [ $fail -ne 0 ]; then echo "❌ TLS проти OpenSSL: $fail з $n"; exit 1; fi
echo "✅ TLS 1.3 проти OpenSSL: $n сценаріїв (3 набори шифрів, RSA/P-256/P-384/Ed25519 через проміжний CA, HRR, secp256r1, CertificateRequest; відмови на поганих ланцюжках і обов'язковому сертифікаті клієнта)"
