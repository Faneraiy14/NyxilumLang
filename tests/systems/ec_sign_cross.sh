#!/bin/bash
# ec_sign_cross.sh - перехресна перевірка ECDSA-ПІДПИСУ і ECDH на P-256 / P-384 (sys/ecdsa, множення за сталий
# час; Етап 5.1 - крипта Обрію, яка там іде через WebCrypto) з OpenSSL як еталоном (Python cryptography):
# відкритий ключ із секрету, спільний секрет ECDH, детермінований підпис RFC 6979 - побайтово; наш
# ecdsaVerifyRaw приймає кожен наш підпис і кожен випадковий підпис OpenSSL (r||s, як у WebCrypto) і відкидає
# зіпсований. Краї: priv = 1, n - 1, 0 і n (відмова), повідомлення 0..~10 КБ.
# Запуск: bash tests/systems/ec_sign_cross.sh   (N=... випадків на криву, типово 300; SEED=...)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
. "$ROOT/tests/common.sh"
export NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}"
python3 -c "from cryptography.hazmat.primitives.asymmetric import ec; ec.ECDSA(None, deterministic_signing=True)" 2>/dev/null || { echo "⚠️  пакета cryptography (>= 44, детермінований ECDSA) немає - пропущено"; exit 0; }
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
nxc_elf ec_sign_cross.nx "$W/drv" >"$W/build.log" 2>&1 || { cat "$W/build.log"; echo "❌ ec_sign_cross.nx не скомпілювався"; exit 1; }
python3 - "$W" "${SEED:-1}" "${N:-300}" <<'PY'
import random, subprocess, sys
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives.asymmetric.utils import decode_dss_signature
from cryptography.hazmat.primitives import hashes, serialization as S
w, seed, N = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
r = random.Random(seed)
def rb(n): return bytes(r.getrandbits(8) for _ in range(n))
CURVES = {1: (ec.SECP256R1(), hashes.SHA256(), 32, 0xffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551),
          2: (ec.SECP384R1(), hashes.SHA384(), 48, 0xffffffffffffffffffffffffffffffffffffffffffffffffc7634d81f4372ddf581a0db248b0a77aecec196accc52973)}
def pubhex(k): return k.public_key().public_bytes(S.Encoding.X962, S.PublicFormat.UncompressedPoint).hex()
def raw(sig, nb):
    rr, ss = decode_dss_signature(sig); return rr.to_bytes(nb, "big") + ss.to_bytes(nb, "big")
cases, want = [], []
for cv, (curve, H, nb, n) in CURVES.items():
    for i in range(N):
        d = int.from_bytes(rb(nb), "big") % (n - 1) + 1
        if i == 0: d = 1
        if i == 1: d = n - 1
        if i == 2: d = 2
        dh = d.to_bytes(nb, "big").hex()
        k = ec.derive_private_key(d, curve)
        cases.append(f"pub {cv} {dh}"); want.append(pubhex(k))
        peer = ec.derive_private_key(int.from_bytes(rb(nb), "big") % (n - 1) + 1, curve)
        cases.append(f"dh {cv} {dh} {pubhex(peer)}"); want.append(k.exchange(ec.ECDH(), peer.public_key()).hex())
        m = rb(r.choice([0, 1, 32, 100, 1000, r.randrange(0, 10000)]))
        sig = k.sign(m, ec.ECDSA(H, deterministic_signing=True))
        cases.append(f"sign {cv} {dh} {m.hex() or '-'}"); want.append(raw(sig, nb).hex() + " 1")
        rs = raw(k.sign(m, ec.ECDSA(H)), nb)   # випадковий k, як у WebCrypto
        cases.append(f"vfy {cv} {pubhex(k)} {m.hex() or '-'} {rs.hex()}"); want.append("1")
        bad = bytearray(rs); bad[r.randrange(len(bad))] ^= 1 << r.randrange(8)
        cases.append(f"vfy {cv} {pubhex(k)} {m.hex() or '-'} {bytes(bad).hex()}"); want.append("0")
    # змішані пари крива/хеш: k за RFC 6979 тим самим хешем (= детермінований OpenSSL)
    for hid, HH in ((1, hashes.SHA256()), (2, hashes.SHA384()), (3, hashes.SHA512())):
        for _ in range(max(3, N // 20)):
            d = int.from_bytes(rb(nb), "big") % (n - 1) + 1
            k = ec.derive_private_key(d, curve); m = rb(r.randrange(0, 200))
            cases.append(f"signh {cv} {hid} {d.to_bytes(nb, 'big').hex()} {m.hex() or '-'}")
            want.append(raw(k.sign(m, ec.ECDSA(HH, deterministic_signing=True)), nb).hex())
    # поза [1, n-1] - відмова
    for d in (0, n):
        dh = d.to_bytes(nb, "big").hex()
        cases.append(f"pub {cv} {dh}"); want.append("0")
        cases.append(f"sign {cv} {dh} 00"); want.append("0")
open(f"{w}/cases.txt", "w").write("\n".join(cases) + "\n")
got = subprocess.run([f"{w}/drv", f"{w}/cases.txt"], capture_output=True, text=True).stdout.split("\n")
if len(got) - 1 != len(cases):
    print(f"❌ драйвер дав {len(got) - 1} рядків замість {len(cases)}"); sys.exit(1)
bad = [(c, x, y) for c, x, y in zip(cases, want, got) if x != y]
if bad:
    print(f"❌ ECDSA/ECDH != OpenSSL: {len(bad)} з {len(cases)}")
    for c, x, y in bad[:4]: print("   ", c[:90], "\n     OpenSSL:", x[:100], "\n     наш:    ", y[:100])
    sys.exit(1)
print(f"✅ ECDSA і ECDH (P-256, P-384) = OpenSSL: {len(cases)} випадків - ключі, спільні секрети, підписи RFC 6979 побайтово, перевірка r||s")
PY
