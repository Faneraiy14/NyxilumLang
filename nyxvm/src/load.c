/* Завантаження .nxb (формат - BYTECODE.md, еталон - BytecodeFile.cs). */
#include "nx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NXB_MAJOR 1
#define NXB_OPCOUNT 68   /* скільки опкодів знає ця nyxvm (OpCode.STATE_SKIP + 1) */

typedef struct Rd { const unsigned char *p; size_t n, pos; bool bad; uint32_t gen; } Rd;

static bool need(Rd *r, size_t k)
{
    if (r->bad || r->n - r->pos < k) { r->bad = true; return false; }
    return true;
}
static uint8_t rd_u8(Rd *r) { return need(r, 1) ? r->p[r->pos++] : 0; }
static uint16_t rd_u16(Rd *r)
{
    if (!need(r, 2)) return 0;
    uint16_t v = (uint16_t)(r->p[r->pos] | (r->p[r->pos + 1] << 8));
    r->pos += 2;
    return v;
}
static uint32_t rd_u32(Rd *r)
{
    if (!need(r, 4)) return 0;
    const unsigned char *q = r->p + r->pos;
    r->pos += 4;
    return (uint32_t)q[0] | ((uint32_t)q[1] << 8) | ((uint32_t)q[2] << 16) | ((uint32_t)q[3] << 24);
}
static double rd_f64(Rd *r)
{
    uint64_t lo = rd_u32(r), hi = rd_u32(r);
    uint64_t b = lo | (hi << 32);
    double d;
    memcpy(&d, &b, 8);
    return d;
}
static Str *rd_str(Rd *r)
{
    uint32_t n = rd_u32(r);
    if (!need(r, n)) return str_new(0);
    Str *s = str_from_utf8((const char *)r->p + r->pos, n);
    r->pos += n;
    return s;
}

static Val rd_const(Rd *r, int depth)
{
    if (depth > 64) { r->bad = true; return V_NULL; }
    switch (rd_u8(r)) {
    case 0: return V_NULL;
    case 1: return strv(rd_str(r));
    case 2: return num(rd_f64(r));
    case 3: return BOOLV(rd_u8(r) != 0);
    case 4: return intv((int32_t)rd_u32(r));
    case 5: {
        uint8_t fl = rd_u8(r);
        Func *f = gc_new(GT_FUNC, sizeof(Func));
        memset(f, 0, sizeof *f);
        if (fl & 1) f->name = rd_str(r);
        if (fl & 2) f->native = rd_str(r);
        f->addr = (int32_t)rd_u32(r);
        f->gen = r->gen;
        return MKPTR(TAG_FUNC, f);
    }
    case 6: {
        uint32_t n = rd_u32(r);
        if (n > r->n) { r->bad = true; return V_NULL; }
        Arr *a = arr_new((int32_t)n);
        for (uint32_t i = 0; i < n && !r->bad; i++) arr_push(a, rd_const(r, depth + 1));
        return arrv(a);
    }
    default: r->bad = true; return V_NULL;
    }
}

static bool load_fail(NyxVM *vm, const char *msg)
{
    free(vm->final_error);
    vm->final_error = nx_alloc(strlen(msg) + 1);
    strcpy(vm->final_error, msg);
    return false;
}

static int load_bytes(NyxVM *vm, const unsigned char *data, size_t size);

/* Усе, що створює завантаження (константи, імена функцій), - постійне:
 * живе стільки ж, скільки програма, збирач його не чіпає. */
int nyx_load_bytes(NyxVM *vm, const unsigned char *data, size_t size)
{
    if (vm->loaded) return load_fail(vm, "програму вже завантажено (одна програма на VM)"), NYX_ERR_LOAD;
    NxHeap *saved = nx_heap;
    GcHdr **so = nx_perm_owner;
    nx_heap = NULL;
    nx_perm_owner = &vm->perm;
    int rc = load_bytes(vm, data, size);
    nx_heap = saved;
    nx_perm_owner = so;
    return rc;
}

static int load_bytes(NyxVM *vm, const unsigned char *data, size_t size)
{
    Rd r = { data, size, 0, false, vm->gen };
    if (size < 12 || memcmp(data, "NXB\0", 4) != 0) {
        load_fail(vm, "це не файл байткоду NyxilumLang (.nxb)");
        return NYX_ERR_LOAD;
    }
    r.pos = 4;
    uint16_t major = rd_u16(&r);
    uint16_t minor = rd_u16(&r);
    if (major != NXB_MAJOR) {
        char m[128];
        snprintf(m, sizeof m, "версія формату .nxb %u не підтримується (ця nyxvm читає %d)", major, NXB_MAJOR);
        load_fail(vm, m);
        return NYX_ERR_LOAD;
    }
    if (rd_u32(&r) > NXB_OPCOUNT) {
        load_fail(vm, "файл .nxb зібрано новішою nx (невідомі опкоди)");
        return NYX_ERR_LOAD;
    }
    uint32_t n = rd_u32(&r);
    if (!need(&r, n)) goto bad;
    vm->code = nx_alloc(n + 16);
    memcpy(vm->code, data + r.pos, n);
    memset(vm->code + n, 0xFF, 16);   /* читання операнда за кінцем не вийде за буфер */
    vm->code_len = (int32_t)n;
    r.pos += n;

    n = rd_u32(&r);
    if (n > size) goto bad;
    vm->consts = nx_alloc((size_t)n * sizeof(Val));
    vm->nconsts = (int32_t)n;
    for (uint32_t i = 0; i < n && !r.bad; i++) vm->consts[i] = rd_const(&r, 0);

    n = rd_u32(&r);
    if (n > size) goto bad;
    vm->funcs = nx_alloc((size_t)n * sizeof(FuncAddr));
    vm->nfuncs = (int32_t)n;
    vm->func_index = dict_new();
    for (uint32_t i = 0; i < n && !r.bad; i++) {
        vm->funcs[i].name = rd_str(&r);
        vm->funcs[i].addr = (int32_t)rd_u32(&r);
        dict_set(vm->func_index, strv(vm->funcs[i].name), intv(vm->funcs[i].addr));
    }

    n = rd_u32(&r);
    if (n > size) goto bad;
    vm->lines = nx_alloc((size_t)n * sizeof(LineEnt));
    vm->nlines = (int32_t)n;
    for (uint32_t i = 0; i < n && !r.bad; i++) {
        vm->lines[i].off = (int32_t)rd_u32(&r);
        vm->lines[i].line = (int32_t)rd_u32(&r);
    }

    n = rd_u32(&r);   /* змінні - лише для налагоджувача, пропускаємо */
    for (uint32_t i = 0; i < n && !r.bad; i++) { rd_u32(&r); rd_u32(&r); rd_str(&r); }

    if (minor >= 1) {   /* 1.1: extern-функції (ім'я, кількість аргументів) */
        n = rd_u32(&r);
        if (n > size) goto bad;
        vm->externs = nx_alloc((size_t)(n ? n : 1) * sizeof(*vm->externs));
        vm->nexterns = (int32_t)n;
        for (uint32_t i = 0; i < n && !r.bad; i++) {
            vm->externs[i].name = rd_str(&r);
            vm->externs[i].arity = (int32_t)rd_u32(&r);
        }
    }
    if (minor >= 2) {   /* 1.2: файли програми і мапа «зсув -> файл» (Фаза E9) */
        n = rd_u32(&r);
        if (n > size) goto bad;
        vm->files = nx_alloc((size_t)(n ? n : 1) * sizeof(Str *));
        vm->nfiles = (int32_t)n;
        for (uint32_t i = 0; i < n && !r.bad; i++) vm->files[i] = rd_str(&r);
        n = rd_u32(&r);
        if (n > size) goto bad;
        vm->filemap = nx_alloc((size_t)(n ? n : 1) * sizeof(LineEnt));
        vm->nfilemap = (int32_t)n;
        for (uint32_t i = 0; i < n && !r.bad; i++) {
            vm->filemap[i].off = (int32_t)rd_u32(&r);
            vm->filemap[i].line = (int32_t)rd_u32(&r);
        }
    }
    if (r.bad) goto bad;

    vm->native_cache = nx_alloc((size_t)(vm->nconsts + 1) * sizeof(NativeFn));
    memset(vm->native_cache, 0, (size_t)(vm->nconsts + 1) * sizeof(NativeFn));
    vm->global_cache = nx_alloc((size_t)(vm->nconsts + 1) * sizeof(int32_t));
    memset(vm->global_cache, 0, (size_t)(vm->nconsts + 1) * sizeof(int32_t));
    vm->host_cache = nx_alloc((size_t)(vm->nconsts + 1) * sizeof(int32_t));
    memset(vm->host_cache, 0, (size_t)(vm->nconsts + 1) * sizeof(int32_t));
    /* кожна extern-функція файлу має бути зареєстрована програмою - інакше
     * скрипт не стартує (а не падає посеред роботи) */
    if (!check_externs(vm)) return NYX_ERR_LOAD;
    /* копія файлу - для VM воркера з тією самою програмою (nyx_load_same) */
    free(vm->image);
    vm->image = nx_alloc(size ? size : 1);
    memcpy(vm->image, data, size);
    vm->image_len = size;
    vm->loaded = true;
    return NYX_OK;
bad:
    load_fail(vm, "файл .nxb зіпсований або обрізаний");
    return NYX_ERR_LOAD;
}

static bool read_whole_file(NyxVM *vm, const char *path, unsigned char **out, size_t *out_len)
{
    FILE *f = nx_fopen(path, "rb");
    if (!f) {
        char m[600];
        snprintf(m, sizeof m, "не вдалося відкрити файл '%s'", path);
        load_fail(vm, m);
        return false;
    }
    size_t cap = 1 << 16, len = 0;
    unsigned char *buf = nx_alloc(cap);
    size_t k;
    while ((k = fread(buf + len, 1, cap - len, f)) > 0) {
        len += k;
        if (len == cap) { cap *= 2; buf = nx_realloc(buf, cap); }
    }
    fclose(f);
    *out = buf;
    *out_len = len;
    return true;
}

int nyx_load_file(NyxVM *vm, const char *path)
{
    unsigned char *buf;
    size_t len;
    if (!read_whole_file(vm, path, &buf, &len)) return NYX_ERR_LOAD;
    int rc = nyx_load_bytes(vm, buf, len);
    free(buf);
    return rc;
}

/* Гаряче перезавантаження (Фаза E7): новий байткод у тій самій VM.
 * Глобальні лишаються, верхній рівень нової версії виконується знову:
 * звичайні "var" отримують нові значення, "var state" (STATE_SKIP) -
 * зберігають старі. Не завантажилось - працює стара версія. Старі
 * постійні об'єкти (константи) живуть до nyx_free: на них можуть
 * посилатися значення стану. */
int nyx_reload_bytes(NyxVM *vm, const unsigned char *data, size_t size)
{
    if (!vm->loaded) return nyx_load_bytes(vm, data, size);
    if (vm->api_depth > 0 || vm->ncalls > 0) {
        load_fail(vm, "nyx_reload: не можна посеред виконання скрипта (лише між викликами)");
        return NYX_ERR_LOAD;
    }
    uint8_t *code = vm->code; int32_t code_len = vm->code_len;
    Val *consts = vm->consts; int32_t nconsts = vm->nconsts;
    FuncAddr *funcs = vm->funcs; int32_t nfuncs = vm->nfuncs;
    Dict *func_index = vm->func_index;
    LineEnt *lines = vm->lines; int32_t nlines = vm->nlines;
    Str **files = vm->files; int32_t nfiles = vm->nfiles;
    LineEnt *filemap = vm->filemap; int32_t nfilemap = vm->nfilemap;
    struct ExternEnt *externs = vm->externs; int32_t nexterns = vm->nexterns;
    NativeFn *native_cache = vm->native_cache;
    int32_t *global_cache = vm->global_cache, *host_cache = vm->host_cache;
    vm->code = NULL; vm->consts = NULL; vm->funcs = NULL; vm->lines = NULL;
    vm->externs = NULL; vm->nexterns = 0;
    vm->files = NULL; vm->nfiles = 0; vm->filemap = NULL; vm->nfilemap = 0;
    vm->native_cache = NULL; vm->global_cache = NULL; vm->host_cache = NULL;
    vm->loaded = false;
    vm->gen++;
    int rc = nyx_load_bytes(vm, data, size);
    if (rc != NYX_OK) {
        /* частково прочитане - геть, стара версія назад */
        free(vm->code); free(vm->consts); free(vm->funcs); free(vm->lines);
        free(vm->externs); free(vm->native_cache); free(vm->global_cache); free(vm->host_cache);
        free(vm->files); free(vm->filemap);
        vm->files = files; vm->nfiles = nfiles; vm->filemap = filemap; vm->nfilemap = nfilemap;
        vm->code = code; vm->code_len = code_len; vm->consts = consts; vm->nconsts = nconsts;
        vm->funcs = funcs; vm->nfuncs = nfuncs; vm->func_index = func_index;
        vm->lines = lines; vm->nlines = nlines; vm->externs = externs; vm->nexterns = nexterns;
        vm->native_cache = native_cache; vm->global_cache = global_cache; vm->host_cache = host_cache;
        vm->gen--;
        vm->loaded = true;
        return rc;
    }
    free(code); free(consts); free(funcs); free(lines); free(externs);
    free(files); free(filemap);
    free(native_cache); free(global_cache); free(host_cache);
    vm->ran = false;
    return nyx_run(vm);
}

int nyx_reload_file(NyxVM *vm, const char *path)
{
    unsigned char *buf;
    size_t len;
    if (!read_whole_file(vm, path, &buf, &len)) return NYX_ERR_LOAD;
    int rc = nyx_reload_bytes(vm, buf, len);
    free(buf);
    return rc;
}
