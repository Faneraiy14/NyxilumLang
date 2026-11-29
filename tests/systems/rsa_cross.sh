#!/bin/bash
# rsa_cross.sh - перехресна перевірка sys/rsa (H4.3, підписи) з OpenSSL як еталоном через Python
# cryptography: ключі 1024/1025/1536/1537/2047/2048/3072/4096 бітів (e = 65537) і 2048/3072
# (e = 3), підписи PKCS#1 v1.5 і PSS (сіль 0, 20, довжина хешу, найдовша) хешами SHA-256/384/512,
# і до кожного - зіпсовані варіанти: біт підпису, інше повідомлення, інший хеш, PSS як PKCS#1 і
# навпаки, коротший/довший підпис, підпис = n, випадкові байти, EM зі зламаною структурою
# (підписаний закритим ключем «сирим» RSA), «сміття після DigestInfo» і підробка Bleichenbacher
# 2006 (кубічний корінь) для e = 3. Наш вердикт має збігтися з вердиктом OpenSSL; для PSS -
# двічі: сіль рівно довжини хешу (як TLS 1.3) і будь-яка (PSS.AUTO).
# OpenSSL - ЛИШЕ тут, у тесті; у мові його немає. Вектори RFC 8448 - у 25_sys_rsa.nx.
# Нема cryptography - ⚠️ і вихід 0.
# Запуск: bash tests/systems/rsa_cross.sh   (NX=... - інший nx; SEED=... - інше зерно; RSA_ROUNDS=... - повтори, типово 2)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
NX="${NX:-nx}"
export NX_LIB="$ROOT/lib" NX_NO_CACHE=1
# C#-nx бере sys/* з lib/ поруч із собою (копія при збірці); NX_PATH - щоб брати з репозиторію й без перезбирання
export NX_PATH="${NX_PATH:-$ROOT/lib}"
if ! python3 -c "from cryptography.hazmat.primitives.asymmetric import rsa" 2>/dev/null; then
    echo "⚠️  Python cryptography не знайдено - звіряння з OpenSSL пропущено"; exit 0
fi
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
"$NX" compile-native rsa_cross.nx -o "$W/drv" --target linux-x64 >"$W/build.log" 2>&1 || { cat "$W/build.log"; echo "❌ rsa_cross.nx не скомпілювався"; exit 1; }
python3 - "$W" "${SEED:-1}" "${RSA_ROUNDS:-2}" <<'PY'
import hashlib, random, subprocess, sys, time
from cryptography.hazmat.primitives.asymmetric import rsa, padding, utils
from cryptography.hazmat.primitives import hashes
w, seed, rounds = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
r = random.Random(seed)
HS = {1: (hashes.SHA256(), 'sha256', 32), 2: (hashes.SHA384(), 'sha384', 48), 3: (hashes.SHA512(), 'sha512', 64)}
DI = {1: '3031300d060960864801650304020105000420', 2: '3041300d060960864801650304020205000430', 3: '3051300d060960864801650304020305000440'}
def rb(n): return bytes(r.getrandbits(8) for _ in range(n))
def i2b(x, L): return x.to_bytes(L, 'big')
def dig(alg, m): return hashlib.new(HS[alg][1], m).digest()

def ossl_pkcs1(pub, alg, h, sig):
    try:
        pub.verify(sig, h, padding.PKCS1v15(), utils.Prehashed(HS[alg][0])); return '1'
    except Exception: return '0'
def ossl_pss(pub, alg, h, sig, salt):
    try:
        pub.verify(sig, h, padding.PSS(padding.MGF1(HS[alg][0]), salt), utils.Prehashed(HS[alg][0])); return '1'
    except Exception: return '0'

cases, want, tags = [], [], []
lax = [0]
def add(kind, alg, pub, n, e, L, h, sig, tag):
    eh = i2b(e, (e.bit_length() + 7) // 8).hex()
    cases.append(f"{kind} {alg} {i2b(n, L).hex()} {eh} {h.hex()} {sig.hex() if sig else '-'}")
    if kind == 'p': v = ossl_pkcs1(pub, alg, h, sig)
    else: v = ossl_pss(pub, alg, h, sig, HS[alg][2]) + ossl_pss(pub, alg, h, sig, padding.PSS.AUTO)
    # Відома розбіжність: OpenSSL для PSS не перевіряє довжину підпису й приймає коротший
    # (без провідного нуля). RFC 8017 §8.1.2 крок 1 вимагає довжину рівно k - тут правий RFC,
    # тож очікуємо відмову й рахуємо такі випадки окремо.
    if len(sig) != L and '1' in v:
        lax[0] += 1; v = '0' * len(v)
    want.append(v)
    tags.append(tag)

def icbrt(x):
    y = 1 << ((x.bit_length() + 2) // 3)
    while True:
        z = (2 * y + x // (y * y)) // 3
        if z >= y: break
        y = z
    while y ** 3 > x: y -= 1
    while (y + 1) ** 3 <= x: y += 1
    return y

t0 = time.time()
keys = [(b, 65537) for b in (1024, 1025, 1536, 1537, 2047, 2048, 3072, 4096)] + [(2048, 3), (3072, 3)]
for bits, e in keys:
    priv = rsa.generate_private_key(e, bits)
    pn = priv.private_numbers(); n, d = pn.public_numbers.n, pn.d
    # OpenSSL може дати модуль на біт коротший за замовлений - беремо справжню довжину
    bits = n.bit_length(); pub = priv.public_key(); L = (bits + 7) // 8
    def raw(em): return i2b(pow(int.from_bytes(em, 'big'), d, n), L)
    for _ in range(rounds):
        for alg in (1, 2, 3):
            hl = HS[alg][2]
            msg = rb(r.randrange(0, 200)); h = dig(alg, msg); h2 = dig(alg, msg + b'x')
            oalg = 1 + alg % 3; oh = dig(oalg, msg)
            # PKCS#1 v1.5
            s = priv.sign(h, padding.PKCS1v15(), utils.Prehashed(HS[alg][0]))
            add('p', alg, pub, n, e, L, h, s, 'pkcs1')
            fl = bytearray(s); fl[r.randrange(L)] ^= 1 << r.randrange(8)
            add('p', alg, pub, n, e, L, h, bytes(fl), 'pkcs1 біт')
            add('p', alg, pub, n, e, L, h2, s, 'pkcs1 інше повідомлення')
            add('p', alg, pub, n, e, L, oh, s, 'pkcs1 інший хеш')
            add('s', alg, pub, n, e, L, h, s, 'pkcs1 як pss')
            add('p', alg, pub, n, e, L, h, s[1:], 'pkcs1 коротший')
            add('p', alg, pub, n, e, L, h, b'\0' + s, 'pkcs1 довший')
            add('p', alg, pub, n, e, L, h, i2b(n, L), 'pkcs1 = n')
            add('p', alg, pub, n, e, L, h, rb(L), 'pkcs1 випадкові байти')
            em = i2b(pow(int.from_bytes(s, 'big'), e, n), L)
            for _m in range(3):
                m2 = bytearray(em); m2[r.randrange(1, L)] ^= r.randrange(1, 256)
                add('p', alg, pub, n, e, L, h, raw(bytes(m2)), 'pkcs1 зламаний EM')
            tl = 19 + hl
            for g in (1, 8, 40):
                bad = b'\0\x01' + b'\xff' * (L - 3 - tl - g) + b'\0' + bytes.fromhex(DI[alg]) + h + rb(g)
                add('p', alg, pub, n, e, L, h, raw(bad), 'pkcs1 сміття після DigestInfo')
            few = b'\0\x01' + b'\xff' * 7 + b'\0' + bytes.fromhex(DI[alg]) + h
            add('p', alg, pub, n, e, L, h, raw(b'\0' * (L - len(few)) + few), 'pkcs1 7 байтів FF')
            if e == 3:
                pre = b'\0\x01\xff\0' + bytes.fromhex(DI[alg]) + h
                g = L - len(pre)
                fs = icbrt(int.from_bytes(pre + b'\xff' * g, 'big'))
                if fs ** 3 >= int.from_bytes(pre + b'\0' * g, 'big'):
                    add('p', alg, pub, n, e, L, h, i2b(fs, L), 'pkcs1 Bleichenbacher 2006')
            # PSS
            emLen = (bits - 1 + 7) // 8
            for salt in (0, 20, hl, padding.PSS.MAX_LENGTH):
                if salt != padding.PSS.MAX_LENGTH and emLen < hl + salt + 2:
                    continue
                s = priv.sign(h, padding.PSS(padding.MGF1(HS[alg][0]), salt), utils.Prehashed(HS[alg][0]))
                add('s', alg, pub, n, e, L, h, s, f'pss сіль {salt if isinstance(salt, int) else "max"}')
                fl = bytearray(s); fl[r.randrange(L)] ^= 1 << r.randrange(8)
                add('s', alg, pub, n, e, L, h, bytes(fl), 'pss біт')
                add('s', alg, pub, n, e, L, h2, s, 'pss інше повідомлення')
                add('s', alg, pub, n, e, L, oh, s, 'pss інший хеш')
                add('p', alg, pub, n, e, L, h, s, 'pss як pkcs1')
                add('s', alg, pub, n, e, L, h, s[1:], 'pss коротший')
                em = i2b(pow(int.from_bytes(s, 'big'), e, n), L)
                m2 = bytearray(em); m2[r.randrange(L - emLen, L)] ^= r.randrange(1, 256)
                if int.from_bytes(m2, 'big') < n:
                    add('s', alg, pub, n, e, L, h, raw(bytes(m2)), 'pss зламаний EM')
                if (bits - 1) % 8:
                    m3 = bytearray(em); m3[L - emLen] |= 0x80
                    if int.from_bytes(m3, 'big') < n:
                        add('s', alg, pub, n, e, L, h, raw(bytes(m3)), 'pss старший біт')
            add('s', alg, pub, n, e, L, h, i2b(n, L), 'pss = n')
            add('s', alg, pub, n, e, L, h, rb(L), 'pss випадкові байти')
gen = time.time() - t0
open(f"{w}/cases.txt", "w").write("\n".join(cases) + "\n")
t1 = time.time()
got = subprocess.run([f"{w}/drv", f"{w}/cases.txt"], capture_output=True, text=True).stdout.split("\n")
ours = time.time() - t1
if len(got) - 1 != len(cases):
    print(f"❌ драйвер дав {len(got) - 1} рядків замість {len(cases)}"); sys.exit(1)
bad = [(t, c, x, y) for t, c, x, y in zip(tags, cases, want, got) if x != y]
acc = sum(x.count('1') for x in want); tot = sum(len(x) for x in want)
if bad:
    print(f"❌ rsa != OpenSSL: {len(bad)} з {len(cases)}")
    for t, c, x, y in bad[:6]: print("   ", t, "|", c[:80], "\n     OpenSSL:", x, " наш:", y)
    sys.exit(1)
print(f"✅ rsa = OpenSSL: {len(cases)} випадків, {tot} вердиктів ({acc} прийнято, {tot - acc} відхилено); "
      f"{len(keys)} ключів 1024..4096 бітів, PKCS#1 і PSS, SHA-256/384/512; наш драйвер {ours:.2f} с")
if lax[0]:
    print(f"   (з них {lax[0]} - PSS-підпис коротший за модуль: OpenSSL приймає, ми за RFC 8017 §8.1.2 відхиляємо)")
PY
