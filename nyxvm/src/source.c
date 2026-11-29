/* Запуск з тексту .nx (Фаза E8, EMBED_ROADMAP.md).
 *
 * Компілятор мови, написаний самою мовою (тека compiler/), вшито сюди як
 * байткод (compiler_blob.c, генерує tools/gen_compiler_blob.py). Компілює
 * окрема внутрішня VM; файли вона бачить лише через дві C-функції і лише
 * за віртуальними шляхами:
 *   /mod/...  - тека вхідного файлу мода (вийти з неї не можна);
 *   /lib/...  - вшита стандартна бібліотека (тека lib/).
 * Байти .nxb - ті самі, що дає `nx build --bytecode` (C#).
 *
 * nyx_compile_file_fs - режим господаря-інструмента (nx-next): шляхи
 * справжні, без теки мода, import як у nx (nx_modules/, NX_PATH, "../").
 * Вшита бібліотека тоді - за віртуальним префіксом EMB_LIB. Ядро й тут
 * не питає ОС: поточну теку дає господар. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nx.h"
#include "../include/nyxvm.h"

typedef struct { const char *name; const unsigned char *data; size_t len; } NxEmbedFile;
extern const unsigned char nx_compiler_nxb[];
extern const size_t nx_compiler_nxb_len;
extern const NxEmbedFile nx_stdlib_files[];
extern const int nx_stdlib_count;

typedef struct {
    char *root;   /* тека мода з роздільником у кінці ("" - поточна), NULL - без теки */
    bool fs;      /* nyx_compile_file_fs: справжні шляхи */
} Host;

/* Вшита бібліотека в режимі fs: шлях, якого не буває на диску ("/:" - не
 * корінь диска Windows "/C:" і не звичайна тека POSIX). */
#define EMB_LIB "/:nyxvm-lib/"

static void set_error(NyxVM *vm, const char *prefix, const char *msg)
{
    size_t a = strlen(prefix), b = strlen(msg);
    free(vm->final_error);
    vm->final_error = nx_alloc(a + b + 1);
    memcpy(vm->final_error, prefix, a);
    memcpy(vm->final_error + a, msg, b + 1);
}

static char *val_utf8(NyxVal v)
{
    return IS_STR(v) ? str_to_utf8(AS_STR(v), NULL) : NULL;
}

/* "/mod/a/b.nx" -> справжній шлях у теці мода; NULL - поза нею */
static char *real_path(const Host *h, const char *vp)
{
    if (!h->root || strncmp(vp, "/mod/", 5) != 0) return NULL;
    const char *rest = vp + 5;
    if (!*rest || strchr(rest, '\\') || strchr(rest, ':')) return NULL;
    for (const char *s = rest; *s;) {          /* жодного "..", "." чи порожнього сегмента */
        const char *e = strchr(s, '/');
        size_t n = e ? (size_t)(e - s) : strlen(s);
        if (n == 0 || (n == 1 && s[0] == '.') || (n == 2 && s[0] == '.' && s[1] == '.')) return NULL;
        s += n + (e ? 1 : 0);
    }
    size_t a = strlen(h->root), b = strlen(rest);
    char *p = nx_alloc(a + b + 1);
    memcpy(p, h->root, a);
    memcpy(p + a, rest, b + 1);
    return p;
}

static const NxEmbedFile *lib_file(const Host *h, const char *vp)
{
    const char *pre = h->fs ? EMB_LIB : "/lib/";
    size_t pl = strlen(pre);
    if (strncmp(vp, pre, pl) != 0) return NULL;
    for (int i = 0; i < nx_stdlib_count; i++)
        if (!strcmp(nx_stdlib_files[i].name, vp + pl)) return &nx_stdlib_files[i];
    return NULL;
}

/* Режим fs: шлях компілятора (POSIX) <-> справжній. На Windows компілятор
 * бачить "/C:/a/b" замість "C:\a\b" (modules.nx рахує корінь як "/"). */
static char *to_vpath(const char *p)
{
    size_t n = strlen(p);
    char *r = nx_alloc(n + 2), *o = r;
#ifdef _WIN32
    if (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':') *o++ = '/';
    for (const char *s = p; *s; s++) *o++ = *s == '\\' ? '/' : *s;
#else
    memcpy(o, p, n);
    o += n;
#endif
    *o = 0;
    return r;
}

static char *from_vpath(const char *vp)
{
    const char *p = vp;
#ifdef _WIN32
    if (p[0] == '/' && p[1] && p[2] == ':') p++;
#endif
    char *r = nx_alloc(strlen(p) + 1);
    strcpy(r, p);
    return r;
}

/* справжній шлях файлу, який просить компілятор; NULL - недоступний */
static char *host_path(const Host *h, const char *vp)
{
    return h->fs ? from_vpath(vp) : real_path(h, vp);
}

/* nyxHostRead(path) -> текст або null */
static int host_read(NyxVM *c, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)argc;
    char *vp = val_utf8(argv[0]);
    if (!vp) return NYX_OK;
    const NxEmbedFile *lf = lib_file((const Host *)ud, vp);
    Str *s = NULL;
    NxHeap *saved = nx_heap;
    nx_heap = &c->heap;
    if (lf) {
        s = nx_decode_text((const char *)lf->data, lf->len);
    } else {
        char *rp = host_path((const Host *)ud, vp), *d;
        size_t n;
        if (rp && nx_is_regular_file(rp) && nx_read_all(rp, &d, &n)) {
            s = nx_decode_text(d, n);
            free(d);
        }
        free(rp);
    }
    nx_heap = saved;
    free(vp);
    if (s) *ret = strv(s);
    return NYX_OK;
}

/* nyxHostExists(path) -> true/false */
static int host_exists(NyxVM *c, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)c; (void)argc;
    char *vp = val_utf8(argv[0]);
    bool ok = false;
    if (vp) {
        if (lib_file((const Host *)ud, vp)) ok = true;
        else {
            char *rp = host_path((const Host *)ud, vp);
            ok = rp && nx_is_regular_file(rp);
            free(rp);
        }
    }
    free(vp);
    *ret = nyx_bool(ok);
    return NYX_OK;
}

/* Режим fs: що передати компілятору (шляхи - справжні, як дав господар) */
typedef struct {
    const char *path, *cwd, *nx_path, *stdlib_dir;
} FsOpts;

/* Текст -> байти .nxb (nx_alloc). Помилка - у vm (nyx_error), false.
 * fs != NULL - режим nyx_compile_file_fs (root тоді не потрібен). */
static bool compile(NyxVM *vm, const char *root, const char *name, const char *src, size_t len,
                    const FsOpts *fs, unsigned char **out, size_t *out_len)
{
    Host h = { NULL, fs != NULL };
    if (root) {
        h.root = nx_alloc(strlen(root) + 1);
        strcpy(h.root, root);
    }
    bool ok = false;
    NyxVM *c = nyx_new();
    c->heap.stress = vm->heap.stress;   /* тести збирача - і для компілятора */
    nyx_register(c, "nyxHostRead", 1, host_read, &h);
    nyx_register(c, "nyxHostExists", 1, host_exists, &h);
    int rc = nyx_load_bytes(c, nx_compiler_nxb, nx_compiler_nxb_len);
    if (rc == NYX_OK) rc = nyx_run(c);
    if (rc != NYX_OK) {
        set_error(vm, "вшитий компілятор не запустився: ", nyx_error(c));
        goto done;
    }
    NyxVal args[6], r;
    int pins[6], nargs;
    NxHeap *saved = nx_heap;
    nx_heap = &c->heap;
    Str *text = nx_decode_text(src, len);
    nx_heap = saved;
    args[0] = strv(text);
    pins[0] = nyx_pin(c, args[0]);
    if (fs) {
        /* path, stdLibDir, nxPath, sep, cwd - у стилі POSIX */
        const char *raw[5] = { fs->path, fs->stdlib_dir, fs->nx_path, NULL, fs->cwd };
        for (int i = 0; i < 5; i++) {
            if (i == 3) {
#ifdef _WIN32
                args[4] = nyx_string(c, ";");
#else
                args[4] = nyx_string(c, ":");
#endif
            } else if (i == 1 && !raw[1]) {
                args[2] = nyx_string(c, EMB_LIB);
            } else if (!raw[i] || (i == 2 && !*raw[i])) {
                args[i + 1] = nyx_null();
            } else {
                char *vp = to_vpath(raw[i]);
                args[i + 1] = nyx_string(c, vp);
                free(vp);
            }
            pins[i + 1] = nyx_pin(c, args[i + 1]);
        }
        nargs = 6;
        rc = nyx_call(c, "nyxEmbedCompileFs", 6, args, &r);
    } else {
        size_t nl = strlen(name);
        char *vpath = nx_alloc(nl + 6);
        memcpy(vpath, "/mod/", 5);
        memcpy(vpath + 5, name, nl + 1);
        args[1] = nyx_string(c, vpath);
        free(vpath);
        nargs = 1;
        rc = nyx_call(c, "nyxEmbedCompile", 2, args, &r);
    }
    for (int i = 0; i < nargs; i++) nyx_unpin(c, pins[i]);
    if (rc != NYX_OK) {
        set_error(vm, "вшитий компілятор: ", nyx_error(c));
        goto done;
    }
    if (IS_STR(r)) {               /* помилка збірки - текст, як після "Помилка збірки: " у nx */
        char *m = val_utf8(r);
        set_error(vm, "", m);
        free(m);
        goto done;
    }
    int n = nyx_array_len(r);
    if (n < 0) {
        set_error(vm, "вшитий компілятор повернув не масив байтів", "");
        goto done;
    }
    unsigned char *b = nx_alloc(n > 0 ? (size_t)n : 1);
    for (int i = 0; i < n; i++) b[i] = (unsigned char)nyx_to_number(nyx_array_get(r, i));
    *out = b;
    *out_len = (size_t)n;
    ok = true;
done:
    nyx_free(c);
    free(h.root);
    return ok;
}

/* "a/b/мод.nx" -> тека "a/b/" і ім'я "мод.nx" */
static bool split_path(NyxVM *vm, const char *path, char **dir, const char **name, char **src, size_t *len)
{
    const char *base = path;
    for (const char *p = path; *p; p++)
        if (*p == '/' || *p == '\\') base = p + 1;
    if (!nx_is_regular_file(path) || !nx_read_all(path, src, len)) {
        char m[600];
        snprintf(m, sizeof m, "не вдалося відкрити файл '%s'", path);
        set_error(vm, "", m);
        return false;
    }
    size_t dl = (size_t)(base - path);
    *dir = nx_alloc(dl + 1);
    memcpy(*dir, path, dl);
    (*dir)[dl] = 0;
    *name = base;
    return true;
}

int nyx_compile_file(NyxVM *vm, const char *path, unsigned char **out, size_t *out_len)
{
    char *dir, *src;
    const char *name;
    size_t len;
    if (!split_path(vm, path, &dir, &name, &src, &len)) return NYX_ERR_LOAD;
    bool ok = compile(vm, dir, name, src, len, NULL, out, out_len);
    free(dir);
    free(src);
    return ok ? NYX_OK : NYX_ERR_LOAD;
}

int nyx_compile_file_fs(NyxVM *vm, const char *path, const char *cwd, const char *nx_path,
                        const char *stdlib_dir, unsigned char **out, size_t *out_len)
{
    char *dir, *src;
    const char *name;
    size_t len;
    if (!cwd) cwd = "/";
    if (!split_path(vm, path, &dir, &name, &src, &len)) return NYX_ERR_LOAD;
    FsOpts fs = { path, cwd, nx_path, stdlib_dir };
    bool ok = compile(vm, NULL, name, src, len, &fs, out, out_len);
    free(dir);
    free(src);
    return ok ? NYX_OK : NYX_ERR_LOAD;
}

void nyx_bytes_free(unsigned char *bytes) { free(bytes); }

int nyx_load_source(NyxVM *vm, const char *name, const char *src, size_t len)
{
    unsigned char *b;
    size_t n;
    if (!compile(vm, NULL, name, src, len, NULL, &b, &n)) return NYX_ERR_LOAD;
    int rc = nyx_load_bytes(vm, b, n);
    free(b);
    return rc;
}

static int source_file(NyxVM *vm, const char *path, bool reload)
{
    unsigned char *b;
    size_t n;
    int rc = nyx_compile_file(vm, path, &b, &n);
    if (rc != NYX_OK) return rc;
    rc = reload ? nyx_reload_bytes(vm, b, n) : nyx_load_bytes(vm, b, n);
    free(b);
    return rc;
}

int nyx_load_source_file(NyxVM *vm, const char *path) { return source_file(vm, path, false); }
int nyx_reload_source_file(NyxVM *vm, const char *path) { return source_file(vm, path, true); }
