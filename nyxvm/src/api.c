/* C API для вбудовування nyxvm (Фаза E4): значення, C-функції для
 * скрипта (extern func), виклик функцій скрипта, об'єкти програми.
 * Опис кожної функції - include/nyxvm.h. */
#include "nx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Рядок, що живе стільки ж, скільки VM (імена функцій, класів, методів). */
static Str *vm_str(NyxVM *vm, const char *s)
{
    NxHeap *saved = nx_heap;
    GcHdr **so = nx_perm_owner;
    nx_heap = NULL;
    nx_perm_owner = &vm->perm;
    Str *r = str_c(s);
    nx_heap = saved;
    nx_perm_owner = so;
    return r;
}

/* Тимчасовий ключ пошуку; звільняти tmp_free. */
static Str *tmp_str(const char *s)
{
    NxHeap *saved = nx_heap;
    GcHdr **so = nx_perm_owner;
    nx_heap = NULL;
    nx_perm_owner = NULL;
    Str *r = str_c(s);
    nx_heap = saved;
    nx_perm_owner = so;
    return r;
}
static void tmp_free(Str *s) { free(HDR(s)); }

static void set_final_error(NyxVM *vm, const char *msg)
{
    free(vm->final_error);
    size_t n = strlen(msg);
    vm->final_error = nx_alloc(n + 1);
    memcpy(vm->final_error, msg, n + 1);
}

/* Створення об'єктів з C поза виконанням (nx_heap може бути NULL або
 * іншої VM) - у купу саме цієї VM. */
#define IN_HEAP(vm, expr) do { NxHeap *sv_ = nx_heap; nx_heap = &(vm)->heap; expr; nx_heap = sv_; } while (0)

/* ---------- Значення ---------- */
NyxVal nyx_null(void) { return V_NULL; }
NyxVal nyx_bool(int b) { return BOOLV(b != 0); }
NyxVal nyx_number(double d) { return num(d); }

NyxVal nyx_string(NyxVM *vm, const char *utf8)
{
    Str *s;
    IN_HEAP(vm, s = str_c(utf8 ? utf8 : ""));
    return strv(s);
}

NyxVal nyx_array_new(NyxVM *vm)
{
    Arr *a;
    IN_HEAP(vm, a = arr_new(4));
    return arrv(a);
}

void nyx_array_push(NyxVM *vm, NyxVal arr, NyxVal v)
{
    if (!IS_ARR(arr)) return;
    IN_HEAP(vm, arr_push(AS_ARR(arr), v));
}

int nyx_array_len(NyxVal arr) { return IS_ARR(arr) ? AS_ARR(arr)->len : -1; }

NyxVal nyx_array_get(NyxVal arr, int i)
{
    if (!IS_ARR(arr) || i < 0 || i >= AS_ARR(arr)->len) return V_NULL;
    return AS_ARR(arr)->items[i];
}

NyxVal nyx_struct_new(NyxVM *vm)
{
    Dict *d;
    IN_HEAP(vm, d = dict_new());
    return MKPTR(TAG_DICT, d);
}

NyxVal nyx_map_new(NyxVM *vm)
{
    Dict *d;
    IN_HEAP(vm, d = dict_new());
    return MKPTR(TAG_MAP, d);
}

NyxVal nyx_map_keys(NyxVM *vm, NyxVal obj)
{
    if (!IS_DICT(obj) && !IS_MAP(obj)) return V_NULL;
    Dict *d = AS_DICT(obj);
    Arr *a;
    IN_HEAP(vm, a = arr_new(dict_size(d) > 0 ? dict_size(d) : 1);
            for (int32_t i = 0; i < d->count; i++) if (dict_live(d, i)) arr_push(a, d->ents[i].key));
    return arrv(a);
}

int nyx_field_get(NyxVM *vm, NyxVal obj, const char *key, NyxVal *out)
{
    if (!IS_DICT(obj) && !IS_MAP(obj)) return 0;
    (void)vm;
    Str *k = tmp_str(key);
    Val v;
    bool found = dict_get(AS_DICT(obj), strv(k), &v);
    tmp_free(k);
    if (!found) return 0;
    if (out) *out = v;
    return 1;
}

int nyx_field_set(NyxVM *vm, NyxVal obj, const char *key, NyxVal v)
{
    if (!IS_DICT(obj) && !IS_MAP(obj)) return 0;
    IN_HEAP(vm, dict_set(AS_DICT(obj), strv(str_c(key)), v));
    return 1;
}

int nyx_type(NyxVal v)
{
    if (IS_NULL(v)) return NYX_T_NULL;
    if (IS_BOOL(v)) return NYX_T_BOOL;
    if (IS_NUMBER(v)) return NYX_T_NUMBER;
    if (IS_STR(v)) return NYX_T_STRING;
    if (IS_ARR(v)) return NYX_T_ARRAY;
    if (IS_MAP(v)) return NYX_T_MAP;
    if (IS_DICT(v)) return NYX_T_STRUCT;
    if (IS_FUNC(v)) return NYX_T_FUNCTION;
    if (as_coro(v)) return NYX_T_COROUTINE;
    return NYX_T_OBJECT;
}

int nyx_is_number(NyxVal v) { return IS_NUMBER(v) ? 1 : 0; }

double nyx_to_number(NyxVal v)
{
    if (IS_INT(v)) return (double)as_int_raw(v);
    if (IS_DOUBLE(v)) return as_double_raw(v);
    return 0.0;
}

int nyx_to_bool(NyxVal v)
{
    if (IS_BOOL(v)) return v == V_TRUE;
    if (IS_NULL(v)) return 0;
    if (IS_NUMBER(v)) return nyx_to_number(v) != 0.0;
    return 1;
}

const char *nyx_to_string(NyxVM *vm, NyxVal v)
{
    free(vm->tostr_buf);
    vm->tostr_buf = NULL;
    if (is_host_obj(v)) {
        HostObj *o = (HostObj *)PTR(v);
        char *n = str_to_utf8(o->cls->name, NULL);
        size_t len = strlen(n) + 3;
        vm->tostr_buf = nx_alloc(len);
        snprintf(vm->tostr_buf, len, "<%s>", n);
        free(n);
        return vm->tostr_buf;
    }
    Str *s;
    int saved = (int)vm->heap.bomb;   /* запобіжник від попереднього значення не має обрізати це */
    vm->heap.bomb = 0;
    IN_HEAP(vm, s = format_value(v));
    if (saved) vm->heap.bomb = saved;
    vm->tostr_buf = str_to_utf8(s, NULL);
    return vm->tostr_buf;
}

NyxVal nyx_string_n(NyxVM *vm, const char *utf8, size_t len)
{
    Str *s;
    IN_HEAP(vm, s = str_from_utf8(utf8 ? utf8 : "", utf8 ? len : 0));
    return strv(s);
}

NyxVal nyx_string_utf16(NyxVM *vm, const uint16_t *chars, size_t len)
{
    Str *s;
    IN_HEAP(vm, s = str_from_utf16(chars, chars ? (int32_t)len : 0));
    return strv(s);
}

const uint16_t *nyx_string_chars(NyxVal v, size_t *len)
{
    if (!IS_STR(v)) {
        if (len) *len = 0;
        return NULL;
    }
    Str *s = AS_STR(v);
    if (len) *len = (size_t)s->len;
    return s->s;
}

/* буфер print - свій у кожного потоку (vm.c), VM працює в цьому */
void nyx_flush(NyxVM *vm)
{
    (void)vm;
    flush_out();
}

/* ---------- Закріплення ---------- */
/* Вільні місця - ланцюжок: у вільному слоті intv(наступний вільний + 1). */
int nyx_pin(NyxVM *vm, NyxVal v)
{
    int32_t i;
    if (vm->pin_free > 0) {
        i = vm->pin_free - 1;
        vm->pin_free = as_int_raw(vm->pins[i]);
    } else {
        if (vm->npins == vm->pins_cap) {
            vm->pins_cap = vm->pins_cap ? vm->pins_cap * 2 : 16;
            vm->pins = nx_realloc(vm->pins, (size_t)vm->pins_cap * sizeof(Val));
        }
        i = vm->npins++;
    }
    /* закріплене під час маркування не мусить загубитися */
    IN_HEAP(vm, if (vm->heap.state == GCS_MARK) gc_mark_val(v));
    vm->pins[i] = v;
    return (int)i;
}

NyxVal nyx_pinned(const NyxVM *vm, int pin)
{
    return (pin >= 0 && pin < vm->npins) ? vm->pins[pin] : V_NULL;
}

void nyx_unpin(NyxVM *vm, int pin)
{
    if (pin < 0 || pin >= vm->npins) return;
    vm->pins[pin] = intv(vm->pin_free);
    vm->pin_free = pin + 1;
}

/* ---------- C-функції ---------- */
/* функції господаря, що можуть чекати (мережа, процеси, сон, потоки, події вікна; 12.12): перед ними
   call_cfn скидає буфер print - процес-батько в каналі бачить вивід одразу. Той самий список -
   у nyxvm-nx/host.nx (hostWaitsName) */
static int host_waits(const char *name)
{
    static const char *L = " sleep httpServe httpServer httpGet httpPost httpRequest httpFetch urlStatus tcpConnect unixConnect tcpSend tcpReceive tcpReadable tcpStartTls wsConnect wsSend wsReceive procStart procRun procWait procOutput procErrorOutput procWrite ptyStart ptyRead ptyWrite spawn workerJoin channelSend channelReceive surfaceNextEvent __wtrayPoll ";
    size_t n = strlen(name);
    if (n == 0) return 0;
    for (const char *p = strstr(L, name); p; p = strstr(p + 1, name))
        if (p > L && p[-1] == ' ' && p[n] == ' ') return 1;
    return 0;
}

int nyx_register(NyxVM *vm, const char *name, int arity, NyxCFunction fn, void *ud)
{
    if (!name || !fn) return NYX_ERR_LOAD;
    NxHeap *saved = nx_heap;
    GcHdr **so = nx_perm_owner;
    nx_heap = NULL;
    nx_perm_owner = &vm->perm;
    if (!vm->host_index) vm->host_index = dict_new();
    nx_heap = saved;
    nx_perm_owner = so;
    Str *t = tmp_str(name);
    Val idx;
    bool found = dict_get(vm->host_index, strv(t), &idx);
    tmp_free(t);
    if (found) {   /* повторна реєстрація - заміна */
        HostFn *h = &vm->hostfns[as_int_raw(idx)];
        h->arity = arity; h->fn = fn; h->ud = ud; h->waits = host_waits(name);
        return NYX_OK;
    }
    Str *n = vm_str(vm, name);
    if (vm->nhost == vm->host_cap) {
        vm->host_cap = vm->host_cap ? vm->host_cap * 2 : 16;
        vm->hostfns = nx_realloc(vm->hostfns, (size_t)vm->host_cap * sizeof(HostFn));
    }
    HostFn h = { n, arity, fn, ud, host_waits(name) };
    vm->hostfns[vm->nhost] = h;
    saved = nx_heap;
    so = nx_perm_owner;
    nx_heap = NULL;
    nx_perm_owner = &vm->perm;
    dict_set(vm->host_index, strv(n), intv(vm->nhost));
    nx_heap = saved;
    nx_perm_owner = so;
    vm->nhost++;
    /* скинути кеш «не знайдено» після завантаження */
    if (vm->host_cache) memset(vm->host_cache, 0, (size_t)(vm->nconsts + 1) * sizeof(int32_t));
    return NYX_OK;
}

HostFn *host_find(NyxVM *vm, Str *name)
{
    Val idx;
    if (!vm->host_index || !dict_get(vm->host_index, strv(name), &idx)) return NULL;
    return &vm->hostfns[as_int_raw(idx)];
}

int nyx_raise(NyxVM *vm, const char *message)
{
    free(vm->raise_msg);
    const char *m = message ? message : "помилка в C-функції";
    size_t n = strlen(m);
    vm->raise_msg = nx_alloc(n + 1);
    memcpy(vm->raise_msg, m, n + 1);
    return NYX_ERR_RUNTIME;
}

static bool call_cfn(NyxVM *vm, const HostFn *h, bool method, Val *args, int argc, Val *out)
{
    const char *what = method ? "метод" : "extern-функція";
    int self = method ? 1 : 0;   /* метод: argv[0] - сам об'єкт */
    if (h->arity >= 0 && argc != h->arity + self) {
        char *n = str_to_utf8(h->name, NULL);
        bool r = vm_fail(vm, "%s '%s' чекає %d арг., а передано %d", what, n, h->arity, argc - self);
        free(n);
        return r;
    }
    NyxVal ret = V_NULL;
    free(vm->raise_msg);
    vm->raise_msg = NULL;
    if (h->waits) flush_out();   /* print назовні до очікування (host_waits) */
    vm->native_depth++;   /* збирач не працює, доки C тримає значення */
    int saved_safe = vm->native_safe;
    int rc = h->fn(vm, argc, args, &ret, h->ud);
    vm->native_safe = saved_safe;
    vm->native_depth--;
    if (rc != NYX_OK) {
        if (vm->raise_msg) return vm_fail(vm, "%s", vm->raise_msg);
        char *n = str_to_utf8(h->name, NULL);
        bool r = vm_fail(vm, "%s '%s' повернула помилку %d", what, n, rc);
        free(n);
        return r;
    }
    *out = ret;
    return true;
}

bool host_call(NyxVM *vm, HostFn *h, Val *args, int argc, Val *out)
{
    return call_cfn(vm, h, false, args, argc, out);
}

bool host_method(NyxVM *vm, Val obj, Str *mname, Val *args, int argc, Val *out)
{
    NyxClass *c = ((HostObj *)PTR(obj))->cls;
    for (int i = 0; i < c->nmethods; i++)
        if (str_eq(c->methods[i].name, mname)) return call_cfn(vm, &c->methods[i], true, args, argc, out);
    char *m = str_to_utf8(mname, NULL), *cn = str_to_utf8(c->name, NULL);
    bool r = vm_fail(vm, "Метод '%s' не знайдено в об'єкті '%s'", m, cn);
    free(m);
    free(cn);
    return r;
}

/* Звірка extern-функцій файлу з зареєстрованими (з nyx_load_*). */
bool check_externs(NyxVM *vm)
{
    for (int32_t i = 0; i < vm->nexterns; i++) {
        HostFn *h = host_find(vm, vm->externs[i].name);
        int32_t want = vm->externs[i].arity;
        if (h && (h->arity < 0 || h->arity == want)) continue;
        char *n = str_to_utf8(vm->externs[i].name, NULL);
        char m[700];
        if (!h)
            snprintf(m, sizeof m, "extern-функція '%s' (%d арг.) не зареєстрована програмою: "
                     "nyx_register(vm, \"%s\", %d, ...) до nyx_load_*", n, want, n, want);
        else
            snprintf(m, sizeof m, "extern-функція '%s': скрипт чекає %d арг., а програма зареєструвала %d",
                     n, want, h->arity);
        free(n);
        set_final_error(vm, m);
        return false;
    }
    return true;
}

/* ---------- Виклик скрипта ---------- */
int nyx_has_function(const NyxVM *vm, const char *name)
{
    if (!vm->loaded) return 0;
    Str *k = tmp_str(name);
    Val a;
    int r = dict_get(vm->func_index, strv(k), &a) ? 1 : 0;
    tmp_free(k);
    return r;
}

int nyx_call(NyxVM *vm, const char *name, int argc, const NyxVal *argv, NyxVal *ret)
{
    if (ret) *ret = V_NULL;
    if (!vm->loaded) { set_final_error(vm, "програму не завантажено"); return NYX_ERR_LOAD; }
    Str *k = tmp_str(name);
    Val a;
    bool found = dict_get(vm->func_index, strv(k), &a);
    tmp_free(k);
    if (!found) {
        char m[600];
        snprintf(m, sizeof m, "функції '%s' у скрипті нема", name);
        set_final_error(vm, m);
        return NYX_ERR_RUNTIME;
    }
    return vm_api_call(vm, NULL, as_int_raw(a), argv, argc, ret);
}

int nyx_call_value(NyxVM *vm, NyxVal fn, int argc, const NyxVal *argv, NyxVal *ret)
{
    if (ret) *ret = V_NULL;
    if (!IS_FUNC(fn)) { set_final_error(vm, "nyx_call_value: значення не є функцією"); return NYX_ERR_RUNTIME; }
    return vm_api_call(vm, AS_FUNC(fn), 0, argv, argc, ret);
}

int nyx_get_global(NyxVM *vm, const char *name, NyxVal *out)
{
    Global *g = global_by_name(vm, name, false);
    if (!g || !g->set) return 0;
    if (out) *out = g->val;
    return 1;
}

void nyx_set_global(NyxVM *vm, const char *name, NyxVal v)
{
    Global *g = global_by_name(vm, name, true);
    IN_HEAP(vm, if (vm->heap.state == GCS_MARK) gc_mark_val(v));
    g->val = v;
    g->set = true;
}

/* ---------- Об'єкти програми ---------- */
NyxClass *nyx_class_new(NyxVM *vm, const char *name, void (*finalize)(void *ptr, void *ud), void *ud)
{
    NyxClass *c = nx_alloc(sizeof(NyxClass));
    memset(c, 0, sizeof *c);
    c->vm = vm;
    c->name = vm_str(vm, name ? name : "об'єкт");
    c->finalize = finalize;
    c->ud = ud;
    if (vm->nclasses == vm->classes_cap) {
        vm->classes_cap = vm->classes_cap ? vm->classes_cap * 2 : 8;
        vm->classes = nx_realloc(vm->classes, (size_t)vm->classes_cap * sizeof(NyxClass *));
    }
    vm->classes[vm->nclasses++] = c;
    return c;
}

int nyx_class_method(NyxClass *c, const char *name, int arity, NyxCFunction fn, void *ud)
{
    if (!c || !name || !fn) return NYX_ERR_LOAD;
    if (c->nmethods == c->cap) {
        c->cap = c->cap ? c->cap * 2 : 8;
        c->methods = nx_realloc(c->methods, (size_t)c->cap * sizeof(HostFn));
    }
    HostFn h = { vm_str(c->vm, name), arity, fn, ud, 0 };
    c->methods[c->nmethods++] = h;
    return NYX_OK;
}

NyxVal nyx_object(NyxVM *vm, NyxClass *c, void *ptr)
{
    HostObj *o;
    IN_HEAP(vm, o = gc_new(GT_HOST, sizeof(HostObj)));
    o->kind = OPQ_HOST;
    o->cls = c;
    o->ptr = ptr;
    return MKPTR(TAG_OPAQUE, o);
}

void *nyx_object_ptr(NyxVal v, const NyxClass *c)
{
    if (!is_host_obj(v)) return NULL;
    HostObj *o = (HostObj *)PTR(v);
    return (!c || o->cls == c) ? o->ptr : NULL;
}

void api_free(NyxVM *vm)
{
    for (int32_t i = 0; i < vm->nclasses; i++) {
        free(vm->classes[i]->methods);
        free(vm->classes[i]);
    }
    free(vm->classes);
    free(vm->hostfns);
    free(vm->host_cache);
    free(vm->externs);
    free(vm->pins);
    free(vm->tostr_buf);
    free(vm->raise_msg);
    nx_prof_free(vm);
}

/* ---------- Корутини (Фаза E5) ---------- */
static int make_coro(NyxVM *vm, Func *f, int argc, const NyxVal *argv, NyxVal *co)
{
    Coro *c;
    IN_HEAP(vm, c = coro_new(vm, f, argv, argc));
    *co = MKPTR(TAG_OPAQUE, c);
    return NYX_OK;
}

int nyx_coroutine(NyxVM *vm, const char *name, int argc, const NyxVal *argv, NyxVal *co)
{
    *co = V_NULL;
    if (!vm->loaded) { set_final_error(vm, "програму не завантажено"); return NYX_ERR_LOAD; }
    Str *k = tmp_str(name);
    Val a;
    bool found = dict_get(vm->func_index, strv(k), &a);
    tmp_free(k);
    if (!found) {
        char m[600];
        snprintf(m, sizeof m, "функції '%s' у скрипті нема", name);
        set_final_error(vm, m);
        return NYX_ERR_RUNTIME;
    }
    Func *f;
    IN_HEAP(vm, f = gc_new(GT_FUNC, sizeof(Func)));
    memset(f, 0, sizeof *f);
    f->addr = as_int_raw(a);
    f->gen = vm->gen;
    for (int32_t i = 0; i < vm->nfuncs; i++)
        if (vm->funcs[i].addr == f->addr) { f->name = vm->funcs[i].name; break; }
    return make_coro(vm, f, argc, argv, co);
}

int nyx_coroutine_value(NyxVM *vm, NyxVal fn, int argc, const NyxVal *argv, NyxVal *co)
{
    *co = V_NULL;
    if (!IS_FUNC(fn) || AS_FUNC(fn)->native) {
        set_final_error(vm, "nyx_coroutine_value: потрібна функція скрипта");
        return NYX_ERR_RUNTIME;
    }
    return make_coro(vm, AS_FUNC(fn), argc, argv, co);
}

int nyx_resume(NyxVM *vm, NyxVal co, NyxVal in, NyxVal *out)
{
    NyxVal r = V_NULL;
    if (out) *out = V_NULL;
    Coro *c = as_coro(co);
    if (!c) { set_final_error(vm, "nyx_resume: значення не є корутиною"); return NYX_ERR_RUNTIME; }
    if (!vm->ran && vm->native_depth == 0) { set_final_error(vm, "спершу nyx_run: корутини виконуються після верхнього рівня"); return NYX_ERR_RUNTIME; }
    int rc = vm_api_resume(vm, c, in, &r);
    if (rc == NYX_OK && out) *out = r;
    return rc;
}

int nyx_coroutine_done(NyxVal co)
{
    Coro *c = as_coro(co);
    return !c || c->state == CO_DEAD;
}
