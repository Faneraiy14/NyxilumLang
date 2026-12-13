# Незалежна SipHash-c-d на Python - еталон для 42_siphash.expected (python3 siphash_ref.py > 42_siphash.expected
# з двома рядками true в кінці). Перевірка самої еталонної: 2-4 над 15 байтами = a129ca6149be45e5 (стаття).
M = (1 << 64) - 1
def rotl(x, b): return ((x << b) | (x >> (64 - b))) & M
def rnd(v):
    v0, v1, v2, v3 = v
    v0 = (v0 + v1) & M; v1 = rotl(v1, 13); v1 ^= v0; v0 = rotl(v0, 32)
    v2 = (v2 + v3) & M; v3 = rotl(v3, 16); v3 ^= v2
    v0 = (v0 + v3) & M; v3 = rotl(v3, 21); v3 ^= v0
    v2 = (v2 + v1) & M; v1 = rotl(v1, 17); v1 ^= v2; v2 = rotl(v2, 32)
    return [v0, v1, v2, v3]
def sip(k, m, c, d):
    k0 = int.from_bytes(k[:8], "little"); k1 = int.from_bytes(k[8:], "little")
    v = [k0 ^ 0x736f6d6570736575, k1 ^ 0x646f72616e646f6d, k0 ^ 0x6c7967656e657261, k1 ^ 0x7465646279746573]
    n = len(m); full = n - n % 8
    blocks = [int.from_bytes(m[i:i + 8], "little") for i in range(0, full, 8)]
    blocks.append(int.from_bytes(m[full:], "little") | ((n & 255) << 56))
    for b in blocks:
        v[3] ^= b
        for _ in range(c): v = rnd(v)
        v[0] ^= b
    v[2] ^= 0xff
    for _ in range(d): v = rnd(v)
    return v[0] ^ v[1] ^ v[2] ^ v[3]
key = bytes(range(16)); msg = bytes(range(64))
assert sip(key, msg[:15], 2, 4) == 0xa129ca6149be45e5
for n in [0, 1, 7, 8, 9, 15, 16, 63]:
    print("2-4 %d %016x  1-3 %016x" % (n, sip(key, msg[:n], 2, 4), sip(key, msg[:n], 1, 3)))
print("True"); print("True")
