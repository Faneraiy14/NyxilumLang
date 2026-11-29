/* nxhost/db.c - NyxilumDb для nx-next: вбудоване сховище ключ-значення з
 * журналом (WAL), порт C#-бібліотеки NyxilumDb (NyxilumDb.cs, теки Storage)
 * з тим самим форматом файлів і тією самою поведінкою відновлення.
 *
 * База - тека з файлами:
 *   nyxilumdb.wal  - журнал: "AWAL" + версія u16 + резерв u16, далі кадри
 *                    [довжина u32][crc32c u32][op u8][0][keyLen u32][ключ][valLen u32][значення]
 *                    (op 1 - запис, інше - видалення; числа little-endian);
 *   nyxilumdb.snap - знімок: "ASNP" + версія + резерв, кадри
 *                    [довжина u32][crc32c u32][keyLen u32][ключ][valLen u32][значення],
 *                    наприкінці [кількість u64][crc32c цих 8 байтів];
 *   nyxilumdb.snap.tmp - лише під час компакції.
 * Відкриття: знімок (без цілого футера, з хибною crc чи кількістю - знімка
 * «нема»), потім журнал до першого обірваного чи зіпсованого кадру; хвіст
 * після нього обрізається ДО дописування. Компакція: знімок у .tmp + fsync,
 * перейменування поверх .snap, журнал - до заголовка. Компакція - коли
 * журнал > 4 МБ (і при відкритті), і при dbClose, якщо журнал не порожній.
 * Кожен запис у журнал - з fsync (FsyncMode.Always).
 *
 * Ключі впорядковані порядково за UTF-16 (StringComparer.Ordinal), як
 * SortedDictionary у C#. Значення - рядки (UTF-8 у файлі). Тексти помилок -
 * як у C#. */
#include "host.h"
#include "db.h"
#include "db_zip_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif

#define SNAP_NAME "nyxilumdb.snap"
#define SNAP_TMP_NAME "nyxilumdb.snap.tmp"
#define WAL_NAME "nyxilumdb.wal"
#define WAL_HEADER 8
#define SNAP_HEADER 8
#define SNAP_FOOTER 12
#define MAX_WAL_RECORD (64u * 1024 * 1024)
#define CHECKPOINT_BYTES (4LL * 1024 * 1024)
#define MAX_KEY_BYTES 1024
#define MAX_VALUE_BYTES (16 * 1024 * 1024)
#define ARRAY_MAX 0x7FFFFFC7u     /* Array.MaxLength у .NET */

/* ---------- CRC-32C (Castagnoli) ---------- */
static const uint32_t crc32c_tab[256] = {
    0x00000000u, 0xF26B8303u, 0xE13B70F7u, 0x1350F3F4u, 0xC79A971Fu, 0x35F1141Cu,
    0x26A1E7E8u, 0xD4CA64EBu, 0x8AD958CFu, 0x78B2DBCCu, 0x6BE22838u, 0x9989AB3Bu,
    0x4D43CFD0u, 0xBF284CD3u, 0xAC78BF27u, 0x5E133C24u, 0x105EC76Fu, 0xE235446Cu,
    0xF165B798u, 0x030E349Bu, 0xD7C45070u, 0x25AFD373u, 0x36FF2087u, 0xC494A384u,
    0x9A879FA0u, 0x68EC1CA3u, 0x7BBCEF57u, 0x89D76C54u, 0x5D1D08BFu, 0xAF768BBCu,
    0xBC267848u, 0x4E4DFB4Bu, 0x20BD8EDEu, 0xD2D60DDDu, 0xC186FE29u, 0x33ED7D2Au,
    0xE72719C1u, 0x154C9AC2u, 0x061C6936u, 0xF477EA35u, 0xAA64D611u, 0x580F5512u,
    0x4B5FA6E6u, 0xB93425E5u, 0x6DFE410Eu, 0x9F95C20Du, 0x8CC531F9u, 0x7EAEB2FAu,
    0x30E349B1u, 0xC288CAB2u, 0xD1D83946u, 0x23B3BA45u, 0xF779DEAEu, 0x05125DADu,
    0x1642AE59u, 0xE4292D5Au, 0xBA3A117Eu, 0x4851927Du, 0x5B016189u, 0xA96AE28Au,
    0x7DA08661u, 0x8FCB0562u, 0x9C9BF696u, 0x6EF07595u, 0x417B1DBCu, 0xB3109EBFu,
    0xA0406D4Bu, 0x522BEE48u, 0x86E18AA3u, 0x748A09A0u, 0x67DAFA54u, 0x95B17957u,
    0xCBA24573u, 0x39C9C670u, 0x2A993584u, 0xD8F2B687u, 0x0C38D26Cu, 0xFE53516Fu,
    0xED03A29Bu, 0x1F682198u, 0x5125DAD3u, 0xA34E59D0u, 0xB01EAA24u, 0x42752927u,
    0x96BF4DCCu, 0x64D4CECFu, 0x77843D3Bu, 0x85EFBE38u, 0xDBFC821Cu, 0x2997011Fu,
    0x3AC7F2EBu, 0xC8AC71E8u, 0x1C661503u, 0xEE0D9600u, 0xFD5D65F4u, 0x0F36E6F7u,
    0x61C69362u, 0x93AD1061u, 0x80FDE395u, 0x72966096u, 0xA65C047Du, 0x5437877Eu,
    0x4767748Au, 0xB50CF789u, 0xEB1FCBADu, 0x197448AEu, 0x0A24BB5Au, 0xF84F3859u,
    0x2C855CB2u, 0xDEEEDFB1u, 0xCDBE2C45u, 0x3FD5AF46u, 0x7198540Du, 0x83F3D70Eu,
    0x90A324FAu, 0x62C8A7F9u, 0xB602C312u, 0x44694011u, 0x5739B3E5u, 0xA55230E6u,
    0xFB410CC2u, 0x092A8FC1u, 0x1A7A7C35u, 0xE811FF36u, 0x3CDB9BDDu, 0xCEB018DEu,
    0xDDE0EB2Au, 0x2F8B6829u, 0x82F63B78u, 0x709DB87Bu, 0x63CD4B8Fu, 0x91A6C88Cu,
    0x456CAC67u, 0xB7072F64u, 0xA457DC90u, 0x563C5F93u, 0x082F63B7u, 0xFA44E0B4u,
    0xE9141340u, 0x1B7F9043u, 0xCFB5F4A8u, 0x3DDE77ABu, 0x2E8E845Fu, 0xDCE5075Cu,
    0x92A8FC17u, 0x60C37F14u, 0x73938CE0u, 0x81F80FE3u, 0x55326B08u, 0xA759E80Bu,
    0xB4091BFFu, 0x466298FCu, 0x1871A4D8u, 0xEA1A27DBu, 0xF94AD42Fu, 0x0B21572Cu,
    0xDFEB33C7u, 0x2D80B0C4u, 0x3ED04330u, 0xCCBBC033u, 0xA24BB5A6u, 0x502036A5u,
    0x4370C551u, 0xB11B4652u, 0x65D122B9u, 0x97BAA1BAu, 0x84EA524Eu, 0x7681D14Du,
    0x2892ED69u, 0xDAF96E6Au, 0xC9A99D9Eu, 0x3BC21E9Du, 0xEF087A76u, 0x1D63F975u,
    0x0E330A81u, 0xFC588982u, 0xB21572C9u, 0x407EF1CAu, 0x532E023Eu, 0xA145813Du,
    0x758FE5D6u, 0x87E466D5u, 0x94B49521u, 0x66DF1622u, 0x38CC2A06u, 0xCAA7A905u,
    0xD9F75AF1u, 0x2B9CD9F2u, 0xFF56BD19u, 0x0D3D3E1Au, 0x1E6DCDEEu, 0xEC064EEDu,
    0xC38D26C4u, 0x31E6A5C7u, 0x22B65633u, 0xD0DDD530u, 0x0417B1DBu, 0xF67C32D8u,
    0xE52CC12Cu, 0x1747422Fu, 0x49547E0Bu, 0xBB3FFD08u, 0xA86F0EFCu, 0x5A048DFFu,
    0x8ECEE914u, 0x7CA56A17u, 0x6FF599E3u, 0x9D9E1AE0u, 0xD3D3E1ABu, 0x21B862A8u,
    0x32E8915Cu, 0xC083125Fu, 0x144976B4u, 0xE622F5B7u, 0xF5720643u, 0x07198540u,
    0x590AB964u, 0xAB613A67u, 0xB831C993u, 0x4A5A4A90u, 0x9E902E7Bu, 0x6CFBAD78u,
    0x7FAB5E8Cu, 0x8DC0DD8Fu, 0xE330A81Au, 0x115B2B19u, 0x020BD8EDu, 0xF0605BEEu,
    0x24AA3F05u, 0xD6C1BC06u, 0xC5914FF2u, 0x37FACCF1u, 0x69E9F0D5u, 0x9B8273D6u,
    0x88D28022u, 0x7AB90321u, 0xAE7367CAu, 0x5C18E4C9u, 0x4F48173Du, 0xBD23943Eu,
    0xF36E6F75u, 0x0105EC76u, 0x12551F82u, 0xE03E9C81u, 0x34F4F86Au, 0xC69F7B69u,
    0xD5CF889Du, 0x27A40B9Eu, 0x79B737BAu, 0x8BDCB4B9u, 0x988C474Du, 0x6AE7C44Eu,
    0xBE2DA0A5u, 0x4C4623A6u, 0x5F16D052u, 0xAD7D5351u
};

static uint32_t crc32c(const unsigned char *p, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    while (n--) c = crc32c_tab[(c ^ *p++) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static uint32_t rd32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}

static char *dupstr(const char *s)
{
    size_t n = strlen(s);
    char *r = malloc(n + 1);
    memcpy(r, s, n + 1);
    return r;
}

/* ---------- порівняння ключів як StringComparer.Ordinal (UTF-16) ---------- */
typedef struct { const unsigned char *p; size_t n, i; unsigned pend; } U16It;

/* наступна одиниця UTF-16 з коректного UTF-8; -1 - кінець */
static long u16_next(U16It *it)
{
    if (it->pend) { long u = it->pend; it->pend = 0; return u; }
    if (it->i >= it->n) return -1;
    const unsigned char *p = it->p + it->i;
    unsigned c = p[0], cp;
    if (c < 0x80) { cp = c; it->i += 1; }
    else if (c < 0xE0) { cp = ((c & 0x1F) << 6) | (p[1] & 0x3F); it->i += 2; }
    else if (c < 0xF0) { cp = ((c & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); it->i += 3; }
    else {
        cp = ((c & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F);
        it->i += 4;
        cp -= 0x10000;
        it->pend = 0xDC00 + (cp & 0x3FF);
        return 0xD800 + (long)(cp >> 10);
    }
    return cp;
}

static int key_cmp(const unsigned char *a, size_t an, const unsigned char *b, size_t bn)
{
    U16It x = { a, an, 0, 0 }, y = { b, bn, 0, 0 };
    for (;;) {
        long u = u16_next(&x), v = u16_next(&y);
        if (u != v) return u < v ? -1 : 1;   /* -1 (кінець) менший за будь-яку одиницю */
        if (u < 0) return 0;
    }
}

static int key_has_prefix(const unsigned char *k, size_t kn, const uint16_t *pre, size_t pn)
{
    U16It x = { k, kn, 0, 0 };
    for (size_t i = 0; i < pn; i++)
        if (u16_next(&x) != (long)pre[i]) return 0;
    return 1;
}

/* ---------- таблиця в пам'яті (MemTable) ---------- */
typedef struct Entry {
    unsigned char *key;
    size_t klen;
    unsigned char *val;
    size_t vlen;
    uint32_t h;
    struct Entry *next;
} Entry;

typedef struct {
    Entry **b;
    size_t cap, count;
    Entry **sorted;        /* впорядковані ключі; NULL - перебудувати */
} Mem;

static uint32_t key_hash(const unsigned char *k, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= k[i]; h *= 16777619u; }
    return h;
}

static Entry *mem_find(const Mem *m, const unsigned char *k, size_t n)
{
    if (!m->cap) return NULL;
    uint32_t h = key_hash(k, n);
    for (Entry *e = m->b[h & (m->cap - 1)]; e; e = e->next)
        if (e->h == h && e->klen == n && memcmp(e->key, k, n) == 0) return e;
    return NULL;
}

static void mem_dirty(Mem *m)
{
    free(m->sorted);
    m->sorted = NULL;
}

/* Забирає val (malloc). */
static void mem_set(Mem *m, const unsigned char *k, size_t n, unsigned char *val, size_t vlen)
{
    Entry *e = mem_find(m, k, n);
    if (e) {
        free(e->val);
        e->val = val;
        e->vlen = vlen;
        return;
    }
    if (m->count + 1 > m->cap * 3 / 4) {
        size_t nc = m->cap ? m->cap * 2 : 64;
        Entry **nb = calloc(nc, sizeof *nb);
        for (size_t i = 0; i < m->cap; i++) {
            Entry *x = m->b[i];
            while (x) {
                Entry *nx = x->next;
                x->next = nb[x->h & (nc - 1)];
                nb[x->h & (nc - 1)] = x;
                x = nx;
            }
        }
        free(m->b);
        m->b = nb;
        m->cap = nc;
    }
    e = malloc(sizeof *e);
    e->key = malloc(n ? n : 1);
    memcpy(e->key, k, n);
    e->klen = n;
    e->val = val;
    e->vlen = vlen;
    e->h = key_hash(k, n);
    e->next = m->b[e->h & (m->cap - 1)];
    m->b[e->h & (m->cap - 1)] = e;
    m->count++;
    mem_dirty(m);
}

static int mem_delete(Mem *m, const unsigned char *k, size_t n)
{
    if (!m->cap) return 0;
    uint32_t h = key_hash(k, n);
    for (Entry **pp = &m->b[h & (m->cap - 1)]; *pp; pp = &(*pp)->next) {
        Entry *e = *pp;
        if (e->h == h && e->klen == n && memcmp(e->key, k, n) == 0) {
            *pp = e->next;
            free(e->key);
            free(e->val);
            free(e);
            m->count--;
            mem_dirty(m);
            return 1;
        }
    }
    return 0;
}

static void mem_clear(Mem *m)
{
    for (size_t i = 0; i < m->cap; i++) {
        Entry *e = m->b[i];
        while (e) {
            Entry *nx = e->next;
            free(e->key);
            free(e->val);
            free(e);
            e = nx;
        }
    }
    free(m->b);
    free(m->sorted);
    memset(m, 0, sizeof *m);
}

static int entry_cmp(const void *a, const void *b)
{
    const Entry *x = *(Entry *const *)a, *y = *(Entry *const *)b;
    return key_cmp(x->key, x->klen, y->key, y->klen);
}

static Entry **mem_sorted(Mem *m)
{
    if (m->sorted) return m->sorted;
    m->sorted = malloc((m->count ? m->count : 1) * sizeof(Entry *));
    size_t k = 0;
    for (size_t i = 0; i < m->cap; i++)
        for (Entry *e = m->b[i]; e; e = e->next) m->sorted[k++] = e;
    qsort(m->sorted, m->count, sizeof(Entry *), entry_cmp);
    return m->sorted;
}

/* ---------- база ---------- */
/* Хендл бази можна передати в spawn (той самий об'єкт, як у C#): клас
 * спільний між VM (nyx_class_shareable), кожна копія тримає посилання
 * (refs), а кожна операція - під м'ютексом бази (як ReaderWriterLockSlim
 * у C#: запис у журнал і в пам'ять - одним кроком). */
typedef struct {
    Mem mem;
    NxhFile *wal;
    int64_t wal_len;
    char *snap_path, *tmp_path, *wal_path;
    int disposed;
    int refs;
#ifdef _WIN32
    CRITICAL_SECTION lock;
#else
    pthread_mutex_t lock;
#endif
} Db;

#ifdef _WIN32
#define DB_LOCK(d) EnterCriticalSection(&(d)->lock)
#define DB_UNLOCK(d) LeaveCriticalSection(&(d)->lock)
#else
#define DB_LOCK(d) pthread_mutex_lock(&(d)->lock)
#define DB_UNLOCK(d) pthread_mutex_unlock(&(d)->lock)
#endif

/* Клас хендла - свій у кожній VM (воркери spawn мають свої VM). */
#define DB_CLS(vm) nyx_class_find((vm), "database")

static void db_free(Db *d)
{
    if (!d) return;
#ifdef _WIN32
    DeleteCriticalSection(&d->lock);
#else
    pthread_mutex_destroy(&d->lock);
#endif
    nxh_fclose(d->wal);
    mem_clear(&d->mem);
    free(d->snap_path);
    free(d->tmp_path);
    free(d->wal_path);
    free(d);
}

/* Ключ із файлу: Encoding.UTF8.GetString (хибні байти - U+FFFD). */
static unsigned char *key_from_file(const unsigned char *p, size_t n, size_t *out)
{
    return (unsigned char *)nxh_utf8_fix(p, n, out);
}

static unsigned char *bytes_dup(const unsigned char *p, size_t n)
{
    unsigned char *r = malloc(n ? n : 1);
    if (n) memcpy(r, p, n);
    return r;
}

/* SnapshotFile.TryRead: 1 - знімок завантажено в mem, 0 - «знімка нема»,
 * -1 - помилка (*err). */
static int snap_read(Db *d, char **err)
{
    if (nxh_path_kind(d->snap_path) != 1) return 0;
    NxhFile *f = nxh_fopen(d->snap_path, NXH_FA_READ, NXH_FM_OPEN, NXH_FS_RW, 0, err);
    if (!f) return -1;
    int64_t len = nxh_fsize(f);
    if (len < SNAP_HEADER + SNAP_FOOTER) { nxh_fclose(f); return 0; }
    if ((uint64_t)len > (size_t)-1 / 2) { nxh_fclose(f); *err = dupstr("Array dimensions exceeded supported range."); return -1; }
    unsigned char *buf = malloc((size_t)len);
    long got = nxh_fread(f, buf, (size_t)len);
    nxh_fclose(f);
    if (got < 0) { free(buf); *err = nxh_io_error(d->snap_path, 0); return -1; }
    size_t n = (size_t)got;
    int rc = 0;
    if (n < SNAP_HEADER + SNAP_FOOTER || memcmp(buf, "ASNP", 4) != 0) goto done;
    const unsigned char *foot = buf + n - SNAP_FOOTER;
    uint64_t expected = (uint64_t)rd32(foot) | ((uint64_t)rd32(foot + 4) << 32);
    if (crc32c(foot, 8) != rd32(foot + 8)) goto done;
    size_t pos = SNAP_HEADER, end = n - SNAP_FOOTER;
    while (pos < end) {
        if (n - pos < 8) goto none;
        uint32_t plen = rd32(buf + pos), crc = rd32(buf + pos + 4);
        pos += 8;
        if (plen > ARRAY_MAX) { *err = dupstr("Array dimensions exceeded supported range."); rc = -1; goto none; }
        if (n - pos < plen) goto none;
        const unsigned char *pl = buf + pos;
        pos += plen;
        if (crc32c(pl, plen) != crc) goto none;
        /* зміст із правильною crc, але хибною будовою - винятки C# */
        if (plen < 4) { *err = dupstr("Specified argument was out of the range of valid values. (Parameter 'length')"); rc = -1; goto none; }
        uint32_t klen = rd32(pl);
        if (klen > 0x7FFFFFFFu) { *err = dupstr("Non-negative number required. (Parameter 'count')"); rc = -1; goto none; }
        if ((uint64_t)klen > (uint64_t)plen - 4) {
            *err = dupstr("Index and count must refer to a location within the buffer. (Parameter 'bytes')");
            rc = -1;
            goto none;
        }
        size_t vp = 4 + (size_t)klen;
        if (plen - vp < 4) { *err = dupstr("Specified argument was out of the range of valid values. (Parameter 'length')"); rc = -1; goto none; }
        uint32_t vlen = rd32(pl + vp);
        vp += 4;
        if (vlen > 0x7FFFFFFFu || (uint64_t)vlen > (uint64_t)plen - vp) {
            *err = dupstr("Specified argument was out of the range of valid values.");
            rc = -1;
            goto none;
        }
        size_t kn;
        unsigned char *key = key_from_file(pl + 4, klen, &kn);
        mem_set(&d->mem, key, kn, bytes_dup(pl + vp, vlen), vlen);
        free(key);
    }
    if ((uint64_t)d->mem.count == expected) { rc = 1; goto done; }
none:
    mem_clear(&d->mem);
done:
    free(buf);
    return rc;
}

/* WalReader.Replay + застосування записів. *good - LastGoodOffset,
 * *discarded - DiscardedBytes. 0 - гаразд, -1 - помилка (*err). */
static int wal_replay(Db *d, int64_t *good, int64_t *discarded, char **err)
{
    *good = WAL_HEADER;
    *discarded = 0;
    if (nxh_path_kind(d->wal_path) != 1) return 0;
    NxhFile *f = nxh_fopen(d->wal_path, NXH_FA_READ, NXH_FM_OPEN, NXH_FS_RW, 0, err);
    if (!f) return -1;
    int64_t len = nxh_fsize(f);
    if (len < WAL_HEADER) {
        nxh_fclose(f);
        *good = 0;
        *discarded = len;
        return 0;
    }
    unsigned char hdr[WAL_HEADER];
    if (nxh_fread(f, hdr, WAL_HEADER) != WAL_HEADER || memcmp(hdr, "AWAL", 4) != 0) {
        nxh_fclose(f);
        size_t n = strlen(d->wal_path) + 64;
        *err = malloc(n);
        snprintf(*err, n, "WAL-файл має неправильну сигнатуру: %s", d->wal_path);
        return -1;
    }
    int64_t pos = WAL_HEADER;
    unsigned char fh[8];
    for (;;) {
        if (nxh_fread(f, fh, 8) != 8) break;
        uint32_t plen = rd32(fh), crc = rd32(fh + 4);
        if (plen > MAX_WAL_RECORD) break;
        unsigned char *pl = malloc(plen ? plen : 1);
        if (nxh_fread(f, pl, plen) != (long)plen || crc32c(pl, plen) != crc || plen < 6) { free(pl); break; }
        unsigned op = pl[0];
        uint32_t klen = rd32(pl + 2);
        if ((uint64_t)6 + klen + 4 > plen) { free(pl); break; }
        uint32_t vlen = rd32(pl + 6 + klen);
        size_t vp = 6 + (size_t)klen + 4;
        if ((uint64_t)vp + vlen > plen) { free(pl); break; }
        size_t kn;
        unsigned char *key = key_from_file(pl + 6, klen, &kn);
        if (op == 1) mem_set(&d->mem, key, kn, bytes_dup(pl + vp, vlen), vlen);
        else mem_delete(&d->mem, key, kn);
        free(key);
        free(pl);
        pos += 8 + (int64_t)plen;
    }
    nxh_fclose(f);
    *good = pos;
    *discarded = len - pos;
    return 0;
}

static int write_header(NxhFile *f, const char *magic, char **err)
{
    unsigned char h[8] = { 0 };
    memcpy(h, magic, 4);
    h[4] = 1;
    return nxh_fwrite(f, h, 8, err);
}

static int wal_reset(Db *d, char **err)
{
    if (nxh_ftruncate(d->wal, 0) != 0 || nxh_fseek(d->wal, 0) != 0) { *err = nxh_io_error(d->wal_path, 0); return -1; }
    if (write_header(d->wal, "AWAL", err) != 0) return -1;
    nxh_fsync(d->wal);
    d->wal_len = WAL_HEADER;
    return 0;
}

/* буферизований запис знімка */
typedef struct { NxhFile *f; unsigned char buf[65536]; size_t n; int bad; char *err; } WBuf;

static void wb_put(WBuf *w, const void *p, size_t n)
{
    if (w->bad) return;
    if (w->n + n > sizeof w->buf) {
        if (w->n && nxh_fwrite(w->f, w->buf, w->n, &w->err) != 0) { w->bad = 1; return; }
        w->n = 0;
        if (n > sizeof w->buf) {
            if (nxh_fwrite(w->f, p, n, &w->err) != 0) w->bad = 1;
            return;
        }
    }
    memcpy(w->buf + w->n, p, n);
    w->n += n;
}

/* CheckpointLocked */
static int checkpoint(Db *d, char **err)
{
    NxhFile *f = nxh_fopen(d->tmp_path, NXH_FA_WRITE, NXH_FM_CREATE, NXH_FS_NONE, 0, err);
    if (!f) return -1;
    WBuf *w = calloc(1, sizeof *w);
    w->f = f;
    unsigned char h[8] = { 'A', 'S', 'N', 'P', 1, 0, 0, 0 };
    wb_put(w, h, 8);
    Entry **s = mem_sorted(&d->mem);
    for (size_t i = 0; i < d->mem.count && !w->bad; i++) {
        Entry *e = s[i];
        size_t plen = 4 + e->klen + 4 + e->vlen;
        unsigned char *pl = malloc(plen);
        wr32(pl, (uint32_t)e->klen);
        memcpy(pl + 4, e->key, e->klen);
        wr32(pl + 4 + e->klen, (uint32_t)e->vlen);
        if (e->vlen) memcpy(pl + 8 + e->klen, e->val, e->vlen);
        unsigned char fh[8];
        wr32(fh, (uint32_t)plen);
        wr32(fh + 4, crc32c(pl, plen));
        wb_put(w, fh, 8);
        wb_put(w, pl, plen);
        free(pl);
    }
    unsigned char foot[12];
    uint64_t cnt = d->mem.count;
    wr32(foot, (uint32_t)cnt);
    wr32(foot + 4, (uint32_t)(cnt >> 32));
    wr32(foot + 8, crc32c(foot, 8));
    wb_put(w, foot, 12);
    if (!w->bad && w->n && nxh_fwrite(f, w->buf, w->n, &w->err) != 0) w->bad = 1;
    int bad = w->bad;
    char *werr = w->err;
    free(w);
    if (bad) {
        nxh_fclose(f);
        *err = werr ? werr : nxh_io_error(d->tmp_path, 0);
        return -1;
    }
    if (nxh_fsync(f) != 0) {
        *err = nxh_io_error(d->tmp_path, 0);
        nxh_fclose(f);
        return -1;
    }
    nxh_fclose(f);
    *err = nxh_move_replace(d->tmp_path, d->snap_path);
    if (*err) return -1;
    return wal_reset(d, err);
}

static Db *db_open(const char *dir, char **err)
{
    *err = nxh_mkdirs(dir);
    if (*err) return NULL;
    Db *d = calloc(1, sizeof *d);
    d->refs = 1;
#ifdef _WIN32
    InitializeCriticalSection(&d->lock);
#else
    pthread_mutex_init(&d->lock, NULL);
#endif
    d->snap_path = nxh_path_combine(dir, SNAP_NAME);
    d->tmp_path = nxh_path_combine(dir, SNAP_TMP_NAME);
    d->wal_path = nxh_path_combine(dir, WAL_NAME);
    int64_t good, discarded;
    if (snap_read(d, err) < 0 || wal_replay(d, &good, &discarded, err) != 0) { db_free(d); return NULL; }
    /* КРИТИЧНО (як у C#): обрізати зіпсований хвіст ДО дописування */
    if (discarded > 0 && nxh_path_kind(d->wal_path) == 1) {
        NxhFile *t = nxh_fopen(d->wal_path, NXH_FA_WRITE, NXH_FM_OPEN, NXH_FS_NONE, 0, err);
        if (!t) { db_free(d); return NULL; }
        if (nxh_ftruncate(t, good) != 0) {
            *err = nxh_io_error(d->wal_path, 0);
            nxh_fclose(t);
            db_free(d);
            return NULL;
        }
        nxh_fsync(t);
        nxh_fclose(t);
    }
    /* WalWriter.OpenForAppend */
    int is_new = nxh_path_kind(d->wal_path) != 1;
    d->wal = nxh_fopen(d->wal_path, NXH_FA_RW, NXH_FM_OPEN_OR_CREATE, NXH_FS_READ, 0, err);
    if (!d->wal) { db_free(d); return NULL; }
    d->wal_len = nxh_fsize(d->wal);
    if (is_new || d->wal_len == 0) {
        if (nxh_fseek(d->wal, 0) != 0 || write_header(d->wal, "AWAL", err) != 0) { db_free(d); return NULL; }
        nxh_fsync(d->wal);
        d->wal_len = nxh_fsize(d->wal);
    }
    nxh_fseek(d->wal, d->wal_len);
    if (d->wal_len > CHECKPOINT_BYTES && checkpoint(d, err) != 0) { db_free(d); return NULL; }
    return d;
}

static int wal_append(Db *d, unsigned op, const unsigned char *k, size_t kn, const unsigned char *v, size_t vn, char **err)
{
    size_t plen = 2 + 4 + kn + 4 + vn;
    unsigned char *fr = malloc(8 + plen);
    unsigned char *pl = fr + 8;
    pl[0] = (unsigned char)op;
    pl[1] = 0;
    wr32(pl + 2, (uint32_t)kn);
    memcpy(pl + 6, k, kn);
    wr32(pl + 6 + kn, (uint32_t)vn);
    if (vn) memcpy(pl + 10 + kn, v, vn);
    wr32(fr, (uint32_t)plen);
    wr32(fr + 4, crc32c(pl, plen));
    int rc = nxh_fwrite(d->wal, fr, 8 + plen, err);
    free(fr);
    if (rc != 0) return -1;
    d->wal_len += (int64_t)(8 + plen);
    nxh_fsync(d->wal);
    return 0;
}

/* ---------- функції мови ---------- */
#define DISPOSED_MSG "Cannot access a disposed object.\nObject name: 'System.Threading.ReaderWriterLockSlim'."

static int get_db(NyxVM *vm, NyxVal v, Db **out)
{
    *out = nyx_object_ptr(v, DB_CLS(vm));
    if (*out) return NYX_OK;
    const char *t;
    switch (nyx_type(v)) {
    case NYX_T_NULL: return nyx_raise(vm, "Object reference not set to an instance of an object.");
    case NYX_T_STRING: t = "System.String"; break;
    case NYX_T_NUMBER: t = "System.Double"; break;
    case NYX_T_BOOL: t = "System.Boolean"; break;
    case NYX_T_ARRAY: t = "System.Collections.Generic.List`1[System.Object]"; break;
    case NYX_T_MAP: t = "NyxilumLang.Runtime.NxMap"; break;
    case NYX_T_STRUCT: t = "System.Collections.Generic.Dictionary`2[System.String,System.Object]"; break;
    case NYX_T_FUNCTION: t = "NyxilumLang.Runtime.NxFunctionRef"; break;
    case NYX_T_COROUTINE: t = "NyxilumLang.VM.NxCoroutine"; break;
    default: return nyx_raise(vm, "Unable to cast object to type 'NyxilumDb.NyxilumDb'.");
    }
    return nxh_raisef(vm, "Unable to cast object of type '%s' to type 'NyxilumDb.NyxilumDb'.", t);
}

static int raise_free(NyxVM *vm, char *msg)
{
    int rc = nyx_raise(vm, msg);
    free(msg);
    return rc;
}

/* ValidateKey */
static int check_key(NyxVM *vm, size_t kn)
{
    if (kn == 0) return nyx_raise(vm, "Ключ не може бути порожнім");
    if (kn > MAX_KEY_BYTES) return nxh_raisef(vm, "Ключ завеликий: максимум %d байт у UTF-8", MAX_KEY_BYTES);
    return NYX_OK;
}

/* Останнє посилання зникло - звільнити без компакції (як C#, коли базу
 * не закрили: дані лишаються в журналі й відтворяться при відкритті). */
static void db_finalize(void *ptr, void *ud)
{
    (void)ud;
    Db *d = ptr;
    DB_LOCK(d);
    int left = --d->refs;
    DB_UNLOCK(d);
    if (left == 0) db_free(d);
}

static void db_retain(void *ptr, void *ud)
{
    (void)ud;
    Db *d = ptr;
    DB_LOCK(d);
    d->refs++;
    DB_UNLOCK(d);
}

NXH_FN(n_dbOpen)
{
    (void)ud;
    NXH_NEED(1);
    char *p = nxh_str(vm, argv[0]);
    char *err = NULL;
    Db *d = db_open(p, &err);
    free(p);
    if (!d) return raise_free(vm, err);
    *ret = nyx_object(vm, DB_CLS(vm), d);
    return NYX_OK;
}

static int i_dbClose(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, Db *d)
{
    (void)vm; (void)argc; (void)argv; (void)ret;
    if (d->disposed) return NYX_OK;
    char *err = NULL;
    if (d->wal_len > WAL_HEADER && checkpoint(d, &err) != 0) return raise_free(vm, err);
    nxh_fclose(d->wal);
    d->wal = NULL;
    mem_clear(&d->mem);
    d->disposed = 1;
    return NYX_OK;
}

static int i_dbSet(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, Db *d)
{
    (void)vm; (void)argc; (void)argv; (void)ret;
    size_t kn, vn;
    char *k = nxh_arg_bytes(vm, argv[1], &kn);
    char *v = nxh_arg_bytes(vm, argv[2], &vn);
    int rc = check_key(vm, kn);
    if (rc == NYX_OK && vn > MAX_VALUE_BYTES)
        rc = nxh_raisef(vm, "Значення завелике: %zu байт, максимум %d", vn, MAX_VALUE_BYTES);
    if (rc == NYX_OK && d->disposed) rc = nyx_raise(vm, DISPOSED_MSG);
    if (rc == NYX_OK) {
        char *err = NULL;
        if (wal_append(d, 1, (unsigned char *)k, kn, (unsigned char *)v, vn, &err) != 0) rc = raise_free(vm, err);
        else {
            mem_set(&d->mem, (unsigned char *)k, kn, bytes_dup((unsigned char *)v, vn), vn);
            if (d->wal_len > CHECKPOINT_BYTES && checkpoint(d, &err) != 0) rc = raise_free(vm, err);
        }
    }
    free(k);
    free(v);
    return rc;
}

static int i_dbGet(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, Db *d)
{
    (void)vm; (void)argc; (void)argv; (void)ret;
    size_t kn;
    char *k = nxh_arg_bytes(vm, argv[1], &kn);
    if (d->disposed) { free(k); return nyx_raise(vm, DISPOSED_MSG); }
    Entry *e = mem_find(&d->mem, (unsigned char *)k, kn);
    free(k);
    if (e) *ret = nxh_bytes_to_string(vm, e->val, e->vlen);
    return NYX_OK;
}

static int i_dbHas(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, Db *d)
{
    (void)vm; (void)argc; (void)argv; (void)ret;
    size_t kn;
    char *k = nxh_arg_bytes(vm, argv[1], &kn);
    if (d->disposed) { free(k); return nyx_raise(vm, DISPOSED_MSG); }
    *ret = nyx_bool(mem_find(&d->mem, (unsigned char *)k, kn) != NULL);
    free(k);
    return NYX_OK;
}

static int i_dbDelete(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, Db *d)
{
    (void)vm; (void)argc; (void)argv; (void)ret;
    size_t kn;
    char *k = nxh_arg_bytes(vm, argv[1], &kn);
    int rc = check_key(vm, kn);
    if (rc == NYX_OK && d->disposed) rc = nyx_raise(vm, DISPOSED_MSG);
    if (rc == NYX_OK) {
        char *err = NULL;
        if (wal_append(d, 2, (unsigned char *)k, kn, NULL, 0, &err) != 0) rc = raise_free(vm, err);
        else {
            *ret = nyx_bool(mem_delete(&d->mem, (unsigned char *)k, kn));
            if (d->wal_len > CHECKPOINT_BYTES && checkpoint(d, &err) != 0) rc = raise_free(vm, err);
        }
    }
    free(k);
    return rc;
}

static int i_dbKeys(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, Db *d)
{
    (void)vm; (void)argc; (void)argv; (void)ret;
    uint16_t *pre = NULL;
    size_t pn = 0;
    if (argc > 1 && nyx_type(argv[1]) != NYX_T_NULL) pre = nxh_arg_utf16(vm, argv[1], &pn);
    if (d->disposed) { free(pre); return nyx_raise(vm, DISPOSED_MSG); }
    NyxVal arr = nyx_array_new(vm);
    Entry **s = mem_sorted(&d->mem);
    for (size_t i = 0; i < d->mem.count; i++)
        if (!pre || key_has_prefix(s[i]->key, s[i]->klen, pre, pn))
            nyx_array_push(vm, arr, nxh_bytes_to_string(vm, s[i]->key, s[i]->klen));
    free(pre);
    *ret = arr;
    return NYX_OK;
}

static int i_dbCount(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, Db *d)
{
    (void)vm; (void)argc; (void)argv; (void)ret;
    if (d->disposed) return nyx_raise(vm, DISPOSED_MSG);
    *ret = nyx_number((double)d->mem.count);
    return NYX_OK;
}

static int i_dbCheckpoint(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, Db *d)
{
    (void)vm; (void)argc; (void)argv; (void)ret;
    if (d->disposed) return nyx_raise(vm, DISPOSED_MSG);
    char *err = NULL;
    if (checkpoint(d, &err) != 0) return raise_free(vm, err);
    return NYX_OK;
}


/* обгортки: перевірка аргументів і хендла, далі операція під м'ютексом бази */
static int with_db(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, int need,
                   int (*impl)(NyxVM *, int, const NyxVal *, NyxVal *, Db *))
{
    Db *d;
    if (argc < need) return nyx_raise(vm, NXH_IDX_MSG);
    if (get_db(vm, argv[0], &d) != NYX_OK) return NYX_ERR_RUNTIME;
    DB_LOCK(d);
    int rc = impl(vm, argc, argv, ret, d);
    DB_UNLOCK(d);
    return rc;
}
NXH_FN(n_dbClose) { (void)ud; return with_db(vm, argc, argv, ret, 1, i_dbClose); }
NXH_FN(n_dbSet) { (void)ud; return with_db(vm, argc, argv, ret, 3, i_dbSet); }
NXH_FN(n_dbGet) { (void)ud; return with_db(vm, argc, argv, ret, 2, i_dbGet); }
NXH_FN(n_dbHas) { (void)ud; return with_db(vm, argc, argv, ret, 2, i_dbHas); }
NXH_FN(n_dbDelete) { (void)ud; return with_db(vm, argc, argv, ret, 2, i_dbDelete); }
NXH_FN(n_dbKeys) { (void)ud; return with_db(vm, argc, argv, ret, 1, i_dbKeys); }
NXH_FN(n_dbCount) { (void)ud; return with_db(vm, argc, argv, ret, 1, i_dbCount); }
NXH_FN(n_dbCheckpoint) { (void)ud; return with_db(vm, argc, argv, ret, 1, i_dbCheckpoint); }

void nxh_register_db(NyxVM *vm)
{
    nyx_class_shareable(nyx_class_new(vm, "database", db_finalize, NULL), db_retain);
    nyx_register(vm, "dbOpen", -1, n_dbOpen, NULL);
    nyx_register(vm, "dbClose", -1, n_dbClose, NULL);
    nyx_register(vm, "dbSet", -1, n_dbSet, NULL);
    nyx_register(vm, "dbGet", -1, n_dbGet, NULL);
    nyx_register(vm, "dbHas", -1, n_dbHas, NULL);
    nyx_register(vm, "dbDelete", -1, n_dbDelete, NULL);
    nyx_register(vm, "dbKeys", -1, n_dbKeys, NULL);
    nyx_register(vm, "dbCount", -1, n_dbCount, NULL);
    nyx_register(vm, "dbCheckpoint", -1, n_dbCheckpoint, NULL);
}
