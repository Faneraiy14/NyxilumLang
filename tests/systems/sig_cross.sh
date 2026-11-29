#!/bin/bash
# Перехресний тест перевірки підписів sys/ecdsa (P-256, P-384) і sys/ed25519 (H4.3) проти OpenSSL
# як еталона (через Python cryptography). OpenSSL - лише тут, у тесті, не в мові.
#   сотні випадкових ключів і повідомлень: ECDSA P-256 і P-384 з SHA-256/384/512 (зокрема хеш
#   довший і коротший за порядок), Ed25519; до кожного правильного підпису - зіпсовані: біт у
#   підписі (DER теж), у повідомленні, у ключі, чужий ключ, зайвий/обрізаний байт, s -> n - s,
#   r/s поза діапазоном. Вердикт (правильний чи ні) має збігтися з OpenSSL.
#   Свідомі відмінності (такі випадки тут не генеруються, вони в тестах 27/28): стиснуті точки
#   ECDSA ми не приймаємо (TLS 1.3 - лише незжаті), неканонічний y >= p у ключі Ed25519 ми
#   відкидаємо за RFC 8032 §5.1.3, OpenSSL приймає.
# Нема cryptography - ⚠️ і вихід 0 (вектори RFC у 27/28 обов'язкові й так).
# Запуск: bash tests/systems/sig_cross.sh [seed]   (NX=... - інший nx; SIG_N=... - ключів на криву, типово 200)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
NX="${NX:-nx}"
N="${SIG_N:-200}"
SEED="${1:-1}"
export NX_LIB="$ROOT/lib" NX_NO_CACHE=1
export NX_PATH="${NX_PATH:-$ROOT/lib}"
if ! python3 -c "from cryptography.hazmat.primitives.asymmetric import ec, ed25519" 2>/dev/null; then
    echo "⚠️  Python cryptography не знайдено - звіряння підписів з OpenSSL пропущено"; exit 0
fi
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT

# драйвер: записи [тип 1][хеш 1][len ключа 4][len тексту 4][len підпису 4][ключ][текст][підпис]
# (тип 1 - P-256, 2 - P-384, 3 - Ed25519; хеш - SHA256()/SHA384()/SHA512(); довжини little-endian);
# вихід - по байту на запис: 1 - підпис правильний, 0 - ні
cat > "$W/drv.nx" <<'EOF'
import "sys/ecdsa"
import "sys/ed25519"

func u32(p: ptr<uint8>) -> int64 {
    return int64(p[0]) | (int64(p[1]) << 8) | (int64(p[2]) << 16) | (int64(p[3]) << 24)
}

func main() -> int32 {
    var n: int64 = 0
    var inp = fileReadAll(arg(1), addr(n))
    var out: ptr<uint8> = asptr(alloc(n + 1))
    var cnt: int64 = 0
    var pos: int64 = 0
    var h = stackbuf(64)
    while pos < n {
        var typ = int64(inp[pos])
        var alg = int64(inp[pos + 1])
        var pl = u32(inp + pos + 2)
        var ml = u32(inp + pos + 6)
        var sl = u32(inp + pos + 10)
        var pub = inp + pos + 14
        var msg = pub + pl
        var sig = msg + ml
        var ok = false
        if typ == 3 {
            ok = pl == 32 && sl == 64 && ed25519Verify(pub, msg, ml, sig)
        } else {
            shaOnce(alg, msg, ml, h)
            var key = ecKey(typ, pub, pl)
            ok = ecdsaVerify(key, h, shaLen(alg), sig, sl)
            free(key)
        }
        out[cnt] = 0
        if ok {
            out[cnt] = 1
        }
        cnt = cnt + 1
        pos = pos + 14 + pl + ml + sl
    }
    fileWriteAll(arg(2), out, cnt)
    return 0
}
EOF
if ! out=$("$NX" compile-native "$W/drv.nx" -o "$W/drv" --target linux-x64 2>&1); then
    echo "❌ драйвер не скомпілювався"; printf '%s\n' "$out" | head -8; exit 1
fi

python3 - "$W" "$N" "$SEED" <<'EOF'
import random, struct, subprocess, sys, time
from cryptography.exceptions import InvalidSignature
from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.asymmetric import ec, ed25519
from cryptography.hazmat.primitives.asymmetric.utils import decode_dss_signature, encode_dss_signature
from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat

w, n, seed = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
rnd = random.Random(seed)
rb = lambda k: bytes(rnd.getrandbits(8) for _ in range(k))
CURVES = {1: ec.SECP256R1(), 2: ec.SECP384R1()}
ORDER = {1: 0xffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551,
         2: 0xffffffffffffffffffffffffffffffffffffffffffffffffc7634d81f4372ddf581a0db248b0a77aecec196accc52973}
HASH = {1: hashes.SHA256, 2: hashes.SHA384, 3: hashes.SHA512}
P = 2**255 - 19

def flip(b, i=None):
    b = bytearray(b)
    if not b:
        return bytes(b)
    if i is None:
        i = rnd.randrange(len(b) * 8)
    b[i // 8] ^= 1 << (i % 8)
    return bytes(b)

def ref(typ, alg, pub, msg, sig):
    try:
        if typ == 3:
            if len(pub) != 32 or len(sig) != 64:
                return False
            ed25519.Ed25519PublicKey.from_public_bytes(pub).verify(sig, msg)
        else:
            k = ec.EllipticCurvePublicKey.from_encoded_point(CURVES[typ], pub)
            k.verify(sig, msg, ec.ECDSA(HASH[alg]()))
        return True
    except (InvalidSignature, ValueError):
        return False

cases = []
def add(typ, alg, pub, msg, sig, kind):
    if typ == 3 and len(pub) == 32 and (int.from_bytes(pub, "little") & (2**255 - 1)) >= P:
        return            # свідома відмінність (y >= p) - див. шапку
    if typ != 3 and pub[:1] in (b"\x02", b"\x03"):
        return            # стиснута точка - свідома відмінність
    cases.append((typ, alg, pub, msg, sig, kind))

for typ in (1, 2):
    order = ORDER[typ]
    keys = [ec.generate_private_key(CURVES[typ]) for _ in range(n)]
    pubs = [k.public_key().public_bytes(Encoding.X962, PublicFormat.UncompressedPoint) for k in keys]
    for i, k in enumerate(keys):
        alg = typ if rnd.random() < 0.6 else rnd.choice((1, 2, 3))
        msg = rb(rnd.choice((0, 1, rnd.randrange(300))))
        sig = k.sign(msg, ec.ECDSA(HASH[alg]()))
        r, s = decode_dss_signature(sig)
        pub = pubs[i]
        add(typ, alg, pub, msg, sig, "правильний")
        add(typ, alg, pub, msg, flip(sig), "біт у підписі")
        add(typ, alg, pub, flip(msg) if msg else b"x", sig, "біт у тексті")
        add(typ, alg, flip(pub), msg, sig, "біт у ключі")
        add(typ, alg, pubs[(i + 1) % n], msg, sig, "чужий ключ")
        add(typ, alg, pub, msg, encode_dss_signature(r, order - s), "s -> n - s")
        x = rnd.randrange(6)
        if x == 0:
            add(typ, alg, pub, msg, sig + b"\x00", "зайвий байт")
        elif x == 1:
            add(typ, alg, pub, msg, sig[:-1], "обрізано")
        elif x == 2:
            add(typ, alg, pub, msg, encode_dss_signature(r + order, s), "r + n")
        elif x == 3:
            add(typ, alg, pub, msg, encode_dss_signature(r, rnd.choice((0, order, order + 1))), "s поза діапазоном")
        elif x == 4:
            add(typ, alg, pub, msg, encode_dss_signature(rnd.choice((0, order)), s), "r поза діапазоном")
        else:
            add(typ, alg, pub[:1 + (len(pub) - 1) // 2] + bytes(len(pub) // 2), msg, sig, "Y = 0")

keys = [ed25519.Ed25519PrivateKey.generate() for _ in range(n)]
pubs = [k.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw) for k in keys]
L = 2**252 + 27742317777372353535851937790883648493
for i, k in enumerate(keys):
    msg = rb(rnd.choice((0, 1, rnd.randrange(300))))
    sig = k.sign(msg)
    pub = pubs[i]
    add(3, 0, pub, msg, sig, "правильний")
    add(3, 0, pub, msg, flip(sig, rnd.randrange(256)), "біт у R")
    add(3, 0, pub, msg, flip(sig, 256 + rnd.randrange(256)), "біт у S")
    add(3, 0, pub, flip(msg) if msg else b"x", sig, "біт у тексті")
    add(3, 0, flip(pub), msg, sig, "біт у ключі")
    add(3, 0, pubs[(i + 1) % n], msg, sig, "чужий ключ")
    S = int.from_bytes(sig[32:], "little")
    add(3, 0, pub, msg, sig[:32] + (S + L).to_bytes(32, "little"), "S + L")
    add(3, 0, rb(32), msg, sig, "випадковий ключ")

with open(f"{w}/in", "wb") as f:
    for typ, alg, pub, msg, sig, _ in cases:
        f.write(struct.pack("<BBIII", typ, alg, len(pub), len(msg), len(sig)) + pub + msg + sig)
t0 = time.time()
subprocess.run([f"{w}/drv", f"{w}/in", f"{w}/out"], check=True)
dt = time.time() - t0
got = open(f"{w}/out", "rb").read()
bad = 0
stat = {}
for (typ, alg, pub, msg, sig, kind), g in zip(cases, got):
    e = ref(typ, alg, pub, msg, sig)
    name = {1: "P-256", 2: "P-384", 3: "Ed25519"}[typ]
    st = stat.setdefault(name, [0, 0])
    st[0] += 1
    st[1] += e
    if bool(g) != e:
        bad += 1
        if bad <= 5:
            print(f"    {name} {kind}: ми={bool(g)} OpenSSL={e} pub={pub.hex()} sig={sig.hex()} msg={msg.hex()}")
if len(got) != len(cases):
    print(f"❌ драйвер дав {len(got)} відповідей з {len(cases)}")
    sys.exit(1)
desc = ", ".join(f"{k} {v[0]} (правильних {v[1]})" for k, v in stat.items())
if bad:
    print(f"❌ підписи проти OpenSSL: {bad} розбіжностей з {len(cases)}")
    sys.exit(1)
print(f"✅ перевірка підписів = OpenSSL, seed {seed}: {desc}; {dt / len(cases) * 1000:.2f} мс на перевірку")
EOF
