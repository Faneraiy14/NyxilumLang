/* nxhost/crypto.c - secureRandomBytes (криптостійкий генератор ОС) і
 * pbkdf2Native (PBKDF2-HMAC-SHA256), як у VirtualMachine.cs. */
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#ifdef _MSC_VER
#pragma comment(lib, "bcrypt.lib")
#endif
#else
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#endif

/* ---------- випадкові байти ОС ---------- */
static int os_random(unsigned char *buf, size_t n)
{
    if (n == 0) return 1;
#ifdef _WIN32
    return BCryptGenRandom(NULL, buf, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
#else
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd < 0) return 0;
    size_t got = 0;
    while (got < n) {
        ssize_t k = read(fd, buf + got, n - got);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) { close(fd); return 0; }
        got += (size_t)k;
    }
    close(fd);
    return 1;
#endif
}

NXH_FN(n_secureRandomBytes)
{
    (void)ud;
    int n;
    NXH_NEED(1);
    int rc = nxh_trunc(vm, argv[0], &n);
    if (rc != NYX_OK) return rc;
    if (n < 0 || n > 1048576) return nyx_raise(vm, "secureRandomBytes: n має бути від 0 до 1048576");
    unsigned char *buf = malloc(n > 0 ? (size_t)n : 1);
    if (!os_random(buf, (size_t)n)) { free(buf); return nyx_raise(vm, "secureRandomBytes: генератор ОС недоступний"); }
    NyxVal a = nyx_array_new(vm);
    for (int i = 0; i < n; i++) nyx_array_push(vm, a, nyx_number(buf[i]));
    free(buf);
    *ret = a;
    return NYX_OK;
}

/* ---------- SHA-256 ---------- */
typedef struct { uint32_t h[8]; unsigned char buf[64]; size_t len; uint64_t total; } Sha256;

static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha_block(Sha256 *s, const unsigned char *p)
{
    uint32_t w[64], a, b, c, d, e, f, g, h;
    for (int i = 0; i < 16; i++)
        w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 | (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3]; e = s->h[4]; f = s->h[5]; g = s->h[6]; h = s->h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        uint32_t t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}

static void sha_init(Sha256 *s)
{
    static const uint32_t iv[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    memcpy(s->h, iv, sizeof iv);
    s->len = 0;
    s->total = 0;
}

static void sha_update(Sha256 *s, const unsigned char *p, size_t n)
{
    s->total += n;
    while (n > 0) {
        size_t k = 64 - s->len;
        if (k > n) k = n;
        memcpy(s->buf + s->len, p, k);
        s->len += k;
        p += k;
        n -= k;
        if (s->len == 64) { sha_block(s, s->buf); s->len = 0; }
    }
}

static void sha_final(Sha256 *s, unsigned char out[32])
{
    uint64_t bits = s->total * 8;
    unsigned char pad = 0x80, z = 0, lenb[8];
    sha_update(s, &pad, 1);
    while (s->len != 56) sha_update(s, &z, 1);
    for (int i = 0; i < 8; i++) lenb[i] = (unsigned char)(bits >> (56 - 8 * i));
    sha_update(s, lenb, 8);
    for (int i = 0; i < 8; i++) {
        out[i * 4] = (unsigned char)(s->h[i] >> 24);
        out[i * 4 + 1] = (unsigned char)(s->h[i] >> 16);
        out[i * 4 + 2] = (unsigned char)(s->h[i] >> 8);
        out[i * 4 + 3] = (unsigned char)s->h[i];
    }
}

/* HMAC-SHA256 з наперед порахованими станами ipad/opad (швидко для PBKDF2) */
typedef struct { Sha256 inner, outer; } Hmac;

static void hmac_init(Hmac *m, const unsigned char *key, size_t kl)
{
    unsigned char k[64], kh[32], pad[64];
    memset(k, 0, sizeof k);
    if (kl > 64) {
        Sha256 s;
        sha_init(&s);
        sha_update(&s, key, kl);
        sha_final(&s, kh);
        memcpy(k, kh, 32);
    } else if (kl) memcpy(k, key, kl);
    for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x36;
    sha_init(&m->inner);
    sha_update(&m->inner, pad, 64);
    for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x5c;
    sha_init(&m->outer);
    sha_update(&m->outer, pad, 64);
}

static void hmac(const Hmac *m, const unsigned char *a, size_t al, const unsigned char *b, size_t bl, unsigned char out[32])
{
    Sha256 s = m->inner;
    unsigned char ih[32];
    sha_update(&s, a, al);
    if (bl) sha_update(&s, b, bl);
    sha_final(&s, ih);
    s = m->outer;
    sha_update(&s, ih, 32);
    sha_final(&s, out);
}

/* масив чисел -> байти ((byte)Convert.ToInt32(x)) */
static int to_bytes(NyxVM *vm, NyxVal v, const char *what, unsigned char **out, size_t *n)
{
    int len = nyx_array_len(v);
    if (len < 0) return nxh_raisef(vm, "pbkdf2Native: %s має бути масивом байтів", what);
    unsigned char *b = malloc(len > 0 ? (size_t)len : 1);
    for (int i = 0; i < len; i++) {
        int x;
        int rc = nxh_int32(vm, nyx_array_get(v, i), &x);
        if (rc != NYX_OK) { free(b); return rc; }
        b[i] = (unsigned char)(x & 0xFF);
    }
    *out = b;
    *n = (size_t)len;
    return NYX_OK;
}

NXH_FN(n_pbkdf2Native)
{
    (void)ud;
    NXH_NEED(4);
    /* порядок перевірок - як у C#: ітерації й довжина, потім байти */
    int iter, dklen, rc;
    if ((rc = nxh_trunc(vm, argv[2], &iter)) != NYX_OK || (rc = nxh_trunc(vm, argv[3], &dklen)) != NYX_OK) return rc;
    if (iter < 1 || iter > 10000000) return nyx_raise(vm, "pbkdf2Native: ітерацій має бути від 1 до 10000000");
    if (dklen < 1 || dklen > 1024) return nyx_raise(vm, "pbkdf2Native: довжина має бути від 1 до 1024");
    unsigned char *pw = NULL, *salt = NULL;
    size_t pl = 0, sl = 0;
    rc = to_bytes(vm, argv[0], "пароль", &pw, &pl);
    if (rc != NYX_OK) return rc;
    rc = to_bytes(vm, argv[1], "сіль", &salt, &sl);
    if (rc != NYX_OK) { free(pw); return rc; }
    Hmac m;
    hmac_init(&m, pw, pl);
    unsigned char *dk = malloc((size_t)dklen);
    for (uint32_t blk = 1, off = 0; off < (uint32_t)dklen; blk++) {
        unsigned char be[4] = { (unsigned char)(blk >> 24), (unsigned char)(blk >> 16), (unsigned char)(blk >> 8), (unsigned char)blk };
        unsigned char u[32], t[32];
        unsigned char *sb = malloc(sl + 4);
        if (sl) memcpy(sb, salt, sl);
        memcpy(sb + sl, be, 4);
        hmac(&m, sb, sl + 4, NULL, 0, u);
        free(sb);
        memcpy(t, u, 32);
        for (int i = 1; i < iter; i++) {
            hmac(&m, u, 32, NULL, 0, u);
            for (int j = 0; j < 32; j++) t[j] ^= u[j];
        }
        uint32_t k = (uint32_t)dklen - off < 32 ? (uint32_t)dklen - off : 32;
        memcpy(dk + off, t, k);
        off += k;
    }
    NyxVal a = nyx_array_new(vm);
    for (int i = 0; i < dklen; i++) nyx_array_push(vm, a, nyx_number(dk[i]));
    free(dk);
    free(pw);
    free(salt);
    *ret = a;
    return NYX_OK;
}

void nxh_register_crypto(NyxVM *vm)
{
    nyx_register(vm, "secureRandomBytes", -1, n_secureRandomBytes, NULL);
    nyx_register(vm, "pbkdf2Native", -1, n_pbkdf2Native, NULL);
}
