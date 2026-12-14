/* nxhost/tar.c - tar і tar.gz: tarExtract(архів, тека[, ліміт байтів]) -> кількість файлів,
 * tarEntries(архів) -> імена файлів. Та сама поведінка й тексти помилок, що в C#
 * (Runtime/Modules/TarExtractor.cs) і lib/sys/tar.nx.
 *
 * gzip - за байтами 1f 8b (інакше звичайний tar); потік розпаковується deflate_inflate і подається
 * в автомат порціями, тож пам'ять не залежить від розміру архіву. Заголовки: ustar (з префіксом),
 * GNU ('L' довге ім'я, 'K' довге посилання, base-256 розміри), pax ('x': path, linkpath, size;
 * 'g' пропускається). Записи: файл ('0', нуль, '7'), тека ('5'), символічне посилання ('2'),
 * жорстке ('1': копія вже розпакованого файлу); решту пропускаємо. Контрольна сума заголовка
 * перевіряється; кінець - два нульові блоки, обрізаний архів - помилка. Права: файл з будь-яким
 * бітом виконання - 0755, інакше 0644; теки - 0755; час зміни не відновлюється.
 *
 * Архів з інтернету недовірений: шлях запису - відносний, без "..", "X:", '\', нуль-байта;
 * ціль символічного посилання - відносна, ".." лише на початку й не вище за теку призначення;
 * жоден запис не пишеться крізь символічне посилання (кожна складова шляху - lstat, вона має бути
 * текою; файл відкривається з O_NOFOLLOW). Ліміти: розпаковане - maxBytes (типово 4 ГБ),
 * записів - 200000, службовий запис - 1 МБ; розміри з заголовка перевіряються на переповнення. */
#include "host.h"
#include "tar.h"
#include "deflate.h"
#include "db_zip_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <errno.h>
#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#define NRE_MSG "Object reference not set to an instance of an object."
#define MAX_FILES 200000
#define MAX_META (1024 * 1024)
#define DEF_MAX 4294967296LL

enum { S_HDR, S_DATA, S_META, S_PAD, S_END };

typedef struct {
    char *p;
    size_t n, cap;
} Buf;

typedef struct {
    int extract;
    const char *fn;
    char *dest;
    long long max_bytes;
    int state;
    unsigned char hdr[512];
    int hn, zeros;
    long long remain, pad, total, entries, count, names_bytes;
    char **names;
    size_t nnames, capnames;
    int meta_kind;
    Buf meta;
    char *long_name, *long_link, *pax_path, *pax_link;
    long long pax_size;
    int out_fd;                  /* -1 - нема; у режимі списку - теж -1 */
    NxhFile *out_f;              /* Windows */
    int out_open;
    char *cur_path;
    int cur_exec;
    char *last_dir;
    char *err;
} Tar;

static void buf_add(Buf *b, const void *d, size_t n)
{
    if (b->n + n + 1 > b->cap) {
        b->cap = (b->n + n + 1) * 2;
        b->p = realloc(b->p, b->cap);
    }
    memcpy(b->p + b->n, d, n);
    b->n += n;
    b->p[b->n] = 0;
}

static char *dupn(const char *s, size_t n)
{
    char *r = malloc(n + 1);
    memcpy(r, s, n);
    r[n] = 0;
    return r;
}

static char *dups(const char *s) { return dupn(s, strlen(s)); }

static int fail(Tar *t, const char *a, const char *b, const char *c)
{
    if (t->err) return -1;
    size_t n = strlen(t->fn) + 2 + strlen(a) + strlen(b) + strlen(c) + 1;
    t->err = malloc(n);
    /* a і c порожні - помилка ОС як є (текст .NET), без префікса */
    if (!*a && !*c) snprintf(t->err, n, "%s", b);
    else snprintf(t->err, n, "%s: %s%s%s", t->fn, a, b, c);
    return -1;
}

static int fail_os(Tar *t, const char *path, int code, int dir_error)
{
    char *m = nxh_io_error_code(path, code, dir_error);
    fail(t, "", m, "");
    free(m);
    return -1;
}

static int unsafe(Tar *t, const char *name)
{
    return fail(t, "підозрілий шлях у архіві ('", name, "') - можлива атака через шляхи");
}

/* ---------- числа ---------- */

static long long oct(const unsigned char *p, int n)
{
    int i = 0;
    while (i < n && p[i] == ' ') i++;
    long long v = 0;
    int digits = 0;
    while (i < n && p[i] >= '0' && p[i] <= '7') {
        if (v > 1152921504606846975LL) return -1;
        v = v * 8 + (p[i] - '0');
        digits++;
        i++;
    }
    if (!digits) return -1;
    while (i < n && (p[i] == ' ' || p[i] == 0)) i++;
    return i < n ? -1 : v;
}

static long long size_field(const unsigned char *p, int n)
{
    if (!(p[0] & 128)) return oct(p, n);
    if (p[0] & 64) return -1;
    long long v = p[0] & 63;
    for (int i = 1; i < n; i++) {
        if (v > 36028797018963967LL) return -1;
        v = v * 256 + p[i];
    }
    return v;
}

/* ---------- шляхи ---------- */

static int is_alpha(int c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }

/* відносний нормалізований шлях (free); NULL - небезпечний */
static char *norm(const char *name)
{
    size_t n = strlen(name);
    if (n == 0) return dups("");
    if (name[0] == '/') return NULL;
    if (n >= 2 && name[1] == ':' && is_alpha((unsigned char)name[0])) return NULL;
    char *out = malloc(n + 1);
    size_t on = 0;
    size_t i = 0;
    int comps = 0;
    while (i < n) {
        if (name[i] == '/') { i++; continue; }
        size_t st = i;
        while (i < n && name[i] != '/') {
            if (name[i] == '\\') { free(out); return NULL; }
#ifdef _WIN32
            if (name[i] == ':') { free(out); return NULL; }
#endif
            i++;
        }
        size_t l = i - st;
        if (l == 1 && name[st] == '.') continue;
        if (l == 2 && name[st] == '.' && name[st + 1] == '.') { free(out); return NULL; }
        if (on) out[on++] = '/';
        memcpy(out + on, name + st, l);
        on += l;
        if (++comps > 128) { free(out); return NULL; }
    }
    out[on] = 0;
    if (on > 2048) { free(out); return NULL; }
    return out;
}

static int link_ok(const char *rel, const char *target)
{
    size_t n = strlen(target);
    if (n == 0 || target[0] == '/') return 0;
    if (n >= 2 && target[1] == ':' && is_alpha((unsigned char)target[0])) return 0;
    long depth = 0;
    for (const char *q = rel; *q; q++) if (*q == '/') depth++;
    int names = 0;
    size_t i = 0;
    while (i < n) {
        if (target[i] == '\\') return 0;
        if (target[i] == '/') { i++; continue; }
        size_t st = i;
        while (i < n && target[i] != '/') {
            if (target[i] == '\\') return 0;
            i++;
        }
        size_t l = i - st;
        if (l == 1 && target[st] == '.') continue;
        if (l == 2 && target[st] == '.' && target[st + 1] == '.') {
            if (names) return 0;
            if (--depth < 0) return 0;
        } else names = 1;
    }
    return 1;
}

static char *join(const char *dest, const char *rel)
{
    size_t dl = strlen(dest), rl = strlen(rel);
    char *r = malloc(dl + rl + 2);
    memcpy(r, dest, dl);
    size_t k = dl;
    if (!k || (dest[k - 1] != '/' && dest[k - 1] != '\\')) r[k++] = '/';
    memcpy(r + k, rel, rl + 1);
    return r;
}

/* ---------- файлова система ---------- */

/* -1 - помилка (errno), 0 - нема, 1 - звичайний файл, 2 - тека, 3 - посилання чи інше (lstat) */
static int lst(const char *p)
{
#ifdef _WIN32
    return nxh_path_kind(p);
#else
    struct stat st;
    if (lstat(p, &st) != 0) return errno == ENOENT ? 0 : -1;
    if (S_ISDIR(st.st_mode)) return 2;
    if (S_ISREG(st.st_mode)) return 1;
    return 3;
#endif
}

/* індекс першої неперевіреної складової rel щодо уже перевіреної теки ld; > strlen(rel) - усе перевірено */
static size_t common_prefix(const char *rel, const char *ld)
{
    size_t j = 0, from = 0;
    while (rel[j] && rel[j] == ld[j]) {
        if (rel[j] == '/') from = j + 1;
        j++;
    }
    if (!rel[j] && (!ld[j] || ld[j] == '/')) return j + 1;
    if (!ld[j] && rel[j] == '/') return j + 1;
    return from;
}

static int walk(Tar *t, const char *rel, int create, int include_last)
{
    size_t n = strlen(rel), from = 0;
    if (t->last_dir && create) {
        from = common_prefix(rel, t->last_dir);
        if (from > n) return 0;       /* усе вже перевірено */
    }
    char *full = join(t->dest, rel);
    size_t base = strlen(full) - n;
    size_t i = from;
    int rc = 0;
    while (i < n && !rc) {
        size_t j = i;
        while (j < n && rel[j] != '/') j++;
        int last = j >= n;
        if (last && !include_last) break;
        char c = full[base + j];
        full[base + j] = 0;
        int k = lst(full);
        if (k == 0) {
            if (create) {
#ifdef _WIN32
                char *me = nxh_mkdirs(full);
                if (me) { fail(t, "", me, ""); free(me); rc = -1; }
#else
                if (mkdir(full, 0755) != 0 && errno != EEXIST) {
                    char *me = nxh_io_error_code(full, errno, 1);
                    fail(t, "", me, "");
                    free(me);
                    rc = -1;
                }
#endif
            } else rc = fail(t, "не знайдено '", rel, "'");
        } else if (k < 0) rc = fail_os(t, full, errno, 0);
        else if (k != 2) rc = fail(t, "'", rel, "' проходить крізь символічне посилання або файл");
        full[base + j] = c;
        i = j + 1;
    }
    free(full);
    if (!rc && create) {
        if (include_last) { free(t->last_dir); t->last_dir = dups(rel); }
        else {
            size_t k = n;
            while (k > 0 && rel[k - 1] != '/') k--;
            if (k > 0) { free(t->last_dir); t->last_dir = dupn(rel, k - 1); }
        }
    }
    return rc;
}

/* на місці файлу/посилання (не теки) звільнити шлях */
static int clear_path(Tar *t, const char *full, const char *rel)
{
    int k = lst(full);
    if (k == 0) return 0;
    if (k < 0) return fail_os(t, full, errno, 0);
    if (k == 2) return fail(t, "'", rel, "' - тека, а в архіві не тека");
    char *e = nxh_delete_file(full);
    if (e) { fail(t, "", e, ""); free(e); return -1; }
    return 0;
}

static void do_chmod(const char *full, int exec)
{
#ifndef _WIN32
    chmod(full, exec ? 0755 : 0644);
#else
    (void)full; (void)exec;
#endif
}

static int out_create(Tar *t, const char *full, int *fd, NxhFile **f)
{
    *fd = -1;
    *f = NULL;
#ifdef _WIN32
    char *err = NULL;
    *f = nxh_fopen(full, NXH_FA_WRITE, NXH_FM_CREATE, NXH_FS_NONE, 0, &err);
    if (!*f) { fail(t, "", err, ""); free(err); return -1; }
    return 0;
#else
    int o = O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW;
#ifdef O_CLOEXEC
    o |= O_CLOEXEC;
#endif
    *fd = open(full, o, 0644);
    if (*fd < 0) return fail_os(t, full, errno, 0);
    return 0;
#endif
}

static int out_write(Tar *t, int fd, NxhFile *f, const unsigned char *p, size_t n)
{
#ifdef _WIN32
    (void)fd;
    char *err = NULL;
    if (nxh_fwrite(f, p, n, &err) != 0) { fail(t, "", err, ""); free(err); return -1; }
    return 0;
#else
    (void)f;
    size_t put = 0;
    while (put < n) {
        ssize_t k = write(fd, p + put, n - put);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return fail_os(t, "", k < 0 ? errno : ENOSPC, 0);
        put += (size_t)k;
    }
    return 0;
#endif
}

static void out_close(int fd, NxhFile *f)
{
#ifdef _WIN32
    (void)fd;
    if (f) nxh_fclose(f);
#else
    (void)f;
    if (fd >= 0) close(fd);
#endif
}

/* ---------- службові записи ---------- */

static int pax(Tar *t)
{
    const unsigned char *d = (const unsigned char *)t->meta.p;
    size_t n = t->meta.n, i = 0;
    while (i < n) {
        long long l = 0;
        size_t j = i;
        while (j < n && d[j] >= '0' && d[j] <= '9') {
            l = l * 10 + (d[j] - '0');
            if (l > 2000000) return fail(t, "неправильний pax-запис", "", "");
            j++;
        }
        long long end = (long long)i + l;
        if (j == i || j >= n || d[j] != ' ' || end > (long long)n || end <= (long long)j + 2 || d[end - 1] != '\n')
            return fail(t, "неправильний pax-запис", "", "");
        size_t ks = j + 1, ke = ks;
        while (ke < (size_t)end - 1 && d[ke] != '=') ke++;
        if (ke >= (size_t)end - 1) return fail(t, "неправильний pax-запис", "", "");
        size_t vs = ke + 1, vl = (size_t)end - 1 - vs, kl = ke - ks;
        if (kl >= 10 && !memcmp(d + ks, "GNU.sparse", 10)) return fail(t, "розріджені файли не підтримуються", "", "");
        if ((kl == 4 && !memcmp(d + ks, "path", 4)) || (kl == 8 && !memcmp(d + ks, "linkpath", 8))) {
            char *v = dupn((const char *)d + vs, vl);
            if (strlen(v) != vl) { free(v); return fail(t, "нуль-байт в імені pax", "", ""); }
            if (kl == 4) { free(t->pax_path); t->pax_path = v; }
            else { free(t->pax_link); t->pax_link = v; }
        } else if (kl == 4 && !memcmp(d + ks, "size", 4)) {
            long long sz = 0;
            if (vl == 0) return fail(t, "неправильний розмір у заголовку", "", "");
            for (size_t k = 0; k < vl; k++) {
                int c = d[vs + k];
                if (c < '0' || c > '9' || sz > 460000000000000000LL)
                    return fail(t, "неправильний розмір у заголовку", "", "");
                sz = sz * 10 + (c - '0');
            }
            t->pax_size = sz;
        }
        i = (size_t)end;
    }
    return 0;
}

/* ---------- автомат ---------- */

static int done(Tar *t);

static int begin(Tar *t, int st, long long size)
{
    t->state = st;
    t->remain = size;
    long long r = size % 512;
    t->pad = r ? 512 - r : 0;
    if (size == 0) return done(t);
    return 0;
}

static int skip(Tar *t, long long size)
{
    long long r = size % 512;
    t->pad = r ? 512 - r : 0;
    t->state = S_PAD;
    t->remain = size + t->pad;
    if (t->remain == 0) t->state = S_HDR;
    return 0;
}

static int done(Tar *t)
{
    int st = t->state;
    if (st == S_DATA) {
        if (t->out_open) {
            out_close(t->out_fd, t->out_f);
            t->out_open = 0;
            do_chmod(t->cur_path, t->cur_exec);
        }
        free(t->cur_path);
        t->cur_path = NULL;
        t->count++;
    } else if (st == S_META) {
        int rc = 0;
        if (t->meta_kind == 'L' || t->meta_kind == 'K') {
            char *s = dupn(t->meta.p ? t->meta.p : "", t->meta.p ? strlen(t->meta.p) : 0);
            if (t->meta_kind == 'L') { free(t->long_name); t->long_name = s; }
            else { free(t->long_link); t->long_link = s; }
        } else rc = pax(t);
        t->meta.n = 0;
        if (t->meta.p) t->meta.p[0] = 0;
        if (rc) return rc;
    }
    if (st != S_PAD && t->pad > 0) {
        t->state = S_PAD;
        t->remain = t->pad;
        return 0;
    }
    t->state = S_HDR;
    return 0;
}

static int limit(Tar *t, long long size)
{
    if (size < 0 || size > t->max_bytes - t->total) {
        char m[96];
        snprintf(m, sizeof m, "розпаковане перевищує ліміт (%lld байтів)", t->max_bytes);
        return fail(t, m, "", "");
    }
    t->total += size;
    return 0;
}

static long long sum(const unsigned char *h, int is_signed)
{
    long long s = 0;
    for (int i = 0; i < 512; i++) {
        long long c = (i >= 148 && i < 156) ? 32 : h[i];
        if (is_signed && c > 127) c -= 256;
        s += c;
    }
    return s;
}

static int copy_hard(Tar *t, const char *src_rel, const char *rel, int exec)
{
    if (walk(t, src_rel, 0, 0)) return -1;
    char *sfull = join(t->dest, src_rel);
    if (lst(sfull) != 1) {
        free(sfull);
        return fail(t, "ціль жорсткого посилання '", src_rel, "' не є розпакованим файлом");
    }
    NxhFile *sf = NULL;
    char *err = NULL;
    sf = nxh_fopen(sfull, NXH_FA_READ, NXH_FM_OPEN, NXH_FS_READ, 0, &err);
    free(sfull);
    if (!sf) { fail(t, "", err, ""); free(err); return -1; }
    char *full = join(t->dest, rel);
    int rc = 0;
    int fd = -1;
    NxhFile *of = NULL;
    if (walk(t, rel, 1, 0) || clear_path(t, full, rel) || out_create(t, full, &fd, &of)) rc = -1;
    if (!rc) {
        unsigned char *buf = malloc(65536);
        for (;;) {
            long k = nxh_fread(sf, buf, 65536);
            if (k < 0) { rc = fail_os(t, rel, EIO, 0); break; }
            if (k == 0) break;
            if (limit(t, k)) { rc = -1; break; }
            if (out_write(t, fd, of, buf, (size_t)k)) { rc = -1; break; }
        }
        free(buf);
        out_close(fd, of);
        if (!rc) do_chmod(full, exec);
    }
    nxh_fclose(sf);
    free(full);
    return rc;
}

static int add_name(Tar *t, const char *rel)
{
    t->names_bytes += (long long)strlen(rel) + 16;
    if (t->names_bytes > 67108864LL) return fail(t, "імена файлів перевищують 64 МБ", "", "");
    if (t->nnames == t->capnames) {
        t->capnames = t->capnames ? t->capnames * 2 : 64;
        t->names = realloc(t->names, t->capnames * sizeof(char *));
    }
    t->names[t->nnames++] = dups(rel);
    return 0;
}

static int entry(Tar *t, int tf, const char *nm, const char *lk, long long size, int exec)
{
    size_t nl = strlen(nm);
    int is_file = tf == '0' || tf == 0 || tf == '7';
    int is_dir = tf == '5' || (is_file && nl > 0 && nm[nl - 1] == '/');
    if (is_dir) is_file = 0;
    int is_sym = tf == '2', is_hard = tf == '1';
    if (is_hard) size = 0;
    char *rel = norm(nm);
    if (!rel) return unsafe(t, nm);
    int rc = 0;
    if (!is_file && !is_dir && !is_sym && !is_hard) {
        free(rel);
        if (limit(t, size)) return -1;
        return skip(t, size);
    }
    if (is_file) {
        if (!rel[0]) { free(rel); return fail(t, "порожнє ім'я файлу в архіві", "", ""); }
        if (limit(t, size)) { free(rel); return -1; }
        if (t->extract) {
            char *full = join(t->dest, rel);
            if (walk(t, rel, 1, 0) || clear_path(t, full, rel) || out_create(t, full, &t->out_fd, &t->out_f)) {
                free(full);
                free(rel);
                return -1;
            }
            t->out_open = 1;
            t->cur_path = full;
            t->cur_exec = exec;
        } else if (add_name(t, rel)) { free(rel); return -1; }
        free(rel);
        return begin(t, S_DATA, size);
    }
    if (is_dir) {
        if (limit(t, size)) { free(rel); return -1; }
        if (t->extract && rel[0]) rc = walk(t, rel, 1, 1);
        free(rel);
        if (rc) return rc;
        return skip(t, size);
    }
    if (is_sym) {
        if (!rel[0] || !link_ok(rel, lk)) {
            rc = fail(t, "символічне посилання '", nm, "' веде за межі теки призначення або неправильне");
            free(rel);
            return rc;
        }
        if (limit(t, size)) { free(rel); return -1; }
#ifndef _WIN32
        if (t->extract) {
            char *full = join(t->dest, rel);
            if (walk(t, rel, 1, 0) || clear_path(t, full, rel)) rc = -1;
            else if (symlink(lk, full) != 0) rc = fail_os(t, full, errno, 0);
            free(full);
        }
#endif
        free(rel);
        if (rc) return rc;
        return skip(t, size);
    }
    char *src = norm(lk);
    if (!src) { free(rel); return unsafe(t, lk); }
    if (!rel[0] || !src[0]) {
        free(rel);
        free(src);
        return fail(t, "неправильне жорстке посилання '", nm, "'");
    }
    if (t->extract) {
        if (strcmp(rel, src)) rc = copy_hard(t, src, rel, exec);
        if (!rc) t->count++;
    } else {
        rc = add_name(t, rel);
        t->count++;
    }
    free(rel);
    free(src);
    return rc;
}

static size_t cstr_len(const unsigned char *p, size_t max)
{
    size_t n = 0;
    while (n < max && p[n]) n++;
    return n;
}

static int header(Tar *t)
{
    const unsigned char *h = t->hdr;
    int zero = 1;
    for (int i = 0; i < 512; i++) if (h[i]) { zero = 0; break; }
    if (zero) {
        if (++t->zeros >= 2) t->state = S_END;
        return 0;
    }
    t->zeros = 0;
    long long want = oct(h + 148, 8);
    if (want < 0 || (want != sum(h, 0) && want != sum(h, 1)))
        return fail(t, "неправильна контрольна сума заголовка", "", "");
    /* заголовок теж рахується в ліміт: нескінченна черга порожніх записів - теж бомба */
    if (limit(t, 512)) return -1;
    long long size = size_field(h + 124, 12);
    if (size < 0) return fail(t, "неправильний розмір у заголовку", "", "");
    int tf = h[156];
    if (tf == 'L' || tf == 'K' || tf == 'x') {
        if (size > MAX_META) return fail(t, "завеликий службовий запис", "", "");
        if (limit(t, size)) return -1;
        t->meta_kind = tf;
        t->meta.n = 0;
        return begin(t, S_META, size);
    }
    if (tf == 'S') return fail(t, "розріджені файли не підтримуються", "", "");
    if (tf == 'g') {
        if (limit(t, size)) return -1;
        return skip(t, size);
    }
    if (++t->entries > MAX_FILES) return fail(t, "забагато записів (більше 200000)", "", "");
    char *nm, *lk;
    if (t->pax_path) { nm = t->pax_path; t->pax_path = NULL; }
    else if (t->long_name) { nm = t->long_name; t->long_name = NULL; }
    else {
        size_t nl = cstr_len(h, 100);
        if (!memcmp(h + 257, "ustar", 5) && h[262] == 0 && h[345]) {
            size_t pl = cstr_len(h + 345, 155);
            nm = malloc(pl + 1 + nl + 1);
            memcpy(nm, h + 345, pl);
            nm[pl] = '/';
            memcpy(nm + pl + 1, h, nl);
            nm[pl + 1 + nl] = 0;
        } else nm = dupn((const char *)h, nl);
    }
    if (t->pax_link) { lk = t->pax_link; t->pax_link = NULL; }
    else if (t->long_link) { lk = t->long_link; t->long_link = NULL; }
    else lk = dupn((const char *)h + 157, cstr_len(h + 157, 100));
    /* ім'я з L/K/pax діє лише на цей запис, хто б його не дав */
    free(t->pax_path); t->pax_path = NULL;
    free(t->long_name); t->long_name = NULL;
    free(t->pax_link); t->pax_link = NULL;
    free(t->long_link); t->long_link = NULL;
    if (t->pax_size >= 0) size = t->pax_size;
    t->pax_size = -1;
    long long mode = oct(h + 100, 8);
    if (mode < 0) mode = 0;
    int rc = entry(t, tf, nm, lk, size, (mode & 73) != 0);
    free(nm);
    free(lk);
    return rc;
}

/* порція вмісту; 0 - далі, 1 - кінець архіву, -1 - помилка */
static int feed(Tar *t, const unsigned char *p, size_t n)
{
    while (n > 0) {
        if (t->state == S_END) return 1;
        if (t->state == S_HDR) {
            size_t k = 512 - (size_t)t->hn;
            if (k > n) k = n;
            memcpy(t->hdr + t->hn, p, k);
            t->hn += (int)k;
            p += k;
            n -= k;
            if (t->hn == 512) {
                t->hn = 0;
                if (header(t)) return -1;
            }
        } else {
            size_t k = n;
            if ((long long)k > t->remain) k = (size_t)t->remain;
            if (t->state == S_DATA) {
                if (t->out_open && out_write(t, t->out_fd, t->out_f, p, k)) return -1;
            } else if (t->state == S_META) buf_add(&t->meta, p, k);
            p += k;
            n -= k;
            t->remain -= (long long)k;
            if (t->remain == 0 && done(t)) return -1;
        }
    }
    return t->state == S_END ? 1 : 0;
}

/* ---------- вхід ---------- */

typedef struct {
    NxhFile *f;
    Tar *t;
    uint32_t crc;
    unsigned long long isize, post;
} In;

static long in_read(void *ctx, unsigned char *buf, size_t cap)
{
    In *x = ctx;
    if (cap > 16384) cap = 16384;
    return nxh_fread(x->f, buf, cap);
}

/* gzip: після кінця tar потік дочитується до кінця (CRC32 і довжина з хвоста gzip), але не більше
 * 1 МБ добивки - далі зупиняємось без перевірки хвоста */
static int in_write(void *ctx, const unsigned char *d, size_t n)
{
    In *x = ctx;
    x->crc = zip_crc32(x->crc, d, n);
    x->isize += n;
    int r = feed(x->t, d, n);
    if (r == 1) {
        x->post += n;
        return x->post > 1048576 ? 1 : 0;
    }
    return r;
}

static int read_n(NxhFile *f, unsigned char *b, size_t n) { return nxh_fread(f, b, n) == (long)n ? 0 : -1; }

/* чистий кінець: після кінцевих блоків або на межі запису (як GNU tar) */
static int clean_end(const Tar *t) { return t->state == S_END || (t->state == S_HDR && t->hn == 0); }

/* gzip: члени один за одним (заголовок 10 байтів + FEXTRA, FNAME, FCOMMENT, FHCRC, потік deflate, хвіст
 * CRC32 + ISIZE); далі - наступний член, якщо за хвостом знову 1f 8b, інакше решту ігноруємо */
static int run_gz(Tar *t, In *x, NxhFile *f, const char *path, unsigned char *b, long n)
{
    long long pos = 0;
    int first = 1;
    for (;;) {
        if (!first) {
            if (nxh_fseek(f, pos) != 0) break;
            n = nxh_fread(f, b, 10);
            if (n < 10 || b[0] != 0x1f || b[1] != 0x8b || b[2] != 8) break;
        } else if (n < 10 || b[2] != 8) return fail(t, "непідтримуваний або обрізаний заголовок gzip", "", "");
        first = 0;
        int fl = b[3];
        long hl = 10;
        int bad = 0;
        if (fl & 4) {
            if (read_n(f, b, 2)) bad = 1;
            else {
                long xl = b[0] + b[1] * 256L;
                hl += 2 + xl;
                while (xl > 0 && !bad) {
                    long k = xl > 512 ? 512 : xl;
                    if (read_n(f, b, (size_t)k)) bad = 1;
                    xl -= k;
                }
            }
        }
        for (int z = 0; z < 2 && !bad; z++) {
            if (fl & (8 << z)) {
                for (;;) {
                    hl++;
                    if (read_n(f, b, 1)) { bad = 1; break; }
                    if (b[0] == 0) break;
                }
            }
        }
        if (!bad && (fl & 2)) {
            hl += 2;
            if (read_n(f, b, 2)) bad = 1;
        }
        if (bad) return fail(t, "архів обрізано", "", "");
        x->crc = 0;
        x->isize = 0;
        size_t used = 0;
        int ir = deflate_inflate_used(0, in_read, in_write, x, &used);
        if (!t->err) {
            if (ir == INF_EOF) fail(t, "архів обрізано", "", "");
            else if (ir == INF_DATA) fail(t, "пошкоджені дані gzip", "", "");
            else if (ir == INF_MEM) fail(t, "не вистачає пам'яті", "", "");
            else if (ir == INF_IO) fail_os(t, path, EIO, 0);
            else if (ir == INF_OK) {
                /* хвіст gzip: CRC32 і довжина (за модулем 2^32) розпакованого цим членом */
                if (nxh_fseek(f, pos + hl + (long long)used) != 0 || nxh_fread(f, b, 8) != 8) fail(t, "архів обрізано", "", "");
                else {
                    uint32_t wc = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
                    uint32_t wl = (uint32_t)b[4] | ((uint32_t)b[5] << 8) | ((uint32_t)b[6] << 16) | ((uint32_t)b[7] << 24);
                    if (wc != x->crc || wl != (uint32_t)x->isize) fail(t, "пошкоджені дані gzip", "", "");
                }
            }
        }
        if (t->err) return -1;
        if (ir != INF_OK) break;
        pos += hl + (long long)used + 8;
    }
    return 0;
}

static int run(Tar *t, const char *path)
{
    char *err = NULL;
    NxhFile *f = nxh_fopen(path, NXH_FA_READ, NXH_FM_OPEN, NXH_FS_READ, 0, &err);
    if (!f) { fail(t, "", err, ""); free(err); return -1; }
    In x;
    memset(&x, 0, sizeof x);
    x.f = f;
    x.t = t;
    unsigned char b[512];
    long n = nxh_fread(f, b, 10);
    int rc = 0;
    if (n >= 2 && b[0] == 0x1f && b[1] == 0x8b) {
        rc = run_gz(t, &x, f, path, b, n);
    } else {
        int r0 = feed(t, b, (size_t)(n < 0 ? 0 : n));
        if (r0 < 0) rc = -1;
        else if (r0 == 0) {
            unsigned char *buf = malloc(65536);
            for (;;) {
                long k = nxh_fread(f, buf, 65536);
                if (k < 0) { fail_os(t, path, EIO, 0); rc = -1; break; }
                if (k == 0) break;
                int fr = feed(t, buf, (size_t)k);
                if (fr < 0) { rc = -1; break; }
                if (fr == 1) break;
            }
            free(buf);
        }
    }
    nxh_fclose(f);
    if (!rc && !t->err && !clean_end(t)) fail(t, "архів обрізано", "", "");
    return t->err ? -1 : 0;
}

static void tar_init(Tar *t, int extract, const char *fn, char *dest, long long max_bytes)
{
    memset(t, 0, sizeof *t);
    t->extract = extract;
    t->fn = fn;
    t->dest = dest;
    t->max_bytes = max_bytes <= 0 ? DEF_MAX : max_bytes;
    t->pax_size = -1;
    t->out_fd = -1;
}

static void tar_release(Tar *t)
{
    if (t->out_open) out_close(t->out_fd, t->out_f);
    free(t->cur_path);
    free(t->long_name);
    free(t->long_link);
    free(t->pax_path);
    free(t->pax_link);
    free(t->last_dir);
    free(t->meta.p);
    free(t->err);
}

static int arg_path(NyxVM *vm, NyxVal v, char **out)
{
    if (nyx_type(v) == NYX_T_NULL) { *out = NULL; return nyx_raise(vm, NRE_MSG); }
    *out = nxh_str(vm, v);
    return NYX_OK;
}

NXH_FN(n_tarExtract)
{
    (void)ud;
    NXH_NEED(2);
    char *tp, *dd;
    if (arg_path(vm, argv[0], &tp) != NYX_OK) return NYX_ERR_RUNTIME;
    if (arg_path(vm, argv[1], &dd) != NYX_OK) { free(tp); return NYX_ERR_RUNTIME; }
    long long lim = 0;
    if (argc > 2 && nyx_type(argv[2]) != NYX_T_NULL) {
        double d;
        if (nxh_num(vm, argv[2], &d) != NYX_OK) { free(tp); free(dd); return NYX_ERR_RUNTIME; }
        lim = d >= 9e18 ? 9000000000000000000LL : d > 0 ? (long long)d : 0;
    }
    char *err = nxh_mkdirs(dd);
    if (err) {
        free(tp);
        free(dd);
        int rc = nyx_raise(vm, err);
        free(err);
        return rc;
    }
    char *dest = nxh_full_path(dd);
    Tar t;
    tar_init(&t, 1, "tarExtract", dest, lim);
    int rc = run(&t, tp);
    int res = NYX_OK;
    if (rc) res = nyx_raise(vm, t.err);
    else *ret = nyx_number((double)t.count);
    tar_release(&t);
    free(dest);
    free(tp);
    free(dd);
    return res;
}

NXH_FN(n_tarEntries)
{
    (void)ud;
    NXH_NEED(1);
    char *tp;
    if (arg_path(vm, argv[0], &tp) != NYX_OK) return NYX_ERR_RUNTIME;
    Tar t;
    tar_init(&t, 0, "tarEntries", (char *)"", 0);
    int rc = run(&t, tp);
    int res = NYX_OK;
    if (rc) res = nyx_raise(vm, t.err);
    else {
        NyxVal arr = nyx_array_new(vm);
        for (size_t i = 0; i < t.nnames; i++) nyx_array_push(vm, arr, nxh_bytes_to_string(vm, (const unsigned char *)t.names[i], strlen(t.names[i])));
        *ret = arr;
    }
    for (size_t i = 0; i < t.nnames; i++) free(t.names[i]);
    free(t.names);
    tar_release(&t);
    free(tp);
    return res;
}

void nxh_register_tar(NyxVM *vm)
{
    nyx_register(vm, "tarExtract", -1, n_tarExtract, NULL);
    nyx_register(vm, "tarEntries", -1, n_tarEntries, NULL);
}
