#!/bin/bash
# Перехресний тест sys/x25519 (H4.3) проти OpenSSL як еталона (через Python cryptography:
# X25519PrivateKey / X25519PublicKey). OpenSSL - лише тут, у тесті, не в мові.
#   випадкові пари (скаляр, точка): довільні 32 байти точки, зокрема з бітом 255 і неканонічні
#   (від p до 2^255 - 1); точки малого порядку - нульовий результат: у нас false, в OpenSSL помилка;
#   обмін ключами: X25519(a, X25519(b, 9)) = X25519(b, X25519(a, 9)) і = OpenSSL.
# Нема cryptography - ⚠️ і вихід 0 (вектори RFC у 20_sys_x25519 обов'язкові й так).
# Запуск: bash tests/systems/x25519_cross.sh   (NX=... - інший nx; X25519_N=... - кількість пар, типово 3000)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
NX="${NX:-nx}"
N="${X25519_N:-3000}"
export NX_LIB="$ROOT/lib" NX_NO_CACHE=1
# C#-nx бере sys/* з lib/ поруч із собою (копія при збірці); NX_PATH - щоб брати з репозиторію й без перезбирання
export NX_PATH="${NX_PATH:-$ROOT/lib}"
if ! python3 -c "from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey" 2>/dev/null; then
    echo "⚠️  Python cryptography не знайдено - звіряння з OpenSSL пропущено"; exit 0
fi
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT

# драйвер: вхід - записи по 64 байти (скаляр, точка); вихід - по 33 (1/0 - чи не нуль, і 32 байти результату).
# Режим "base": записи по 32 байти (скаляр) -> x25519Base
cat > "$W/drv.nx" <<'EOF'
import "sys/x25519"

func main() -> int32 {
    var base = strEq(arg(1), "base")
    var rec: int64 = 64
    if base {
        rec = 32
    }
    var n: int64 = 0
    var inp = fileReadAll(arg(2), addr(n))
    var cnt = n / rec
    var out: ptr<uint8> = asptr(alloc(cnt * 33 + 1))
    for i in 0..cnt {
        var ok = false
        if base {
            ok = x25519Base(out + i * 33 + 1, inp + i * rec)
        } else {
            ok = x25519(out + i * 33 + 1, inp + i * rec, inp + i * rec + 32)
        }
        out[i * 33] = 0
        if ok {
            out[i * 33] = 1
        }
    }
    fileWriteAll(arg(3), out, cnt * 33)
    return 0
}
EOF
if ! out=$("$NX" compile-native "$W/drv.nx" -o "$W/drv" --target linux-x64 2>&1); then
    echo "❌ драйвер не скомпілювався"; printf '%s\n' "$out" | head -8; exit 1
fi

python3 - "$W" "$N" <<'EOF'
import os, subprocess, sys
from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey, X25519PublicKey
from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat

w, n = sys.argv[1], int(sys.argv[2])
p = 2**255 - 19
le = lambda v: v.to_bytes(32, "little")

def ref(k, u):
    try:
        return X25519PrivateKey.from_private_bytes(k).exchange(X25519PublicKey.from_public_bytes(u))
    except ValueError:
        return None          # нульовий результат - OpenSSL відмовляє

def run(mode, data, rec):
    open(f"{w}/in", "wb").write(b"".join(data))
    subprocess.run([f"{w}/drv", mode, f"{w}/in", f"{w}/out"], check=True)
    o = open(f"{w}/out", "rb").read()
    return [(o[i * 33] == 1, o[i * 33 + 1:i * 33 + 33]) for i in range(len(data))]

small = [0, 1, 325606250916557431795983626356110631294008115727848805560023387167927233504,
         39382357235489614581723060781553021112529911719440698176882885853963445705823, p - 1, p, p + 1]
pairs = []
for _ in range(n):
    pairs.append((os.urandom(32), os.urandom(32)))                    # довільні 32 байти, біт 255 теж
for v in small:
    pairs.append((os.urandom(32), le(v)))
    pairs.append((os.urandom(32), le(v + 2**255 if v < 2**255 else v)))  # те саме з бітом 255
for _ in range(200):                                                 # неканонічні: p .. 2^255 - 1
    pairs.append((os.urandom(32), le(p + int.from_bytes(os.urandom(1), "little") % 19)))
for _ in range(100):                                                 # крайні скаляри
    pairs.append((b"\xff" * 32, os.urandom(32)))
    pairs.append((b"\x00" * 32, os.urandom(32)))

res = run("pair", [k + u for k, u in pairs], 64)
bad, zeros = 0, 0
for (k, u), (ok, r) in zip(pairs, res):
    e = ref(k, u)
    if e is None:
        zeros += 1
        good = (not ok) and r == bytes(32)
    else:
        good = ok and r == e
    if not good:
        bad += 1
        if bad <= 5:
            print(f"    k={k.hex()} u={u.hex()} ми={'ok' if ok else 'нуль'} {r.hex()} OpenSSL={e.hex() if e else 'нуль'}")

# відкриті ключі й обмін
keys = [os.urandom(32) for _ in range(300)]
pubs = run("base", keys, 32)
for k, (ok, r) in zip(keys, pubs):
    e = X25519PrivateKey.from_private_bytes(k).public_key().public_bytes(Encoding.Raw, PublicFormat.Raw)
    if not (ok and r == e):
        bad += 1
        if bad <= 5:
            print(f"    base k={k.hex()} ми={r.hex()} OpenSSL={e.hex()}")
ex = []
for i in range(0, len(keys) - 1, 2):
    ex.append(keys[i] + pubs[i + 1][1])
    ex.append(keys[i + 1] + pubs[i][1])
sh = run("pair", ex, 64)
for i in range(0, len(sh), 2):
    if not (sh[i][0] and sh[i] == sh[i + 1] and sh[i][1] == ref(ex[i][:32], ex[i][32:])):
        bad += 1

total = len(pairs) + len(keys) + len(ex)
if bad:
    print(f"❌ X25519 проти OpenSSL: {bad} розбіжностей з {total}")
    sys.exit(1)
print(f"✅ X25519 = OpenSSL: {len(pairs)} пар (з них {zeros} з нульовим результатом), {len(keys)} відкритих ключів, {len(ex) // 2} обмінів")
EOF
