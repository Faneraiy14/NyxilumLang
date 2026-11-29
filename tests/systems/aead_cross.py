# Генератор і звірник для aead_cross.sh: випадкові ключі, nonce, AAD і тексти різних довжин ->
# рядки для aead_cross.nx і очікуваний вивід від Python cryptography (OpenSSL) як еталона.
#   python3 aead_cross.py gen cases.txt expected.txt seed
#   python3 aead_cross.py cmp cases.txt expected.txt ours.txt
import os, random, sys
from cryptography.hazmat.primitives.ciphers.aead import AESGCM, ChaCha20Poly1305
from cryptography.exceptions import InvalidTag

# крайні довжини: межі блоків 16 (GHASH, Poly1305) і 64 (ChaCha20), кілька КБ
EDGE = [0, 1, 2, 15, 16, 17, 31, 32, 33, 47, 48, 63, 64, 65, 79, 80, 127, 128, 129, 191, 192, 255, 256, 257,
        511, 512, 513, 1000, 1023, 1024, 1025, 2047, 2048, 4095, 4096, 4097, 5000, 8191]


def hx(b):
    return b.hex() if b else '-'


def gen(cases, expected, seed):
    rnd = random.Random(seed)
    rb = lambda n: bytes(rnd.getrandbits(8) for _ in range(n))
    lines, exp = [], []
    algs = [('c', 32), ('a', 16), ('a', 32)]
    for i in range(3000):
        alg, kl = algs[i % 3]
        key, nonce = rb(kl), rb(12)
        # довжини тексту й AAD: спершу всі крайні, далі випадкові (переважно короткі, як записи TLS)
        j = i // 3
        if j < len(EDGE):
            n = EDGE[j]
        elif rnd.random() < 0.8:
            n = rnd.randrange(0, 300)
        else:
            n = rnd.randrange(300, 6000)
        al = rnd.choice([0, 0, 5, 13, rnd.randrange(0, 40), rnd.randrange(0, 600)])
        if j < len(EDGE):
            al = EDGE[(j * 7) % len(EDGE)] % 700
        pt, aad = rb(n), rb(al)
        ctx = ChaCha20Poly1305(key) if alg == 'c' else AESGCM(key)
        ct = ctx.encrypt(nonce, pt, aad if aad else None)
        lines.append(f'S {alg} {hx(key)} {hx(nonce)} {hx(aad)} {hx(pt)}')
        exp.append(ct.hex())
        # правильне відкриття
        lines.append(f'O {alg} {hx(key)} {hx(nonce)} {hx(aad)} {hx(ct)}')
        exp.append('ok ' + pt.hex())
        # підробка: біт у шифротексті чи тезі, біт в AAD чи nonce, обрізання, додатковий байт, інший ключ
        kind = rnd.randrange(7)
        k2, n2, a2, c2 = key, nonce, aad, bytearray(ct)
        if kind == 0 or kind == 1:
            p = rnd.randrange(len(c2)) if kind == 0 else len(c2) - 1 - rnd.randrange(16)
            c2[p] ^= 1 << rnd.randrange(8)
        elif kind == 2:
            a2 = bytearray(aad) if aad else bytearray(b'\0')
            if aad:
                a2[rnd.randrange(len(a2))] ^= 1 << rnd.randrange(8)
            a2 = bytes(a2)
        elif kind == 3:
            n2 = bytearray(nonce); n2[rnd.randrange(12)] ^= 1 << rnd.randrange(8); n2 = bytes(n2)
        elif kind == 4:
            c2 = c2[:rnd.randrange(len(c2))]
        elif kind == 5:
            c2 += bytes([rnd.getrandbits(8)])
        else:
            k2 = bytearray(key); k2[rnd.randrange(kl)] ^= 1 << rnd.randrange(8); k2 = bytes(k2)
        c2 = bytes(c2)
        ctx2 = ChaCha20Poly1305(k2) if alg == 'c' else AESGCM(k2)
        try:
            r = 'ok ' + ctx2.decrypt(n2, c2, a2 if a2 else None).hex()
        except (InvalidTag, ValueError):
            r = 'fail'
        if r != 'fail':
            sys.exit('підробка пройшла в OpenSSL?')
        lines.append(f'O {alg} {hx(k2)} {hx(n2)} {hx(a2)} {hx(c2)}')
        exp.append(r)
    open(cases, 'w').write('\n'.join(lines) + '\n')
    open(expected, 'w').write('\n'.join(exp) + '\n')


def cmp(cases, expected, ours):
    c = open(cases).read().split('\n')
    e = open(expected).read().split('\n')
    o = open(ours).read().split('\n')
    if len(o) != len(e):
        print(f'рядків: наших {len(o)}, еталона {len(e)}')
    bad = [i for i in range(min(len(e), len(o))) if e[i] != o[i]]
    for i in bad[:5]:
        print(f'рядок {i + 1}: {c[i][:120]}\n   наше:   {o[i][:100]}\n   OpenSSL: {e[i][:100]}')
    if bad or len(o) != len(e):
        sys.exit(1)
    ops = [l for l in c if l]
    seal = sum(1 for l in ops if l[0] == 'S')
    fails = sum(1 for l in e if l == 'fail')
    size = sum(len(l.split(' ')[5]) // 2 for l in ops if l[0] == 'S' and l.split(' ')[5] != '-')
    print(f'{seal} запечатувань ({size // 1024} КБ), {len(ops) - seal - fails} відкриттів, {fails} підробок відхилено')


if __name__ == '__main__':
    if sys.argv[1] == 'gen':
        gen(sys.argv[2], sys.argv[3], int(sys.argv[4]))
    else:
        cmp(sys.argv[2], sys.argv[3], sys.argv[4])
