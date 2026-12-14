/* nxhost/deflate.c - deflate (RFC 1951): розпакування (і Deflate64, метод 9
 * ZIP) та стиснення, CRC-32. Без сторонніх бібліотек.
 *
 * Розпакування повторює правила перевірки zlib (саме нею розпаковує .NET):
 * перевантажений чи неповний код Хаффмана, повтор довжини без попередньої,
 * відстань далі початку виходу, зарезервований тип блоку - зіпсовані дані.
 * Обрізаний вхід - не помилка, а кінець (як DeflateStream у .NET: віддає,
 * що встиг розпакувати).
 *
 * Стиснення - LZ77 з ланцюжками хешів і лінивим пошуком (параметри рівня 6
 * zlib, як CompressionLevel.Optimal у .NET), для кожного блоку - найменший
 * з трьох: динамічні коди, фіксовані коди, без стиснення. Байти виходу не
 * збігаються з zlib, але це звичайний deflate, який читає будь-хто. */
#include "deflate.h"
#include <stdlib.h>
#include <string.h>

/* ---------- CRC-32 ---------- */
static const uint32_t crc_tab[256] = {
    0x00000000u, 0x77073096u, 0xEE0E612Cu, 0x990951BAu, 0x076DC419u, 0x706AF48Fu,
    0xE963A535u, 0x9E6495A3u, 0x0EDB8832u, 0x79DCB8A4u, 0xE0D5E91Eu, 0x97D2D988u,
    0x09B64C2Bu, 0x7EB17CBDu, 0xE7B82D07u, 0x90BF1D91u, 0x1DB71064u, 0x6AB020F2u,
    0xF3B97148u, 0x84BE41DEu, 0x1ADAD47Du, 0x6DDDE4EBu, 0xF4D4B551u, 0x83D385C7u,
    0x136C9856u, 0x646BA8C0u, 0xFD62F97Au, 0x8A65C9ECu, 0x14015C4Fu, 0x63066CD9u,
    0xFA0F3D63u, 0x8D080DF5u, 0x3B6E20C8u, 0x4C69105Eu, 0xD56041E4u, 0xA2677172u,
    0x3C03E4D1u, 0x4B04D447u, 0xD20D85FDu, 0xA50AB56Bu, 0x35B5A8FAu, 0x42B2986Cu,
    0xDBBBC9D6u, 0xACBCF940u, 0x32D86CE3u, 0x45DF5C75u, 0xDCD60DCFu, 0xABD13D59u,
    0x26D930ACu, 0x51DE003Au, 0xC8D75180u, 0xBFD06116u, 0x21B4F4B5u, 0x56B3C423u,
    0xCFBA9599u, 0xB8BDA50Fu, 0x2802B89Eu, 0x5F058808u, 0xC60CD9B2u, 0xB10BE924u,
    0x2F6F7C87u, 0x58684C11u, 0xC1611DABu, 0xB6662D3Du, 0x76DC4190u, 0x01DB7106u,
    0x98D220BCu, 0xEFD5102Au, 0x71B18589u, 0x06B6B51Fu, 0x9FBFE4A5u, 0xE8B8D433u,
    0x7807C9A2u, 0x0F00F934u, 0x9609A88Eu, 0xE10E9818u, 0x7F6A0DBBu, 0x086D3D2Du,
    0x91646C97u, 0xE6635C01u, 0x6B6B51F4u, 0x1C6C6162u, 0x856530D8u, 0xF262004Eu,
    0x6C0695EDu, 0x1B01A57Bu, 0x8208F4C1u, 0xF50FC457u, 0x65B0D9C6u, 0x12B7E950u,
    0x8BBEB8EAu, 0xFCB9887Cu, 0x62DD1DDFu, 0x15DA2D49u, 0x8CD37CF3u, 0xFBD44C65u,
    0x4DB26158u, 0x3AB551CEu, 0xA3BC0074u, 0xD4BB30E2u, 0x4ADFA541u, 0x3DD895D7u,
    0xA4D1C46Du, 0xD3D6F4FBu, 0x4369E96Au, 0x346ED9FCu, 0xAD678846u, 0xDA60B8D0u,
    0x44042D73u, 0x33031DE5u, 0xAA0A4C5Fu, 0xDD0D7CC9u, 0x5005713Cu, 0x270241AAu,
    0xBE0B1010u, 0xC90C2086u, 0x5768B525u, 0x206F85B3u, 0xB966D409u, 0xCE61E49Fu,
    0x5EDEF90Eu, 0x29D9C998u, 0xB0D09822u, 0xC7D7A8B4u, 0x59B33D17u, 0x2EB40D81u,
    0xB7BD5C3Bu, 0xC0BA6CADu, 0xEDB88320u, 0x9ABFB3B6u, 0x03B6E20Cu, 0x74B1D29Au,
    0xEAD54739u, 0x9DD277AFu, 0x04DB2615u, 0x73DC1683u, 0xE3630B12u, 0x94643B84u,
    0x0D6D6A3Eu, 0x7A6A5AA8u, 0xE40ECF0Bu, 0x9309FF9Du, 0x0A00AE27u, 0x7D079EB1u,
    0xF00F9344u, 0x8708A3D2u, 0x1E01F268u, 0x6906C2FEu, 0xF762575Du, 0x806567CBu,
    0x196C3671u, 0x6E6B06E7u, 0xFED41B76u, 0x89D32BE0u, 0x10DA7A5Au, 0x67DD4ACCu,
    0xF9B9DF6Fu, 0x8EBEEFF9u, 0x17B7BE43u, 0x60B08ED5u, 0xD6D6A3E8u, 0xA1D1937Eu,
    0x38D8C2C4u, 0x4FDFF252u, 0xD1BB67F1u, 0xA6BC5767u, 0x3FB506DDu, 0x48B2364Bu,
    0xD80D2BDAu, 0xAF0A1B4Cu, 0x36034AF6u, 0x41047A60u, 0xDF60EFC3u, 0xA867DF55u,
    0x316E8EEFu, 0x4669BE79u, 0xCB61B38Cu, 0xBC66831Au, 0x256FD2A0u, 0x5268E236u,
    0xCC0C7795u, 0xBB0B4703u, 0x220216B9u, 0x5505262Fu, 0xC5BA3BBEu, 0xB2BD0B28u,
    0x2BB45A92u, 0x5CB36A04u, 0xC2D7FFA7u, 0xB5D0CF31u, 0x2CD99E8Bu, 0x5BDEAE1Du,
    0x9B64C2B0u, 0xEC63F226u, 0x756AA39Cu, 0x026D930Au, 0x9C0906A9u, 0xEB0E363Fu,
    0x72076785u, 0x05005713u, 0x95BF4A82u, 0xE2B87A14u, 0x7BB12BAEu, 0x0CB61B38u,
    0x92D28E9Bu, 0xE5D5BE0Du, 0x7CDCEFB7u, 0x0BDBDF21u, 0x86D3D2D4u, 0xF1D4E242u,
    0x68DDB3F8u, 0x1FDA836Eu, 0x81BE16CDu, 0xF6B9265Bu, 0x6FB077E1u, 0x18B74777u,
    0x88085AE6u, 0xFF0F6A70u, 0x66063BCAu, 0x11010B5Cu, 0x8F659EFFu, 0xF862AE69u,
    0x616BFFD3u, 0x166CCF45u, 0xA00AE278u, 0xD70DD2EEu, 0x4E048354u, 0x3903B3C2u,
    0xA7672661u, 0xD06016F7u, 0x4969474Du, 0x3E6E77DBu, 0xAED16A4Au, 0xD9D65ADCu,
    0x40DF0B66u, 0x37D83BF0u, 0xA9BCAE53u, 0xDEBB9EC5u, 0x47B2CF7Fu, 0x30B5FFE9u,
    0xBDBDF21Cu, 0xCABAC28Au, 0x53B39330u, 0x24B4A3A6u, 0xBAD03605u, 0xCDD70693u,
    0x54DE5729u, 0x23D967BFu, 0xB3667A2Eu, 0xC4614AB8u, 0x5D681B02u, 0x2A6F2B94u,
    0xB40BBE37u, 0xC30C8EA1u, 0x5A05DF1Bu, 0x2D02EF8Du
};

uint32_t zip_crc32(uint32_t crc, const void *data, size_t n)
{
    const unsigned char *p = data;
    crc = ~crc;
    while (n--) crc = crc_tab[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

/* ---------- спільні таблиці ---------- */
static const uint16_t len_base[29] = {
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
    35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const uint8_t len_extra[29] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
    3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const uint32_t dist_base[32] = {
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
    257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577,
    32769, 49153 };
static const uint8_t dist_extra[32] = {
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
    7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13, 14, 14 };
static const uint8_t cl_order[19] = {
    16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };

static unsigned rev_bits(unsigned v, int n)
{
    unsigned r = 0;
    while (n--) { r = (r << 1) | (v & 1); v >>= 1; }
    return r;
}

/* ==================== Розпакування ==================== */
#define WSIZE 65536u            /* вікно: 64 КБ вистачає і для Deflate64 */
#define WMASK (WSIZE - 1)

typedef struct {
    uint16_t *t;   /* запис: (символ << 4) | довжина; 0 - нема такого коду */
    int bits;      /* таблиця на 1 << bits записів */
} Huff;

typedef struct {
    deflate_read_fn rd;
    deflate_write_fn wr;
    void *ctx;
    unsigned char in[16384];
    size_t in_pos, in_len;
    size_t in_total;       /* скільки байтів віддав rd */
    int in_eof;
    uint64_t bitbuf;
    int bitcnt;
    unsigned char win[WSIZE];
    size_t wpos, wflush;
    uint64_t total;            /* скільки байтів уже розпаковано */
    int status;                /* INF_STOP / INF_IO - зупинитись */
    uint16_t lit_t[1 << 15], dist_t[1 << 15], cl_t[1 << 7];
    Huff lit, dist, cl;
} Inf;

static void inf_refill(Inf *s)
{
    while (s->bitcnt <= 56) {
        if (s->in_pos == s->in_len) {
            if (s->in_eof) return;
            long n = s->rd(s->ctx, s->in, sizeof s->in);
            if (n <= 0) {
                if (n < 0) s->status = INF_IO;
                s->in_eof = 1;
                return;
            }
            s->in_len = (size_t)n;
            s->in_pos = 0;
            s->in_total += (size_t)n;
        }
        s->bitbuf |= (uint64_t)s->in[s->in_pos++] << s->bitcnt;
        s->bitcnt += 8;
    }
}

/* 1 - є n бітів */
static int inf_need(Inf *s, int n)
{
    if (s->bitcnt < n) inf_refill(s);
    return s->bitcnt >= n;
}

static unsigned inf_bits(Inf *s, int n)
{
    unsigned v = (unsigned)(s->bitbuf & ((1ull << n) - 1));
    s->bitbuf >>= n;
    s->bitcnt -= n;
    return v;
}

/* kind 0 - коди довжин (неповний набір заборонено), 1 - літерали/відстані
 * (неповний дозволено лише для єдиного коду довжини 1) - правила zlib. */
static int huff_build(Huff *h, uint16_t *storage, const uint8_t *lens, int n, int kind)
{
    int count[16] = { 0 }, next[16];
    int maxl = 0;
    for (int i = 0; i < n; i++) count[lens[i]]++;
    count[0] = 0;
    for (int l = 1; l < 16; l++) if (count[l]) maxl = l;
    h->t = storage;
    if (maxl == 0) {   /* жодного коду: будь-яке звертання - помилка */
        h->bits = 1;
        storage[0] = storage[1] = 0;
        return 0;
    }
    int left = 1;
    for (int l = 1; l < 16; l++) {
        left <<= 1;
        left -= count[l];
        if (left < 0) return -1;            /* перевантажений */
    }
    if (left > 0 && (kind == 0 || maxl != 1)) return -1;   /* неповний */
    int code = 0;
    next[0] = 0;
    for (int l = 1; l < 16; l++) {
        code = (code + count[l - 1]) << 1;
        next[l] = code;
    }
    size_t size = (size_t)1 << maxl;
    memset(storage, 0, size * sizeof(uint16_t));
    for (int i = 0; i < n; i++) {
        int l = lens[i];
        if (!l) continue;
        unsigned r = rev_bits((unsigned)next[l]++, l);
        for (size_t j = r; j < size; j += (size_t)1 << l)
            storage[j] = (uint16_t)((i << 4) | l);
    }
    h->bits = maxl;
    return 0;
}

/* символ або -INF_EOF / -INF_DATA */
static int inf_decode(Inf *s, const Huff *h)
{
    inf_need(s, h->bits);
    unsigned e = h->t[s->bitbuf & ((1u << h->bits) - 1)];
    if (!e) return s->bitcnt >= h->bits ? -INF_DATA : -INF_EOF;
    int l = (int)(e & 15);
    if (l > s->bitcnt) return -INF_EOF;
    s->bitbuf >>= l;
    s->bitcnt -= l;
    return (int)(e >> 4);
}

static void inf_flush(Inf *s)
{
    if (s->status || s->wpos == s->wflush) { s->wflush = s->wpos; return; }
    int r = s->wr(s->ctx, s->win + s->wflush, s->wpos - s->wflush);
    if (r < 0) s->status = INF_IO;
    else if (r > 0) s->status = INF_STOP;
    s->wflush = s->wpos;
}

static void inf_put(Inf *s, unsigned char b)
{
    s->win[s->wpos++] = b;
    s->total++;
    if (s->wpos == WSIZE) {
        inf_flush(s);
        s->wpos = s->wflush = 0;
    }
}

static int inf_block(Inf *s, int d64)
{
    for (;;) {
        int sym = inf_decode(s, &s->lit);
        if (sym < 0) return -sym;
        if (sym < 256) {
            inf_put(s, (unsigned char)sym);
            if (s->status) return s->status;
            continue;
        }
        if (sym == 256) return INF_OK;
        sym -= 257;
        if (sym >= 29) return INF_DATA;
        unsigned len;
        if (d64 && sym == 28) {
            if (!inf_need(s, 16)) return INF_EOF;
            len = 3 + inf_bits(s, 16);
        } else {
            int eb = len_extra[sym];
            if (!inf_need(s, eb)) return INF_EOF;
            len = len_base[sym] + inf_bits(s, eb);
        }
        int ds = inf_decode(s, &s->dist);
        if (ds < 0) return -ds;
        if (ds >= (d64 ? 32 : 30)) return INF_DATA;
        int eb = dist_extra[ds];
        if (!inf_need(s, eb)) return INF_EOF;
        uint32_t dist = dist_base[ds] + inf_bits(s, eb);
        if (dist > s->total) return INF_DATA;   /* далі початку виходу */
        while (len--) {
            inf_put(s, s->win[(s->wpos - dist) & WMASK]);
            if (s->status) return s->status;
        }
    }
}

static int inf_stored(Inf *s)
{
    inf_bits(s, s->bitcnt & 7);   /* до межі байта */
    if (!inf_need(s, 32)) return INF_EOF;
    unsigned len = inf_bits(s, 16), nlen = inf_bits(s, 16);
    if (len != (~nlen & 0xFFFFu)) return INF_DATA;
    while (len--) {
        if (!inf_need(s, 8)) return INF_EOF;
        inf_put(s, (unsigned char)inf_bits(s, 8));
        if (s->status) return s->status;
    }
    return INF_OK;
}

static int inf_dynamic(Inf *s, int d64)
{
    uint8_t lens[320], cl[19];
    if (!inf_need(s, 14)) return INF_EOF;
    int hlit = (int)inf_bits(s, 5) + 257, hdist = (int)inf_bits(s, 5) + 1, hclen = (int)inf_bits(s, 4) + 4;
    if (d64 ? (hlit > 288 || hdist > 32) : (hlit > 286 || hdist > 30)) return INF_DATA;
    memset(cl, 0, sizeof cl);
    for (int i = 0; i < hclen; i++) {
        if (!inf_need(s, 3)) return INF_EOF;
        cl[cl_order[i]] = (uint8_t)inf_bits(s, 3);
    }
    if (huff_build(&s->cl, s->cl_t, cl, 19, 0) != 0) return INF_DATA;
    int total = hlit + hdist, i = 0;
    while (i < total) {
        int sym = inf_decode(s, &s->cl);
        if (sym < 0) return -sym;
        if (sym < 16) { lens[i++] = (uint8_t)sym; continue; }
        int rep;
        uint8_t v = 0;
        if (sym == 16) {
            if (i == 0) return INF_DATA;
            if (!inf_need(s, 2)) return INF_EOF;
            rep = 3 + (int)inf_bits(s, 2);
            v = lens[i - 1];
        } else if (sym == 17) {
            if (!inf_need(s, 3)) return INF_EOF;
            rep = 3 + (int)inf_bits(s, 3);
        } else {
            if (!inf_need(s, 7)) return INF_EOF;
            rep = 11 + (int)inf_bits(s, 7);
        }
        if (i + rep > total) return INF_DATA;
        while (rep--) lens[i++] = v;
    }
    if (lens[256] == 0) return INF_DATA;   /* нема коду кінця блоку */
    if (huff_build(&s->lit, s->lit_t, lens, hlit, 1) != 0) return INF_DATA;
    if (huff_build(&s->dist, s->dist_t, lens + hlit, hdist, 1) != 0) return INF_DATA;
    return inf_block(s, d64);
}

static int inf_fixed(Inf *s, int d64)
{
    uint8_t lens[288 + 32];
    int i = 0;
    for (; i < 144; i++) lens[i] = 8;
    for (; i < 256; i++) lens[i] = 9;
    for (; i < 280; i++) lens[i] = 7;
    for (; i < 288; i++) lens[i] = 8;
    for (; i < 320; i++) lens[i] = 5;
    huff_build(&s->lit, s->lit_t, lens, 288, 1);
    huff_build(&s->dist, s->dist_t, lens + 288, 32, 1);
    return inf_block(s, d64);
}

int deflate_inflate_used(int deflate64, deflate_read_fn rd, deflate_write_fn wr, void *ctx, size_t *used)
{
    Inf *s = malloc(sizeof *s);
    if (!s) return INF_MEM;
    s->rd = rd;
    s->wr = wr;
    s->ctx = ctx;
    s->in_pos = s->in_len = 0;
    s->in_total = 0;
    s->in_eof = 0;
    s->bitbuf = 0;
    s->bitcnt = 0;
    s->wpos = s->wflush = 0;
    s->total = 0;
    s->status = 0;
    int rc, final;
    do {
        if (!inf_need(s, 3)) { rc = INF_EOF; break; }
        final = (int)inf_bits(s, 1);
        int type = (int)inf_bits(s, 2);
        if (type == 0) rc = inf_stored(s);
        else if (type == 1) rc = inf_fixed(s, deflate64);
        else if (type == 2) rc = inf_dynamic(s, deflate64);
        else rc = INF_DATA;
        if (rc == INF_OK && s->status) rc = s->status;
    } while (rc == INF_OK && !final);
    if (rc != INF_STOP && rc != INF_IO) inf_flush(s);
    if ((rc == INF_OK || rc == INF_EOF) && s->status) rc = s->status;
    if (used) *used = s->in_total - (s->in_len - s->in_pos) - (size_t)(s->bitcnt / 8);
    free(s);
    return rc;
}

int deflate_inflate(int deflate64, deflate_read_fn rd, deflate_write_fn wr, void *ctx)
{
    return deflate_inflate_used(deflate64, rd, wr, ctx, NULL);
}

/* ==================== Стиснення ==================== */
#define D_WIN 32768
#define D_SEG (256 * 1024)
#define D_BUF (D_WIN + D_SEG)
#define D_HBITS 15
#define D_MAXCHAIN 128
#define D_GOOD 8
#define D_NICE 128
#define D_LAZY 16
#define D_TOOFAR 4096
#define D_BLOCK 16384           /* символів у блоці */

typedef struct {
    deflate_read_fn rd;
    deflate_write_fn wr;
    void *ctx;
    int err;
    unsigned char *buf;
    int32_t *head, *prev;
    uint16_t *s_lit;            /* літера або довжина збігу */
    uint16_t *s_dist;           /* 0 - літера */
    int nsym;
    size_t blk_start, covered;  /* сирі байти блоку: [blk_start, covered) */
    unsigned char out[65536 + 64];
    size_t olen;
    uint64_t bitbuf;
    int bitcnt;
    uint8_t len_code[259];      /* довжина -> код 0..28 */
    uint8_t dist_code[512];     /* відстань -> код 0..29 */
} Enc;

static void enc_out_flush(Enc *e)
{
    if (e->olen && !e->err && e->wr(e->ctx, e->out, e->olen) != 0) e->err = -1;
    e->olen = 0;
}

static void put_bits(Enc *e, unsigned v, int n)
{
    e->bitbuf |= (uint64_t)v << e->bitcnt;
    e->bitcnt += n;
    while (e->bitcnt >= 8) {
        e->out[e->olen++] = (unsigned char)e->bitbuf;
        e->bitbuf >>= 8;
        e->bitcnt -= 8;
    }
    if (e->olen >= 65536) enc_out_flush(e);
}

static void align_byte(Enc *e)
{
    if (e->bitcnt & 7) put_bits(e, 0, 8 - (e->bitcnt & 7));
}

static int dcode(const Enc *e, unsigned dist)
{
    return dist <= 256 ? e->dist_code[dist - 1] : e->dist_code[256 + ((dist - 1) >> 7)];
}

typedef struct { uint32_t f; int sym; } FS;

static int fs_cmp(const void *a, const void *b)
{
    const FS *x = a, *y = b;
    if (x->f != y->f) return x->f < y->f ? -1 : 1;
    return x->sym - y->sym;
}

/* Довжини кодів Хаффмана для частот freq (n <= 286), не довші за limit. */
static void build_lengths(const uint32_t *freq, int n, int limit, uint8_t *lens)
{
    FS leaves[288];
    int m = 0;
    memset(lens, 0, (size_t)n);
    for (int i = 0; i < n; i++) if (freq[i]) { leaves[m].f = freq[i]; leaves[m].sym = i; m++; }
    if (m == 0) return;
    if (m == 1) { lens[leaves[0].sym] = 1; return; }
    qsort(leaves, (size_t)m, sizeof leaves[0], fs_cmp);
    /* дві черги: листки (уже впорядковані) і внутрішні вузли (зростають самі) */
    uint64_t nf[2 * 288];
    int parent[2 * 288];
    int depth[2 * 288];
    for (int i = 0; i < m; i++) nf[i] = leaves[i].f;
    int li = 0, ni = m, nn = m;
    while (nn < 2 * m - 1) {
        int pick[2];
        for (int k = 0; k < 2; k++) {
            if (li < m && (ni >= nn || nf[li] <= nf[ni])) pick[k] = li++;
            else pick[k] = ni++;
        }
        nf[nn] = nf[pick[0]] + nf[pick[1]];
        parent[pick[0]] = parent[pick[1]] = nn;
        nn++;
    }
    depth[nn - 1] = 0;
    for (int i = nn - 2; i >= 0; i--) depth[i] = depth[parent[i]] + 1;
    int num[64] = { 0 };
    for (int i = 0; i < m; i++) num[depth[i] < 63 ? depth[i] : 63]++;
    for (int i = limit + 1; i < 64; i++) { num[limit] += num[i]; num[i] = 0; }
    uint32_t total = 0;
    for (int i = limit; i > 0; i--) total += (uint32_t)num[i] << (limit - i);
    while (total != (1u << limit)) {
        num[limit]--;
        for (int i = limit - 1; i > 0; i--)
            if (num[i]) { num[i]--; num[i + 1] += 2; break; }
        total--;
    }
    /* найрідші листки - найдовші коди */
    int idx = 0;
    for (int l = limit; l > 0; l--)
        for (int k = 0; k < num[l]; k++) lens[leaves[idx++].sym] = (uint8_t)l;
}

static void make_codes(const uint8_t *lens, int n, uint16_t *codes)
{
    int count[16] = { 0 }, next[16];
    for (int i = 0; i < n; i++) count[lens[i]]++;
    count[0] = 0;
    int code = 0;
    next[0] = 0;
    for (int l = 1; l < 16; l++) { code = (code + count[l - 1]) << 1; next[l] = code; }
    for (int i = 0; i < n; i++)
        codes[i] = lens[i] ? (uint16_t)rev_bits((unsigned)next[lens[i]]++, lens[i]) : 0;
}

static void write_stored(Enc *e, const unsigned char *p, size_t n, int final)
{
    do {
        size_t k = n > 65535 ? 65535 : n;
        n -= k;
        put_bits(e, (final && n == 0) ? 1 : 0, 1);
        put_bits(e, 0, 2);
        align_byte(e);
        put_bits(e, (unsigned)k, 16);
        put_bits(e, (unsigned)(~k & 0xFFFF), 16);
        for (size_t i = 0; i < k; i++) put_bits(e, p[i], 8);
        p += k;
    } while (n > 0);
}

static void flush_block(Enc *e, int final)
{
    uint32_t fl[286] = { 0 }, fd[30] = { 0 };
    for (int i = 0; i < e->nsym; i++) {
        if (e->s_dist[i] == 0) fl[e->s_lit[i]]++;
        else { fl[257 + e->len_code[e->s_lit[i]]]++; fd[dcode(e, e->s_dist[i])]++; }
    }
    fl[256] = 1;

    /* ціна фіксованих кодів */
    uint64_t fixed_bits = 3;
    for (int i = 0; i < 286; i++) {
        if (!fl[i]) continue;
        int l = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        fixed_bits += (uint64_t)fl[i] * (unsigned)(l + (i > 256 ? len_extra[i - 257] : 0));
    }
    for (int i = 0; i < 30; i++) fixed_bits += (uint64_t)fd[i] * (5u + dist_extra[i]);

    /* динамічні: не менше двох кодів у кожному дереві - повний набір */
    uint32_t bl[286], bd[30];
    memcpy(bl, fl, sizeof bl);
    memcpy(bd, fd, sizeof bd);
    int nl = 0, nd = 0;
    for (int i = 0; i < 286; i++) nl += bl[i] != 0;
    for (int i = 0; i < 30; i++) nd += bd[i] != 0;
    if (nl < 2) bl[0] = 1;                      /* лише кінець блоку */
    if (nd == 0) bd[0] = bd[1] = 1;
    else if (nd == 1) bd[bd[0] ? 1 : 0] = 1;
    uint8_t ll[286], dl[30];
    build_lengths(bl, 286, 15, ll);
    build_lengths(bd, 30, 15, dl);
    int hlit = 286, hdist = 30;
    while (hlit > 257 && !ll[hlit - 1]) hlit--;
    while (hdist > 1 && !dl[hdist - 1]) hdist--;
    /* RLE довжин кодами 16/17/18 */
    uint8_t seq[316], rl_sym[316], rl_ext[316];
    int nseq = 0, nrl = 0;
    for (int i = 0; i < hlit; i++) seq[nseq++] = ll[i];
    for (int i = 0; i < hdist; i++) seq[nseq++] = dl[i];
    uint32_t fc[19] = { 0 };
    for (int i = 0; i < nseq;) {
        int v = seq[i], run = 1;
        while (i + run < nseq && seq[i + run] == v) run++;
        if (v == 0 && run >= 3) {
            int r = run > 138 ? 138 : run;
            if (r >= 11) { rl_sym[nrl] = 18; rl_ext[nrl++] = (uint8_t)(r - 11); }
            else { rl_sym[nrl] = 17; rl_ext[nrl++] = (uint8_t)(r - 3); }
            i += r;
        } else if (v != 0 && run >= 4) {
            rl_sym[nrl] = (uint8_t)v; rl_ext[nrl++] = 0;
            int r = run - 1 > 6 ? 6 : run - 1;
            rl_sym[nrl] = 16; rl_ext[nrl++] = (uint8_t)(r - 3);
            i += 1 + r;
        } else {
            rl_sym[nrl] = (uint8_t)v; rl_ext[nrl++] = 0;
            i++;
        }
    }
    for (int i = 0; i < nrl; i++) fc[rl_sym[i]]++;
    uint8_t cl[19];
    build_lengths(fc, 19, 7, cl);
    int hclen = 19;
    while (hclen > 4 && !cl[cl_order[hclen - 1]]) hclen--;
    uint64_t dyn_bits = 3 + 14 + 3u * (unsigned)hclen;
    for (int i = 0; i < nrl; i++)
        dyn_bits += cl[rl_sym[i]] + (rl_sym[i] == 16 ? 2u : rl_sym[i] == 17 ? 3u : rl_sym[i] == 18 ? 7u : 0u);
    for (int i = 0; i < 286; i++)
        if (fl[i]) dyn_bits += (uint64_t)fl[i] * (unsigned)(ll[i] + (i > 256 ? len_extra[i - 257] : 0));
    for (int i = 0; i < 30; i++)
        if (fd[i]) dyn_bits += (uint64_t)fd[i] * (unsigned)(dl[i] + dist_extra[i]);

    size_t raw = e->covered - e->blk_start;
    uint64_t stored_bits = (uint64_t)(raw / 65535 + 1) * 42 + 8 * (uint64_t)raw;

    if (stored_bits <= fixed_bits && stored_bits <= dyn_bits) {
        write_stored(e, e->buf + e->blk_start, raw, final);
    } else {
        uint16_t lc[288], dc[32];
        const uint8_t *L, *D;
        uint8_t fll[288], fdl[32];
        if (fixed_bits <= dyn_bits) {
            int i = 0;
            for (; i < 144; i++) fll[i] = 8;
            for (; i < 256; i++) fll[i] = 9;
            for (; i < 280; i++) fll[i] = 7;
            for (; i < 288; i++) fll[i] = 8;
            for (i = 0; i < 32; i++) fdl[i] = 5;
            make_codes(fll, 288, lc);
            make_codes(fdl, 32, dc);
            L = fll;
            D = fdl;
            put_bits(e, final ? 1 : 0, 1);
            put_bits(e, 1, 2);
        } else {
            uint16_t cc[19];
            make_codes(ll, 286, lc);
            make_codes(dl, 30, dc);
            make_codes(cl, 19, cc);
            L = ll;
            D = dl;
            put_bits(e, final ? 1 : 0, 1);
            put_bits(e, 2, 2);
            put_bits(e, (unsigned)(hlit - 257), 5);
            put_bits(e, (unsigned)(hdist - 1), 5);
            put_bits(e, (unsigned)(hclen - 4), 4);
            for (int i = 0; i < hclen; i++) put_bits(e, cl[cl_order[i]], 3);
            for (int i = 0; i < nrl; i++) {
                int s = rl_sym[i];
                put_bits(e, cc[s], cl[s]);
                if (s == 16) put_bits(e, rl_ext[i], 2);
                else if (s == 17) put_bits(e, rl_ext[i], 3);
                else if (s == 18) put_bits(e, rl_ext[i], 7);
            }
        }
        for (int i = 0; i < e->nsym; i++) {
            if (e->s_dist[i] == 0) {
                int c = e->s_lit[i];
                put_bits(e, lc[c], L[c]);
            } else {
                unsigned len = e->s_lit[i], dist = e->s_dist[i];
                int c = e->len_code[len];
                put_bits(e, lc[257 + c], L[257 + c]);
                if (len_extra[c]) put_bits(e, len - len_base[c], len_extra[c]);
                int d = dcode(e, dist);
                put_bits(e, dc[d], D[d]);
                if (dist_extra[d]) put_bits(e, dist - dist_base[d], dist_extra[d]);
            }
        }
        put_bits(e, lc[256], L[256]);
    }
    e->nsym = 0;
    e->blk_start = e->covered;
}

static uint32_t hash3(const unsigned char *p)
{
    uint32_t v = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
    return (v * 2654435761u) >> (32 - D_HBITS);
}

/* Вставити позицію p у ланцюжки; повертає попередню голову. */
static int32_t insert_pos(Enc *e, size_t p)
{
    uint32_t h = hash3(e->buf + p);
    int32_t old = e->head[h];
    e->prev[p] = old;
    e->head[h] = (int32_t)p;
    return old;
}

static int longest_match(Enc *e, size_t p, size_t end, int32_t cur, int prev_len, unsigned *dist)
{
    int chain = D_MAXCHAIN;
    if (prev_len >= D_GOOD) chain >>= 2;
    int best = prev_len;
    size_t maxlen = end - p;
    if (maxlen > 258) maxlen = 258;
    if ((size_t)best >= maxlen) return 0;
    const unsigned char *s = e->buf + p;
    while (cur >= 0 && chain-- > 0) {
        size_t m = (size_t)cur;
        if (p - m > D_WIN) break;
        const unsigned char *t = e->buf + m;
        if (t[best] == s[best] && t[0] == s[0] && t[1] == s[1]) {
            size_t l = 2;
            while (l < maxlen && t[l] == s[l]) l++;
            if ((int)l > best) {
                best = (int)l;
                *dist = (unsigned)(p - m);
                if (l >= D_NICE || l >= maxlen) break;
            }
        }
        cur = e->prev[m];
    }
    return best > prev_len ? best : 0;
}

static void emit_lit(Enc *e, unsigned char c)
{
    e->s_lit[e->nsym] = c;
    e->s_dist[e->nsym++] = 0;
    e->covered++;
}

static void emit_match(Enc *e, unsigned len, unsigned dist)
{
    e->s_lit[e->nsym] = (uint16_t)len;
    e->s_dist[e->nsym++] = (uint16_t)dist;
    e->covered += len;
}

/* Сегмент buf[hist, end): усі символи й блоки; final - останній. */
static void compress_segment(Enc *e, size_t hist, size_t end, int final)
{
    for (size_t i = 0; i < ((size_t)1 << D_HBITS); i++) e->head[i] = -1;
    for (size_t p = 0; p < hist && p + 2 < end; p++) insert_pos(e, p);
    e->blk_start = e->covered = hist;
    size_t p = hist;
    int prev_len = 2, have_prev = 0;
    unsigned prev_dist = 0;
    while (p < end) {
        int cur_len = 2;
        unsigned cur_dist = 0;
        if (p + 2 < end) {
            int32_t h = insert_pos(e, p);
            if (prev_len < D_LAZY) {
                int l = longest_match(e, p, end, h, prev_len > 2 ? prev_len : 2, &cur_dist);
                if (l >= 3) cur_len = l;
                if (cur_len == 3 && cur_dist > D_TOOFAR) cur_len = 2;
            }
        }
        if (prev_len >= 3 && cur_len <= prev_len) {
            /* збіг з попередньої позиції p-1 кращий */
            emit_match(e, (unsigned)prev_len, prev_dist);
            size_t stop = p - 1 + (size_t)prev_len;
            for (size_t q = p + 1; q < stop; q++)
                if (q + 2 < end) insert_pos(e, q);
            p = stop;
            have_prev = 0;
            prev_len = 2;
        } else if (have_prev) {
            emit_lit(e, e->buf[p - 1]);
            prev_len = cur_len;
            prev_dist = cur_dist;
            p++;
        } else {
            have_prev = 1;
            prev_len = cur_len;
            prev_dist = cur_dist;
            p++;
        }
        if (e->nsym >= D_BLOCK - 2) flush_block(e, 0);
        if (e->err) return;
    }
    if (have_prev) emit_lit(e, e->buf[p - 1]);
    if (e->nsym > 0 || final) flush_block(e, final);
}

static long read_full(Enc *e, unsigned char *p, size_t cap)
{
    size_t got = 0;
    while (got < cap) {
        long n = e->rd(e->ctx, p + got, cap - got);
        if (n < 0) return -1;
        if (n == 0) break;
        got += (size_t)n;
    }
    return (long)got;
}

int deflate_compress(deflate_read_fn rd, deflate_write_fn wr, void *ctx)
{
    Enc *e = calloc(1, sizeof *e);
    if (!e) return -1;
    e->rd = rd;
    e->wr = wr;
    e->ctx = ctx;
    e->buf = malloc(D_BUF);
    e->head = malloc(sizeof(int32_t) << D_HBITS);
    e->prev = malloc(sizeof(int32_t) * D_BUF);
    e->s_lit = malloc(sizeof(uint16_t) * D_BLOCK);
    e->s_dist = malloc(sizeof(uint16_t) * D_BLOCK);
    int rc = 0;
    if (!e->buf || !e->head || !e->prev || !e->s_lit || !e->s_dist) rc = -1;
    if (rc == 0) {
        for (int c = 0; c < 29; c++)
            for (unsigned l = len_base[c]; l < (c == 28 ? 259u : len_base[c + 1]); l++) e->len_code[l] = (uint8_t)c;
        e->len_code[258] = 28;
        for (int c = 0; c < 30; c++) {
            for (uint32_t d = dist_base[c]; d < dist_base[c] + (1u << dist_extra[c]); d++) {
                if (d <= 256) e->dist_code[d - 1] = (uint8_t)c;
                else e->dist_code[256 + ((d - 1) >> 7)] = (uint8_t)c;
            }
        }
        size_t hist = 0;
        for (;;) {
            long n = read_full(e, e->buf + hist, D_SEG);
            if (n < 0) { rc = -1; break; }
            int final = (size_t)n < D_SEG;
            if (n == 0) {
                /* порожній останній блок: фіксовані коди, лише кінець блоку */
                put_bits(e, 1, 1);
                put_bits(e, 1, 2);
                put_bits(e, 0, 7);
            } else {
                compress_segment(e, hist, hist + (size_t)n, final);
            }
            if (e->err) break;
            if (final || n == 0) break;
            size_t end = hist + (size_t)n, keep = end < D_WIN ? end : D_WIN;
            memmove(e->buf, e->buf + end - keep, keep);
            hist = keep;
        }
        align_byte(e);
        enc_out_flush(e);
        if (e->err) rc = -1;
    }
    free(e->buf);
    free(e->head);
    free(e->prev);
    free(e->s_lit);
    free(e->s_dist);
    free(e);
    return rc;
}
