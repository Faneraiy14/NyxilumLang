/* nxhost/zip.c - архіви ZIP: zipCreate, zipEntries, zipExtract,
 * zipExtractEntry - як у C# (ArchiveModule.cs: ZipFile.OpenRead,
 * ExtractToFile, CreateFromDirectory з CompressionLevel.Optimal).
 *
 * Читання повторює ZipArchive з .NET: кінець центрального каталогу (EOCD)
 * шукається з кінця файлу (до 64 КБ коментаря), ZIP64 - коли поля EOCD
 * переповнені; записи каталогу читаються, доки є підпис, і їх кількість
 * має збігтися з EOCD. Імена - UTF-8. Методи - без стиснення (0), deflate
 * (8), deflate64 (9). Як і .NET: вихід обрізається до заявленого розміру,
 * обрізаний потік - не помилка, CRC не перевіряється; права Unix із
 * зовнішніх атрибутів і час зміни з DOS-часу відновлюються.
 *
 * Запис - як CreateFromDirectory: обхід теки в ширину в порядку ОС,
 * порожні теки - записи "тека/", файли - deflate (порожні - без стиснення),
 * DOS-час місцевий, права Unix у зовнішніх атрибутах, прапорець UTF-8 для
 * не-ASCII імен, ZIP64 - лише коли розміри чи зсуви не влазять у 32 біти.
 * Стиснені байти не збігаються з .NET (свій компресор), але архів читають
 * і .NET, і unzip.
 *
 * Захист від zip-slip - як у C#: шлях запису після нормалізації має лежати
 * всередині теки призначення. */
#include "host.h"
#include "zip.h"
#include "deflate.h"
#include "db_zip_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define NRE_MSG "Object reference not set to an instance of an object."
#define LFH_CORRUPT "A local file header is corrupt."
#define SPLIT_MSG "Split or spanned archives are not supported."

#ifdef _WIN32
#define SEP_CHAR '\\'
#define IS_SEP(c) ((c) == '/' || (c) == '\\')
#define MADE_BY 0x0014u        /* Windows (FAT), 2.0 */
#else
#define SEP_CHAR '/'
#define IS_SEP(c) ((c) == '/')
#define MADE_BY 0x0314u        /* Unix, 2.0 */
#endif

static uint16_t rd16(const unsigned char *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t rd64(const unsigned char *p) { return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32); }
static void wr16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }
static void wr32(unsigned char *p, uint32_t v) { wr16(p, v & 0xFFFF); wr16(p + 2, v >> 16); }
static void wr64(unsigned char *p, uint64_t v) { wr32(p, (uint32_t)v); wr32(p + 4, (uint32_t)(v >> 32)); }

static char *dupstr(const char *s)
{
    size_t n = strlen(s);
    char *r = malloc(n + 1);
    memcpy(r, s, n + 1);
    return r;
}

static char *dupmsg(const char *s) { return dupstr(s); }

/* ==================== Читання ==================== */
typedef struct {
    char *name;            /* FullName (UTF-8) */
    size_t nlen;
    unsigned platform;     /* старший байт «version made by» */
    unsigned method;
    uint32_t dostime;
    uint64_t csize, usize, offset;
    uint32_t disk;
    uint32_t ext;
} ZEnt;

typedef struct {
    NxhFile *f;
    int64_t len;
    uint32_t this_disk;
    ZEnt *e;
    size_t n, cap;
} ZArch;

static void zarch_free(ZArch *a)
{
    if (!a) return;
    nxh_fclose(a->f);
    for (size_t i = 0; i < a->n; i++) free(a->e[i].name);
    free(a->e);
    free(a);
}

static int read_at(ZArch *a, int64_t pos, void *buf, size_t n)
{
    if (pos < 0 || nxh_fseek(a->f, pos) != 0) return 0;
    return nxh_fread(a->f, buf, n) == (long)n;
}

/* Останній підпис sig, що починається в [lo, hi] (як SeekBackwardsToSignature). */
static int64_t find_back(ZArch *a, const unsigned char sig[4], int64_t lo, int64_t hi)
{
    if (lo < 0) lo = 0;
    if (hi < lo) return -1;
    size_t n = (size_t)(hi - lo) + 4;
    unsigned char *b = malloc(n);
    int64_t r = -1;
    if (read_at(a, lo, b, n)) {
        for (size_t i = n - 4 + 1; i-- > 0;)
            if (!memcmp(b + i, sig, 4)) { r = lo + (int64_t)i; break; }
    }
    free(b);
    return r;
}

/* Розширене поле ZIP64 (0x0001) у записі каталогу: заміняє лише ті поля,
 * що переповнені (0xFFFFFFFF / 0xFFFF). */
static void apply_zip64(ZEnt *e, const unsigned char *x, size_t xn, int ru, int rc, int ro, int rd)
{
    size_t p = 0;
    while (p + 4 <= xn) {
        unsigned tag = rd16(x + p), sz = rd16(x + p + 2);
        if (p + 4 + sz > xn) return;
        if (tag == 1) {
            const unsigned char *d = x + p + 4;
            size_t need = (ru ? 8u : 0u) + (rc ? 8u : 0u) + (ro ? 8u : 0u) + (rd ? 4u : 0u);
            if (sz >= need) {
                size_t q = 0;
                if (ru) { e->usize = rd64(d + q); q += 8; }
                if (rc) { e->csize = rd64(d + q); q += 8; }
                if (ro) { e->offset = rd64(d + q); q += 8; }
                if (rd) e->disk = rd32(d + q);
                return;
            }
        }
        p += 4 + sz;
    }
}

/* ZipFile.OpenRead: NULL - помилка (*err). */
static ZArch *zip_open(const char *path, char **err)
{
    ZArch *a = calloc(1, sizeof *a);
    a->f = nxh_fopen(path, NXH_FA_READ, NXH_FM_OPEN, NXH_FS_READ, 0, err);
    if (!a->f) { free(a); return NULL; }
    a->len = nxh_fsize(a->f);
    static const unsigned char eocd_sig[4] = { 'P', 'K', 5, 6 }, loc_sig[4] = { 'P', 'K', 6, 7 },
                               z64_sig[4] = { 'P', 'K', 6, 6 }, cd_sig[4] = { 'P', 'K', 1, 2 };
    if (a->len < 18) { *err = dupmsg("Central Directory corrupt."); goto fail; }
    int64_t pos = a->len - 18;
    int64_t es = find_back(a, eocd_sig, pos - 65539, pos - 4);
    if (es < 0) { *err = dupmsg("End of Central Directory record could not be found."); goto fail; }
    unsigned char eo[22];
    if (!read_at(a, es, eo, 22)) { *err = dupmsg("Central Directory corrupt."); goto fail; }
    /* коментар має вміститися у файл, інакше .NET запису не визнає */
    if ((uint64_t)es + 22 + rd16(eo + 20) > (uint64_t)a->len) {
        *err = dupmsg("End of Central Directory record could not be found.");
        goto fail;
    }
    unsigned disk = rd16(eo + 4), cd_disk = rd16(eo + 6), n_disk = rd16(eo + 8), n_total = rd16(eo + 10);
    uint64_t cd_off = rd32(eo + 16);
    if (disk != cd_disk || n_disk != n_total) { *err = dupmsg(SPLIT_MSG); goto fail; }
    a->this_disk = disk;
    uint64_t expected = n_total;
    if (disk == 0xFFFF || cd_off == 0xFFFFFFFFu || n_total == 0xFFFF) {
        int64_t ls = es >= 20 ? find_back(a, loc_sig, es - 20, es - 20) : -1;
        if (ls >= 0) {
            unsigned char lo[20];
            if (!read_at(a, ls, lo, 20)) { *err = dupmsg("Central Directory corrupt."); goto fail; }
            uint64_t zoff = rd64(lo + 8);
            if (zoff > (uint64_t)INT64_MAX) {
                *err = dupmsg("Offset to Zip64 End Of Central Directory record cannot be held in an Int64.");
                goto fail;
            }
            unsigned char z[56];
            if (!read_at(a, (int64_t)zoff, z, 56) || memcmp(z, z64_sig, 4) != 0) {
                *err = dupmsg("Zip 64 End of Central Directory Record not where indicated.");
                goto fail;
            }
            uint64_t on_disk = rd64(z + 24), total = rd64(z + 32), off = rd64(z + 48);
            a->this_disk = rd32(z + 16);
            if (total > (uint64_t)INT64_MAX) { *err = dupmsg("Number of Entries cannot be held in an Int64."); goto fail; }
            if (off > (uint64_t)INT64_MAX) { *err = dupmsg("Offset to Central Directory cannot be held in an Int64."); goto fail; }
            if (total != on_disk) { *err = dupmsg(SPLIT_MSG); goto fail; }
            expected = total;
            cd_off = off;
        }
    }
    if (cd_off > (uint64_t)a->len) { *err = dupmsg("Offset to Central Directory cannot be held in an Int64."); goto fail; }
    /* записи каталогу - доки є підпис і повний запис */
    int64_t p = (int64_t)cd_off;
    for (;;) {
        unsigned char h[46];
        if (!read_at(a, p, h, 46) || memcmp(h, cd_sig, 4) != 0) break;
        size_t fn = rd16(h + 28), xn = rd16(h + 30), cn = rd16(h + 32);
        if ((uint64_t)p + 46 + fn + xn + cn > (uint64_t)a->len) break;
        unsigned char *var = malloc(fn + xn + 1);
        if (!read_at(a, p + 46, var, fn + xn)) { free(var); break; }
        ZEnt e;
        memset(&e, 0, sizeof e);
        e.platform = h[5];
        e.method = rd16(h + 10);
        e.dostime = rd32(h + 12);
        e.csize = rd32(h + 20);
        e.usize = rd32(h + 24);
        e.disk = rd16(h + 34);
        e.ext = rd32(h + 38);
        e.offset = rd32(h + 42);
        apply_zip64(&e, var + fn, xn, e.usize == 0xFFFFFFFFu, e.csize == 0xFFFFFFFFu,
                    e.offset == 0xFFFFFFFFu, e.disk == 0xFFFF);
        e.name = nxh_utf8_fix(var, fn, &e.nlen);
        free(var);
        if (a->n == a->cap) {
            a->cap = a->cap ? a->cap * 2 : 16;
            a->e = realloc(a->e, a->cap * sizeof *a->e);
        }
        a->e[a->n++] = e;
        p += 46 + (int64_t)(fn + xn + cn);
    }
    if ((uint64_t)a->n != expected) {
        *err = dupmsg("Number of entries expected in End Of Central Directory does not correspond to number of entries in Central Directory.");
        goto fail;
    }
    return a;
fail:
    zarch_free(a);
    return NULL;
}

/* entry.Name порожнє - запис-тека (Windows-архіви: ще '\\' і ':') */
static int ent_is_dir(const ZEnt *e)
{
    if (e->nlen == 0) return 1;
    char c = e->name[e->nlen - 1];
    if (c == '/') return 1;
    return e->platform == 0 && (c == '\\' || c == ':');
}

/* IsOpenable + зсув стиснених даних; NULL - гаразд, інакше текст (free) */
static char *ent_data_offset(ZArch *a, const ZEnt *e, int64_t *data)
{
    if (e->method != 0 && e->method != 8 && e->method != 9) {
        if (e->method == 12) return dupmsg("The archive entry was compressed using BZip2 and is not supported.");
        if (e->method == 14) return dupmsg("The archive entry was compressed using LZMA and is not supported.");
        return dupmsg("The archive entry was compressed using an unsupported compression method.");
    }
    if (e->disk != a->this_disk) return dupmsg(SPLIT_MSG);
    if (e->offset > (uint64_t)a->len) return dupmsg(LFH_CORRUPT);
    unsigned char h[30];
    if (!read_at(a, (int64_t)e->offset, h, 30) || memcmp(h, "PK\3\4", 4) != 0) return dupmsg(LFH_CORRUPT);
    uint64_t d = e->offset + 30 + rd16(h + 26) + rd16(h + 28);
    if (d > (uint64_t)a->len) return dupmsg(LFH_CORRUPT);
    if (e->csize > (uint64_t)a->len || d + e->csize > (uint64_t)a->len) return dupmsg(LFH_CORRUPT);
    *data = (int64_t)d;
    return NULL;
}

/* Розпакування порціями, як DeflateStream.Read у .NET під Stream.CopyTo:
 * вхід читається шматками по 8 КБ, вихід - до 80 КБ за виклик; на хибних
 * даних виклик кидає виняток і його вихід губиться. Тож розпаковане
 * збирається в pend і пишеться у файл лише на межах таких викликів (новий
 * шматок входу, 80 КБ виходу, кінець потоку) - на зіпсованому архіві у
 * файлі лишається стільки ж, скільки лишає C#. */
#define IN_CHUNK 8192
#define OUT_CHUNK 81920

typedef struct {
    ZArch *a;
    uint64_t in_left;
    NxhFile *out;
    uint64_t out_left;
    int capped;
    char *err;
    unsigned char *pend;
    size_t npend;
} XCtx;

static int x_commit(XCtx *x)
{
    if (x->npend && !x->err && nxh_fwrite(x->out, x->pend, x->npend, &x->err) != 0) return -1;
    x->npend = 0;
    return x->err ? -1 : 0;
}

static long x_read(void *c, unsigned char *buf, size_t cap)
{
    XCtx *x = c;
    if (x->pend && x_commit(x) != 0) return -1;
    if (cap > IN_CHUNK) cap = IN_CHUNK;
    if (x->in_left == 0) return 0;
    if (cap > x->in_left) cap = (size_t)x->in_left;
    long n = nxh_fread(x->a->f, buf, cap);
    if (n <= 0) return n < 0 ? -1 : 0;
    x->in_left -= (uint64_t)n;
    return n;
}

static int x_write(void *c, const unsigned char *p, size_t n)
{
    XCtx *x = c;
    int stop = 0;
    if (x->capped && n >= x->out_left) { n = (size_t)x->out_left; stop = 1; }
    if (x->capped) x->out_left -= n;
    if (!x->pend) return (n && nxh_fwrite(x->out, p, n, &x->err) != 0) ? -1 : stop;
    while (n) {
        size_t k = OUT_CHUNK - x->npend;
        if (k > n) k = n;
        memcpy(x->pend + x->npend, p, k);
        x->npend += k;
        p += k;
        n -= k;
        if (x->npend == OUT_CHUNK && x_commit(x) != 0) return -1;
    }
    return stop;
}

/* DOS-час -> поля (неправильна дата - 1980-01-01 00:00, як .NET) */
static void dos_to_tm(uint32_t t, int out[6])
{
    int y = 1980 + (int)(t >> 25), mo = (int)((t >> 21) & 15), d = (int)((t >> 16) & 31);
    int h = (int)((t >> 11) & 31), mi = (int)((t >> 5) & 63), s = (int)(t & 31) * 2;
    static const int mdays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    int ok = t != 0 && mo >= 1 && mo <= 12 && d >= 1 && d <= mdays[mo - 1] + (mo == 2 && leap) && h < 24 && mi < 60 && s < 60;
    if (!ok) { y = 1980; mo = 1; d = 1; h = 0; mi = 0; s = 0; }
    out[0] = y; out[1] = mo; out[2] = d; out[3] = h; out[4] = mi; out[5] = s;
}

/* entry.ExtractToFile(dest, overwrite: true); NULL - гаразд */
static char *extract_to_file(ZArch *a, const ZEnt *e, const char *dest)
{
    char *err = NULL;
    unsigned mode = (e->ext >> 16) & 0777;
    NxhFile *out = nxh_fopen(dest, NXH_FA_WRITE, NXH_FM_CREATE, NXH_FS_NONE, mode, &err);
    if (!out) return err;
    int64_t data;
    err = ent_data_offset(a, e, &data);
    if (err) { nxh_fclose(out); return err; }
    XCtx x;
    memset(&x, 0, sizeof x);
    x.a = a;
    x.out = out;
    x.in_left = e->csize;
    if (nxh_fseek(a->f, data) != 0) { nxh_fclose(out); return dupmsg(LFH_CORRUPT); }
    if (e->method == 0) {
        unsigned char buf[65536];
        long n;
        while ((n = x_read(&x, buf, sizeof buf)) > 0)
            if (x_write(&x, buf, (size_t)n) < 0) break;
    } else {
        x.capped = 1;
        x.out_left = e->usize;
        x.pend = malloc(OUT_CHUNK);
        int rc = e->usize == 0 ? INF_OK : deflate_inflate(e->method == 9, x_read, x_write, &x);
        if (rc != INF_DATA) x_commit(&x);   /* на хибних даних останню порцію втрачено */
        free(x.pend);
        if (rc == INF_DATA && !x.err)
            x.err = dupmsg(e->method == 9 ? "Found invalid data while decoding."
                                          : "The archive entry was compressed using an unsupported compression method.");
        else if (rc == INF_MEM && !x.err) x.err = dupmsg("Insufficient memory to continue the execution of the program.");
        else if (rc == INF_IO && !x.err) x.err = nxh_io_error(nxh_fpath(a->f), 0);
    }
    nxh_fclose(out);
    if (x.err) return x.err;
    int t[6];
    dos_to_tm(e->dostime, t);
    nxh_set_mtime_local(dest, t[0], t[1], t[2], t[3], t[4], t[5]);
    return NULL;
}

/* args[i].ToString()! : null - NullReferenceException */
static int arg_path(NyxVM *vm, NyxVal v, char **out)
{
    if (nyx_type(v) == NYX_T_NULL) { *out = NULL; return nyx_raise(vm, NRE_MSG); }
    *out = nxh_str(vm, v);
    return NYX_OK;
}

static int raise_free(NyxVM *vm, char *msg)
{
    int rc = nyx_raise(vm, msg);
    free(msg);
    return rc;
}

static int starts_with(const char *s, const char *pre)
{
    size_t n = strlen(pre);
    return strncmp(s, pre, n) == 0;
}

NXH_FN(n_zipExtract)
{
    (void)ud;
    NXH_NEED(2);
    char *zp, *dd;
    if (arg_path(vm, argv[0], &zp) != NYX_OK) return NYX_ERR_RUNTIME;
    if (arg_path(vm, argv[1], &dd) != NYX_OK) { free(zp); return NYX_ERR_RUNTIME; }
    char *err = nxh_mkdirs(dd);
    ZArch *a = err ? NULL : zip_open(zp, &err);
    int count = 0;
    if (a) {
        char *full_dest = nxh_full_path(dd);
        size_t fl = strlen(full_dest);
        char *prefix = malloc(fl + 2);
        memcpy(prefix, full_dest, fl);
        prefix[fl] = SEP_CHAR;
        prefix[fl + 1] = 0;
        for (size_t i = 0; i < a->n && !err; i++) {
            ZEnt *e = &a->e[i];
            if (memchr(e->name, 0, e->nlen)) {   /* Path.GetFullPath */
                err = dupmsg("Null character in path. (Parameter 'path')");
                break;
            }
            char *comb = nxh_path_combine(dd, e->name);
            char *dp = nxh_full_path(comb);
            free(comb);
            if (!starts_with(dp, prefix) && strcmp(dp, full_dest) != 0) {
                size_t n = e->nlen + strlen(dd) + 160;
                err = malloc(n);
                snprintf(err, n, "zipExtract: підозрілий шлях у архіві ('%s' веде за межі '%s') - можлива Zip Slip атака",
                         e->name, dd);
            } else if (ent_is_dir(e)) {
                err = nxh_mkdirs(dp);
            } else {
                char *parent = nxh_dirname(dp);
                err = nxh_mkdirs(parent);
                free(parent);
                if (!err) err = extract_to_file(a, e, dp);
                if (!err) count++;
            }
            free(dp);
        }
        free(prefix);
        free(full_dest);
        zarch_free(a);
    }
    free(zp);
    free(dd);
    if (err) return raise_free(vm, err);
    *ret = nyx_number((double)count);
    return NYX_OK;
}

NXH_FN(n_zipEntries)
{
    (void)ud;
    NXH_NEED(1);
    char *zp, *err = NULL;
    if (arg_path(vm, argv[0], &zp) != NYX_OK) return NYX_ERR_RUNTIME;
    ZArch *a = zip_open(zp, &err);
    free(zp);
    if (!a) return raise_free(vm, err);
    NyxVal arr = nyx_array_new(vm);
    for (size_t i = 0; i < a->n; i++) {
        ZEnt *e = &a->e[i];
        /* entry.Name: після останнього '/' (Windows-архіви: і '\\', ':') */
        size_t k = e->nlen;
        while (k > 0 && !(e->name[k - 1] == '/' ||
                          (e->platform == 0 && (e->name[k - 1] == '\\' || e->name[k - 1] == ':')))) k--;
        if (k == e->nlen) continue;
        nyx_array_push(vm, arr, nxh_bytes_to_string(vm, (const unsigned char *)e->name, e->nlen));
    }
    zarch_free(a);
    *ret = arr;
    return NYX_OK;
}

NXH_FN(n_zipExtractEntry)
{
    (void)ud;
    NXH_NEED(3);
    char *zp, *dest, *err = NULL;
    if (arg_path(vm, argv[0], &zp) != NYX_OK) return NYX_ERR_RUNTIME;
    if (nyx_type(argv[1]) == NYX_T_NULL) { free(zp); return nyx_raise(vm, NRE_MSG); }
    size_t nl;
    char *name = nxh_arg_bytes(vm, argv[1], &nl);
    if (arg_path(vm, argv[2], &dest) != NYX_OK) { free(zp); free(name); return NYX_ERR_RUNTIME; }
    ZArch *a = zip_open(zp, &err);
    int found = 0;
    if (a) {
        ZEnt *e = NULL;
        for (size_t i = 0; i < a->n && !e; i++)   /* GetEntry - перший з таким іменем */
            if (a->e[i].nlen == nl && memcmp(a->e[i].name, name, nl) == 0) e = &a->e[i];
        if (e) {
            found = 1;
            char *full = nxh_full_path(dest);
            char *dir = nxh_dirname(full);
            if (*dir) err = nxh_mkdirs(dir);
            free(dir);
            free(full);
            if (!err) err = extract_to_file(a, e, dest);
        }
        zarch_free(a);
    }
    free(zp);
    free(name);
    free(dest);
    if (err) return raise_free(vm, err);
    *ret = nyx_bool(found);
    return NYX_OK;
}

/* ==================== Запис ==================== */
typedef struct {
    char *name;
    size_t nlen;
    uint32_t dostime, crc, ext;
    uint64_t csize, usize, offset;
    unsigned method, flags, needed;
} WEnt;

typedef struct {
    NxhFile *f;
    uint64_t pos;
    WEnt *e;
    size_t n, cap;
    char *err;
    /* поточний файл */
    NxhFile *src;
    uint32_t crc;
    uint64_t in_total, out_total;
} ZW;

static int zw_write(ZW *w, const void *p, size_t n)
{
    if (w->err) return -1;
    if (nxh_fwrite(w->f, p, n, &w->err) != 0) return -1;
    w->pos += n;
    return 0;
}

static uint32_t dos_time(int64_t t)
{
    int v[6];
    nxh_local_time(t, v);
    if (v[0] < 1980 || v[0] > 2107) { v[0] = 1980; v[1] = 1; v[2] = 1; v[3] = v[4] = v[5] = 0; }
    return ((uint32_t)(v[0] - 1980) << 25) | ((uint32_t)v[1] << 21) | ((uint32_t)v[2] << 16) |
           ((uint32_t)v[3] << 11) | ((uint32_t)v[4] << 5) | ((uint32_t)v[5] / 2);
}

static int is_ascii(const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++) if ((unsigned char)s[i] >= 0x80) return 0;
    return 1;
}

static WEnt *zw_add(ZW *w, const char *name)
{
    if (w->n == w->cap) {
        w->cap = w->cap ? w->cap * 2 : 32;
        w->e = realloc(w->e, w->cap * sizeof *w->e);
    }
    WEnt *e = &w->e[w->n++];
    memset(e, 0, sizeof *e);
    e->name = dupstr(name);
    e->nlen = strlen(name);
    e->flags = is_ascii(name, e->nlen) ? 0 : 0x0800;
    e->needed = 20;
    e->offset = w->pos;
    return e;
}

static int zw_local_header(ZW *w, WEnt *e, int zip64)
{
    unsigned char h[30 + 20];
    memset(h, 0, sizeof h);
    memcpy(h, "PK\3\4", 4);
    wr16(h + 4, e->needed);
    wr16(h + 6, e->flags);
    wr16(h + 8, e->method);
    wr32(h + 10, e->dostime);
    wr32(h + 14, e->crc);
    wr32(h + 18, zip64 ? 0xFFFFFFFFu : (uint32_t)e->csize);
    wr32(h + 22, zip64 ? 0xFFFFFFFFu : (uint32_t)e->usize);
    wr16(h + 26, (unsigned)e->nlen);
    wr16(h + 28, zip64 ? 20 : 0);
    if (zw_write(w, h, 30) != 0 || zw_write(w, e->name, e->nlen) != 0) return -1;
    if (zip64) {
        unsigned char x[20];
        wr16(x, 1);
        wr16(x + 2, 16);
        wr64(x + 4, e->usize);
        wr64(x + 12, e->csize);
        if (zw_write(w, x, 20) != 0) return -1;
    }
    return 0;
}

static long c_read(void *c, unsigned char *buf, size_t cap)
{
    ZW *w = c;
    long n = nxh_fread(w->src, buf, cap);
    if (n < 0) { if (!w->err) w->err = nxh_io_error(nxh_fpath(w->src), 0); return -1; }
    w->crc = zip_crc32(w->crc, buf, (size_t)n);
    w->in_total += (uint64_t)n;
    return n;
}

static int c_write(void *c, const unsigned char *p, size_t n)
{
    ZW *w = c;
    w->out_total += n;
    return zw_write(w, p, n) == 0 ? 0 : -1;
}

/* DoCreateEntryFromFile; NULL - гаразд */
static char *zw_file(ZW *w, const char *path, const char *name)
{
    char *err = NULL;
    NxhFile *src = nxh_fopen(path, NXH_FA_READ, NXH_FM_OPEN, NXH_FS_READ, 0, &err);
    if (!src) return err;
    unsigned mode = 0;
    int64_t mtime = 0;
    nxh_fstat(src, &mode, &mtime);
    int64_t size = nxh_fsize(src);
    WEnt *e = zw_add(w, name);
    e->dostime = dos_time(mtime);
#ifndef _WIN32
    e->ext = (uint32_t)(mode & 0xFFFF) << 16;
#endif
    int zip64 = size >= 0xFFFF0000LL;
    if (zip64) e->needed = 45;
    e->method = size == 0 ? 0 : 8;
    uint64_t hdr = w->pos;
    if (zw_local_header(w, e, zip64) != 0) { nxh_fclose(src); return w->err; }
    if (size != 0) {
        w->src = src;
        w->crc = 0;
        w->in_total = w->out_total = 0;
        int rc = deflate_compress(c_read, c_write, w);
        w->src = NULL;
        if (rc != 0 || w->err) {
            nxh_fclose(src);
            return w->err ? w->err : dupmsg("Insufficient memory to continue the execution of the program.");
        }
        e->crc = w->crc;
        e->usize = w->in_total;
        e->csize = w->out_total;
        if (!zip64 && (e->usize >= 0xFFFFFFFFu || e->csize >= 0xFFFFFFFFu)) {
            nxh_fclose(src);
            size_t n = strlen(path) + 64;
            char *m = malloc(n);
            snprintf(m, n, "Файл змінився під час стиснення: '%s'", path);
            return m;
        }
        /* справжні crc і розміри - у локальний заголовок */
        uint64_t end = w->pos;
        unsigned char fix[12];
        wr32(fix, e->crc);
        wr32(fix + 4, zip64 ? 0xFFFFFFFFu : (uint32_t)e->csize);
        wr32(fix + 8, zip64 ? 0xFFFFFFFFu : (uint32_t)e->usize);
        int ok = nxh_fseek(w->f, (int64_t)hdr + 14) == 0 && nxh_fwrite(w->f, fix, 12, &w->err) == 0;
        if (ok && zip64) {
            unsigned char x[16];
            wr64(x, e->usize);
            wr64(x + 8, e->csize);
            ok = nxh_fseek(w->f, (int64_t)hdr + 30 + (int64_t)e->nlen + 4) == 0 && nxh_fwrite(w->f, x, 16, &w->err) == 0;
        }
        if (ok) ok = nxh_fseek(w->f, (int64_t)end) == 0;
        if (!ok) {
            nxh_fclose(src);
            return w->err ? w->err : nxh_io_error(nxh_fpath(w->f), 0);
        }
    }
    nxh_fclose(src);
    return NULL;
}

static char *zw_dir(ZW *w, const char *name)
{
    size_t n = strlen(name);
    char *nm = malloc(n + 2);
    memcpy(nm, name, n);
    nm[n] = '/';
    nm[n + 1] = 0;
    WEnt *e = zw_add(w, nm);
    free(nm);
    e->dostime = dos_time((int64_t)time(NULL));
#ifndef _WIN32
    e->ext = 040755u << 16;    /* як DefaultDirectoryExternalAttributes у .NET */
#endif
    return zw_local_header(w, e, 0) == 0 ? NULL : w->err;
}

/* центральний каталог і кінець архіву (Dispose ZipArchive) */
static char *zw_finish(ZW *w)
{
    uint64_t cd_start = w->pos;
    for (size_t i = 0; i < w->n && !w->err; i++) {
        WEnt *e = &w->e[i];
        int bu = e->usize >= 0xFFFFFFFFu, bc = e->csize >= 0xFFFFFFFFu, bo = e->offset >= 0xFFFFFFFFu;
        unsigned char x[28];
        size_t xn = 0;
        if (bu || bc || bo) {
            xn = 4;
            if (bu) { wr64(x + xn, e->usize); xn += 8; }
            if (bc) { wr64(x + xn, e->csize); xn += 8; }
            if (bo) { wr64(x + xn, e->offset); xn += 8; }
            wr16(x, 1);
            wr16(x + 2, (unsigned)(xn - 4));
        }
        unsigned needed = xn ? 45 : e->needed;
        unsigned char h[46];
        memset(h, 0, sizeof h);
        memcpy(h, "PK\1\2", 4);
        wr16(h + 4, (MADE_BY & 0xFF00) | (needed > 20 ? needed : 20));
        wr16(h + 6, needed);
        wr16(h + 8, e->flags);
        wr16(h + 10, e->method);
        wr32(h + 12, e->dostime);
        wr32(h + 16, e->crc);
        wr32(h + 20, bc ? 0xFFFFFFFFu : (uint32_t)e->csize);
        wr32(h + 24, bu ? 0xFFFFFFFFu : (uint32_t)e->usize);
        wr16(h + 28, (unsigned)e->nlen);
        wr16(h + 30, (unsigned)xn);
        wr32(h + 38, e->ext);
        wr32(h + 42, bo ? 0xFFFFFFFFu : (uint32_t)e->offset);
        zw_write(w, h, 46);
        zw_write(w, e->name, e->nlen);
        if (xn) zw_write(w, x, xn);
    }
    uint64_t cd_end = w->pos, cd_size = cd_end - cd_start, count = w->n;
    int z64 = count >= 0xFFFF || cd_start >= 0xFFFFFFFFu || cd_size >= 0xFFFFFFFFu;
    if (z64 && !w->err) {
        unsigned char z[56 + 20];
        memset(z, 0, sizeof z);
        memcpy(z, "PK\6\6", 4);
        wr64(z + 4, 44);
        wr16(z + 12, (MADE_BY & 0xFF00) | 45);
        wr16(z + 14, 45);
        wr64(z + 24, count);
        wr64(z + 32, count);
        wr64(z + 40, cd_size);
        wr64(z + 48, cd_start);
        memcpy(z + 56, "PK\6\7", 4);
        wr64(z + 64, cd_end);
        wr32(z + 72, 1);
        zw_write(w, z, sizeof z);
    }
    unsigned char eo[22];
    memset(eo, 0, sizeof eo);
    memcpy(eo, "PK\5\6", 4);
    wr16(eo + 8, count >= 0xFFFF ? 0xFFFF : (unsigned)count);
    wr16(eo + 10, count >= 0xFFFF ? 0xFFFF : (unsigned)count);
    wr32(eo + 12, cd_size >= 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)cd_size);
    wr32(eo + 16, cd_start >= 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)cd_start);
    zw_write(w, eo, 22);
    char *err = w->err;
    w->err = NULL;
    return err;
}

/* ZipFile.CreateFromDirectory: обхід у ширину, як FileSystemEnumerator */
static char *zw_tree(ZW *w, const char *root)
{
    size_t qn = 0, qcap = 16, qi = 0;
    char **qfull = malloc(qcap * sizeof(char *)), **qrel = malloc(qcap * sizeof(char *));
    qfull[qn] = dupstr(root);
    qrel[qn++] = dupstr("");
    char *err = NULL;
    while (qi < qn && !err) {
        char *dir = qfull[qi], *rel = qrel[qi];
        qi++;
        NxhDir *d = nxh_dir_open(dir, &err);
        if (d) {
            const char *nm;
            int is_dir, is_link;
            while (!err && (nm = nxh_dir_next(d, &is_dir, &is_link)) != NULL) {
                size_t fixed_len;
                char *fixed = nxh_utf8_fix((const unsigned char *)nm, strlen(nm), &fixed_len);
                char *full = nxh_path_combine(dir, fixed);
                size_t rl = strlen(rel);
                char *r = malloc(rl + fixed_len + 2);
                if (rl) { memcpy(r, rel, rl); r[rl] = '/'; memcpy(r + rl + 1, fixed, fixed_len + 1); }
                else memcpy(r, fixed, fixed_len + 1);
                free(fixed);
                if (is_dir) {
                    /* IsDirEmpty */
                    char *e2 = NULL;
                    NxhDir *sd = nxh_dir_open(full, &e2);
                    if (!sd) err = e2;
                    else {
                        int dd, dl;
                        int empty = nxh_dir_next(sd, &dd, &dl) == NULL;
                        nxh_dir_close(sd);
                        if (empty) err = zw_dir(w, r);
                    }
                    if (qn == qcap) {
                        qcap *= 2;
                        qfull = realloc(qfull, qcap * sizeof(char *));
                        qrel = realloc(qrel, qcap * sizeof(char *));
                    }
                    qfull[qn] = full;
                    qrel[qn++] = r;
                    full = r = NULL;
                } else {
                    err = zw_file(w, full, r);
                }
                free(full);
                free(r);
            }
            nxh_dir_close(d);
        }
    }
    for (size_t i = 0; i < qn; i++) { free(qfull[i]); free(qrel[i]); }
    free(qfull);
    free(qrel);
    return err;
}

NXH_FN(n_zipCreate)
{
    (void)ud;
    (void)ret;
    NXH_NEED(2);
    char *zp, *sd;
    if (arg_path(vm, argv[0], &zp) != NYX_OK) return NYX_ERR_RUNTIME;
    if (arg_path(vm, argv[1], &sd) != NYX_OK) { free(zp); return NYX_ERR_RUNTIME; }
    char *err = NULL;
    if (nxh_path_kind(zp) == 1) err = nxh_delete_file(zp);
    if (!err && !*sd) err = dupmsg("The value cannot be an empty string. (Parameter 'path')");
    ZW w;
    memset(&w, 0, sizeof w);
    if (!err) w.f = nxh_fopen(zp, NXH_FA_WRITE, NXH_FM_CREATE_NEW, NXH_FS_NONE, 0, &err);
    if (w.f) {
        char *root = nxh_full_path(sd);
        size_t rl = strlen(root);
        while (rl > 1 && IS_SEP(root[rl - 1])
#ifdef _WIN32
               && root[rl - 2] != ':'
#endif
               ) root[--rl] = 0;   /* "тека/" - як "тека" (корінь лишається) */
        err = zw_tree(&w, root);
        free(root);
        char *e2 = zw_finish(&w);
        if (!err) err = e2;
        else free(e2);
        nxh_fclose(w.f);
    }
    for (size_t i = 0; i < w.n; i++) free(w.e[i].name);
    free(w.e);
    free(zp);
    free(sd);
    if (err) return raise_free(vm, err);
    return NYX_OK;
}

void nxh_register_zip(NyxVM *vm)
{
    nyx_register(vm, "zipExtract", -1, n_zipExtract, NULL);
    nyx_register(vm, "zipEntries", -1, n_zipEntries, NULL);
    nyx_register(vm, "zipExtractEntry", -1, n_zipExtractEntry, NULL);
    nyx_register(vm, "zipCreate", -1, n_zipCreate, NULL);
}
