/* Вбудовані функції nyxvm - "чиста" частина реєстру C#-VM
 * (VirtualMachine.cs, static VirtualMachine()): математика, рядки,
 * масиви, мапи, JSON, файли через stdio, облік виділень.
 * Мережа, процеси, GUI, графіка, БД, zip, regex, дати - не в ядрі:
 * їх дає програма-господар (рішення 29.11.2026, .arch/decisions.txt). */
#include "nx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <locale.h>

#define IDX_MSG "Index was outside the bounds of the array."
#define NEED(n) do { if (argc < (n)) return vm_fail(vm, IDX_MSG); } while (0)
#define NATIVE(name) static bool name(NyxVM *vm, Val *args, int argc, Val *out)

/* args[i]?.ToString() ?? "" */
static Str *str_arg(Val v)
{
    Str *s = net_to_string(v);
    return s ? s : str_new(0);
}

static bool num_arg(NyxVM *vm, Val v, double *d) { return to_double(vm, v, d); }

static bool as_list(NyxVM *vm, Val v, Arr **out)
{
    if (!IS_ARR(v)) return vm_fail_cast(vm, v, "System.Collections.Generic.List`1[System.Object]");
    *out = AS_ARR(v);
    return true;
}

static bool as_map(NyxVM *vm, Val v, Dict **out)
{
    if (!IS_MAP(v)) return vm_fail_cast(vm, v, "NyxilumLang.Runtime.NxMap");
    *out = AS_DICT(v);
    return true;
}

static bool as_func(NyxVM *vm, Val v, Func **out)
{
    if (!IS_FUNC(v)) return vm_fail_cast(vm, v, "NyxilumLang.Runtime.NxFunctionRef");
    *out = AS_FUNC(v);
    return true;
}

/* Convert.ToInt32(object): double - банківське заокруглення з перевіркою
 * меж, рядок - int.Parse. */
static bool convert_to_int32(NyxVM *vm, Val v, int32_t *out)
{
    if (IS_STR(v)) {
        Str *s = AS_STR(v);
        int32_t i = 0, n = s->len;
        while (i < n && (s->s[i] == ' ' || (s->s[i] >= 9 && s->s[i] <= 13))) i++;
        while (n > i && (s->s[n - 1] == ' ' || (s->s[n - 1] >= 9 && s->s[n - 1] <= 13) || s->s[n - 1] == 0)) n--;
        bool neg = false, ok = i < n;
        if (ok && (s->s[i] == '-' || s->s[i] == '+')) { neg = s->s[i] == '-'; i++; ok = i < n; }
        long long r = 0;
        for (; ok && i < n; i++) {
            if (s->s[i] < '0' || s->s[i] > '9') { ok = false; break; }
            r = r * 10 + (s->s[i] - '0');
            if (r > 2147483648LL) return vm_fail(vm, "Value was either too large or too small for an Int32.");
        }
        if (!ok) {
            char *u = str_to_utf8(s, NULL);
            vm_fail(vm, "The input string '%s' was not in a correct format.", u);
            free(u);
            return false;
        }
        if (neg) r = -r;
        if (r > 2147483647LL) return vm_fail(vm, "Value was either too large or too small for an Int32.");
        *out = (int32_t)r;
        return true;
    }
    double d = 0;
    if (!to_double(vm, v, &d)) return false;
    double r = nearbyint(d);
    if (!(r >= -2147483648.0 && r <= 2147483647.0)) return vm_fail(vm, "Value was either too large or too small for an Int32.");
    *out = (int32_t)r;
    return true;
}

/* ---------- Математика ---------- */
#define MATH1(fname, expr) NATIVE(fname) { double x; NEED(1); if (!num_arg(vm, args[0], &x)) return false; *out = num(expr); return true; }
MATH1(n_abs, fabs(x))
MATH1(n_sqrt, sqrt(x))
MATH1(n_sin, sin(x))
MATH1(n_cos, cos(x))
MATH1(n_tan, tan(x))
MATH1(n_round, nearbyint(x))
MATH1(n_floor, floor(x))
MATH1(n_ceil, ceil(x))
/* Фаза E5: як у C#-VM (sign: NaN -> 0; lerp - та сама формула) */
MATH1(n_asin, asin(x))
MATH1(n_acos, acos(x))
MATH1(n_atan, atan(x))
MATH1(n_exp, exp(x))
MATH1(n_log, log(x))
MATH1(n_sign, x > 0 ? 1.0 : x < 0 ? -1.0 : 0.0)

NATIVE(n_atan2)
{
    double y = 0, x = 0;
    NEED(2);
    if (!num_arg(vm, args[0], &y) || !num_arg(vm, args[1], &x)) return false;
    *out = num(atan2(y, x));
    return true;
}

NATIVE(n_lerp)
{
    double a = 0, b = 0, t = 0;
    NEED(3);
    if (!num_arg(vm, args[0], &a) || !num_arg(vm, args[1], &b) || !num_arg(vm, args[2], &t)) return false;
    /* кожен крок - окремим присвоєнням: на x87 (-m32) інакше проміжне
     * значення лишається 80-бітним і результат відрізняється від C# */
    double d = b - a;
    double m = d * t;
    *out = num(a + m);
    return true;
}

/* ім'я структури (поле __type) або null - як StructTypeOf у C#-VM */
NATIVE(n_structName)
{
    (void)vm;
    *out = V_NULL;
    Val tv;
    if (argc > 0 && IS_DICT(args[0]) && dict_get(AS_DICT(args[0]), strv(str_c("__type")), &tv)) {
        Str *t = net_to_string(tv);
        if (t) *out = strv(t);
    }
    return true;
}

NATIVE(n_pi)
{
    (void)vm; (void)args; (void)argc;
    *out = num(3.14159265358979323846);
    return true;
}

NATIVE(n_pow)
{
    double x = 0, y = 0;
    NEED(2);
    if (!num_arg(vm, args[0], &x) || !num_arg(vm, args[1], &y)) return false;
    *out = num(pow(x, y));
    return true;
}

static bool minmax(NyxVM *vm, Val *args, int argc, Val *out, bool is_max)
{
    NEED(1);
    if (IS_ARR(args[0])) {
        Arr *a = AS_ARR(args[0]);
        if (a->len == 0) return vm_fail(vm, "Sequence contains no elements");
        double v;
        if (!to_double(vm, a->items[0], &v)) return false;
        int32_t i = 1;
        if (is_max) {
            /* Enumerable.Max: NaN на початку пропускається */
            while (v != v && i < a->len) { if (!to_double(vm, a->items[i++], &v)) return false; }
            for (; i < a->len; i++) { double x; if (!to_double(vm, a->items[i], &x)) return false; if (x > v) v = x; }
        } else {
            if (v == v) {
                for (; i < a->len; i++) {
                    double x;
                    if (!to_double(vm, a->items[i], &x)) return false;
                    if (x < v) v = x;
                    else if (x != x) { v = x; break; }
                }
            }
        }
        *out = num(v);
        return true;
    }
    double x = 0, y = 0;
    NEED(2);
    if (!num_arg(vm, args[0], &x) || !num_arg(vm, args[1], &y)) return false;
    *out = num(is_max ? net_max(x, y) : net_min(x, y));
    return true;
}
NATIVE(n_max) { return minmax(vm, args, argc, out, true); }
NATIVE(n_min) { return minmax(vm, args, argc, out, false); }

NATIVE(n_clamp)
{
    double v, lo, hi;
    NEED(3);
    if (!num_arg(vm, args[1], &lo) || !num_arg(vm, args[2], &hi) || !num_arg(vm, args[0], &v)) return false;
    *out = num(net_max(lo, net_min(hi, v)));
    return true;
}

NATIVE(n_toFixed)
{
    double d = 0;
    int32_t n = 0;
    NEED(2);
    if (!num_arg(vm, args[0], &d) || !trunc_to_int(vm, args[1], &n)) return false;
    if (n < 0 || n > 999999999) return vm_fail(vm, "Format specifier was invalid.");
    if (d != d) { *out = strv(str_c("NaN")); return true; }
    if (isinf(d)) { *out = strv(str_c(d > 0 ? "Infinity" : "-Infinity")); return true; }
    int len = snprintf(NULL, 0, "%.*f", n, d);
    char *buf = nx_alloc((size_t)len + 1);
    snprintf(buf, (size_t)len + 1, "%.*f", n, d);
    const char *pt = localeconv()->decimal_point;
    if (pt && *pt && *pt != '.') for (char *p = buf; *p; p++) if (*p == *pt) *p = '.';
    *out = strv(str_c(buf));
    free(buf);
    return true;
}

/* ---------- Випадкові числа (не криптостійкі, як Random) ---------- */
/* Стан - свій у кожного потоку (H3.2); адреса змінної потоку в зерні - щоб
 * потоки, що стартували в ту саму мить, не мали однакових послідовностей. */
static NX_TLS uint64_t rng_state;
static uint64_t rng_next(void)
{
    if (!rng_state)
        rng_state = ((uint64_t)time(NULL) * 6364136223846793005ull + (uint64_t)clock() + 1442695040888963407ull)
                    ^ ((uint64_t)(uintptr_t)&rng_state * 0x9E3779B97F4A7C15ull);
    if (!rng_state) rng_state = 1;
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return rng_state;
}

NATIVE(n_randomInt)
{
    int32_t a = 0, b = 0;
    NEED(2);
    if (!trunc_to_int(vm, args[0], &a) || !trunc_to_int(vm, args[1], &b)) return false;
    long long hi = (long long)b + 1;
    if (hi > 2147483647LL) hi = (int32_t)hi; /* b + 1 у C# переповнюється */
    if (a > hi) return vm_fail(vm, "'minValue' cannot be greater than maxValue. (Parameter 'minValue')");
    unsigned long long range = (unsigned long long)(hi - a);
    *out = num(range ? (double)(a + (long long)(rng_next() % range)) : (double)a);
    return true;
}

NATIVE(n_randomDouble)
{
    double a = 0, b = 0;
    NEED(2);
    if (!num_arg(vm, args[0], &a) || !num_arg(vm, args[1], &b)) return false;
    double r = (double)(rng_next() >> 11) / 9007199254740992.0;
    *out = num(a + r * (b - a));
    return true;
}

/* ---------- Типи й перетворення ---------- */
NATIVE(n_toString) { NEED(1); *out = strv(format_value(args[0])); return true; }
NATIVE(n_toInt) { double d; NEED(1); if (!to_double(vm, args[0], &d)) return false; *out = to_int_val(d); return true; }
NATIVE(n_toDouble) { double d; NEED(1); if (!to_double(vm, args[0], &d)) return false; *out = num(d); return true; }

NATIVE(n_typeOf)
{
    NEED(1);
    Val v = args[0];
    /* об'єкт програми-господаря - ім'я його класу (як GetType().Name у C#:
     * господар називає класи так само, напр. "ProcHandle", "database") */
    if (is_host_obj(v)) { *out = strv(((HostObj *)PTR(v))->cls->name); return true; }
    const char *t = IS_ARR(v) ? "array" : IS_MAP(v) ? "map" : IS_FUNC(v) ? "function" : IS_DICT(v) ? "struct"
                  : IS_STR(v) ? "string" : IS_BOOL(v) ? "bool" : IS_NUMBER(v) ? "number" : IS_NULL(v) ? "null"
                  : (IS_OPAQUE(v) && ((Opaque *)PTR(v))->kind == OPQ_VM) ? "VirtualMachine"
                  : as_coro(v) ? "coroutine" : "Dictionary`2";
    *out = strv(str_c(t));
    return true;
}
NATIVE(n_isNumber) { NEED(1); *out = BOOLV(IS_NUMBER(args[0])); return true; }
NATIVE(n_isString) { NEED(1); *out = BOOLV(IS_STR(args[0])); return true; }
NATIVE(n_isArray) { NEED(1); *out = BOOLV(IS_ARR(args[0])); return true; }
NATIVE(n_isBool) { NEED(1); *out = BOOLV(IS_BOOL(args[0])); return true; }
NATIVE(n_isNull) { NEED(1); *out = BOOLV(IS_NULL(args[0])); return true; }

NATIVE(n_charCode)
{
    NEED(1);
    Str *s = str_arg(args[0]);
    if (s->len == 0) return vm_fail(vm, "charCode: очікується непорожній рядок");
    *out = num(s->s[0]);
    return true;
}

NATIVE(n_fromCharCode)
{
    int32_t c = 0;
    NEED(1);
    if (!convert_to_int32(vm, args[0], &c)) return false;
    if (c >= 0x10000 && c <= 0x10FFFF) {
        /* поза BMP - сурогатна пара (раніше обрізалось до 16 біт) */
        uint16_t pr[2];
        pr[0] = (uint16_t)(0xD800 + ((c - 0x10000) >> 10));
        pr[1] = (uint16_t)(0xDC00 + ((c - 0x10000) & 0x3FF));
        *out = strv(str_from_utf16(pr, 2));
        return true;
    }
    uint16_t ch = (uint16_t)c;
    *out = strv(str_from_utf16(&ch, 1));
    return true;
}

/* ---------- Мапи ---------- */
NATIVE(n_newMap)
{
    (void)args; (void)argc;
    if (!record_alloc(vm)) return false;
    *out = MKPTR(TAG_MAP, dict_new());
    return true;
}

static bool key_ok(NyxVM *vm, Val k)
{
    if (IS_NULL(k)) return vm_fail(vm, "Value cannot be null. (Parameter 'key')");
    return true;
}

NATIVE(n_mapSet)
{
    Dict *d = NULL;
    NEED(3);
    if (!as_map(vm, args[0], &d) || !key_ok(vm, args[1])) return false;
    dict_set(d, args[1], args[2]);
    *out = V_NULL;
    return true;
}
NATIVE(n_mapGet)
{
    Dict *d = NULL;
    NEED(2);
    if (!as_map(vm, args[0], &d) || !key_ok(vm, args[1])) return false;
    if (!dict_get(d, args[1], out)) *out = V_NULL;
    return true;
}
NATIVE(n_mapHas)
{
    Dict *d = NULL;
    Val t;
    NEED(2);
    if (!as_map(vm, args[0], &d) || !key_ok(vm, args[1])) return false;
    *out = BOOLV(dict_get(d, args[1], &t));
    return true;
}
NATIVE(n_mapRemove)
{
    Dict *d = NULL;
    NEED(2);
    if (!as_map(vm, args[0], &d) || !key_ok(vm, args[1])) return false;
    *out = BOOLV(dict_remove(d, args[1]));
    return true;
}
static bool map_list(NyxVM *vm, Val *args, int argc, Val *out, bool keys)
{
    Dict *d = NULL;
    NEED(1);
    if (!as_map(vm, args[0], &d)) return false;
    Arr *a = arr_new(dict_size(d));
    for (int32_t i = 0; i < d->count; i++)
        if (dict_live(d, i)) arr_push(a, keys ? d->ents[i].key : d->ents[i].val);
    *out = arrv(a);
    return true;
}
NATIVE(n_mapKeys) { return map_list(vm, args, argc, out, true); }
NATIVE(n_mapValues) { return map_list(vm, args, argc, out, false); }

/* ---------- Облік виділень ---------- */
NATIVE(n_gc_stats)
{
    (void)args; (void)argc;
    Dict *d = dict_new();   /* Dictionary<string,object> без __type */
    dict_set(d, strv(str_c("allocated")), num((double)vm->allocated));
    dict_set(d, strv(str_c("limit")), num(vm->alloc_limit > 0 ? (double)vm->alloc_limit : -1.0));
    dict_set(d, strv(str_c("bytesEstimate")), num((double)vm->allocated * 64.0));
    *out = MKPTR(TAG_DICT, d);
    return true;
}
/* Збирати просто тут не можна: вбудована функція може бути викликана
 * з колбека sort/mapArr, чиї проміжні значення живуть у змінних C.
 * Повний цикл - на найближчій безпечній точці. */
NATIVE(n_gc_collect) { (void)args; (void)argc; vm->heap.full_requested = true; *out = V_NULL; return true; }
NATIVE(n_gc_limit)
{
    double d = 0;
    NEED(1);
    if (!num_arg(vm, args[0], &d)) return false;
    long long l = d != d ? 0 : d >= 9.2e18 ? (long long)9.2e18 : d <= -9.2e18 ? -(long long)9.2e18 : (long long)d;
    vm->alloc_limit = l > 0 ? l : 0;
    *out = V_NULL;
    return true;
}

/* ---------- Сортування: порт ArraySortHelper<T>.IntrospectiveSort ----------
 * List.Sort у .NET нестабільний - щоб порядок однакових елементів
 * збігався з C#-VM, алгоритм повторено крок у крок. */
typedef struct SortCtx {
    NyxVM *vm;
    Func *cmp;          /* NULL - природний порядок */
    bool failed;
} SortCtx;

static int natural_cmp(Val a, Val b)
{
    if (IS_NUMBER(a) && IS_NUMBER(b)) {
        double x = IS_INT(a) ? as_int_raw(a) : as_double_raw(a);
        double y = IS_INT(b) ? as_int_raw(b) : as_double_raw(b);
        if (x < y) return -1;
        if (x > y) return 1;
        if (x == y) return 0;
        if (x != x) return y != y ? 0 : -1;
        return 1;
    }
    Str *s = net_to_string(a), *t = net_to_string(b);
    if (!s) return t ? -1 : 0;
    if (!t) return 1;
    return str_cmp_ordinal(s, t);
}

static int scmp(SortCtx *c, Val a, Val b)
{
    if (c->failed) return 0;
    if (!c->cmp) return natural_cmp(a, b);
    Val args[2] = { a, b }, r;
    double d = 0;
    if (!vm_invoke(c->vm, c->cmp, args, 2, &r) || !to_double(c->vm, r, &d)) { c->failed = true; return 0; }
    if (d != d) {
        vm_fail(c->vm, "Function does not accept floating point Not-a-Number values.");
        c->failed = true;
        return 0;
    }
    return d > 0 ? 1 : d < 0 ? -1 : 0;
}

static void swapv(Val *k, int i, int j) { Val t = k[i]; k[i] = k[j]; k[j] = t; }
static void swap_if_greater(SortCtx *c, Val *k, int i, int j) { if (scmp(c, k[i], k[j]) > 0) swapv(k, i, j); }

static void insertion_sort(SortCtx *c, Val *k, int n)
{
    for (int i = 0; i < n - 1 && !c->failed; i++) {
        Val t = k[i + 1];
        int j = i;
        while (j >= 0 && scmp(c, t, k[j]) < 0) { k[j + 1] = k[j]; j--; }
        k[j + 1] = t;
    }
}

static void down_heap(SortCtx *c, Val *k, int i, int n)
{
    Val d = k[i - 1];
    while (i <= n >> 1) {
        int child = 2 * i;
        if (child < n && scmp(c, k[child - 1], k[child]) < 0) child++;
        if (!(scmp(c, d, k[child - 1]) < 0)) break;
        k[i - 1] = k[child - 1];
        i = child;
    }
    k[i - 1] = d;
}

static void heap_sort(SortCtx *c, Val *k, int n)
{
    for (int i = n >> 1; i >= 1; i--) down_heap(c, k, i, n);
    for (int i = n; i > 1; i--) { swapv(k, 0, i - 1); down_heap(c, k, 1, i - 1); }
}

static int pick_pivot_and_partition(SortCtx *c, Val *k, int n)
{
    int hi = n - 1, middle = hi >> 1;
    swap_if_greater(c, k, 0, middle);
    swap_if_greater(c, k, 0, hi);
    swap_if_greater(c, k, middle, hi);
    Val pivot = k[middle];
    swapv(k, middle, hi - 1);
    int left = 0, right = hi - 1;
    while (left < right && !c->failed) {
        while (left < hi && scmp(c, k[++left], pivot) < 0) {}
        while (right > 0 && scmp(c, pivot, k[--right]) < 0) {}
        if (left >= right) break;
        swapv(k, left, right);
    }
    if (left != hi - 1) swapv(k, left, hi - 1);
    return left;
}

static void intro_sort(SortCtx *c, Val *k, int n, int depth)
{
    while (n > 1 && !c->failed) {
        if (n <= 16) {
            if (n == 2) { swap_if_greater(c, k, 0, 1); return; }
            if (n == 3) { swap_if_greater(c, k, 0, 1); swap_if_greater(c, k, 0, 2); swap_if_greater(c, k, 1, 2); return; }
            insertion_sort(c, k, n);
            return;
        }
        if (depth == 0) { heap_sort(c, k, n); return; }
        depth--;
        int p = pick_pivot_and_partition(c, k, n);
        intro_sort(c, k + p + 1, n - (p + 1), depth);
        n = p;
    }
}

NATIVE(n_sort)
{
    Arr *src = NULL;
    NEED(1);
    if (!as_list(vm, args[0], &src)) return false;
    Arr *a = arr_new(src->len);
    memcpy(a->items, src->items, (size_t)src->len * sizeof(Val));
    a->len = src->len;
    gc_barrier_n(a, a->items, a->len);
    SortCtx c = { vm, NULL, false };
    if (argc >= 2 && !IS_NULL(args[1]) && !as_func(vm, args[1], &c.cmp)) return false;
    if (a->len > 1) {
        int lg = 0;
        for (uint32_t n = (uint32_t)a->len; n > 1; n >>= 1) lg++;
        intro_sort(&c, a->items, a->len, 2 * (lg + 1));
    }
    if (c.failed) {
        if (vm->exiting || vm->fatal) return false;   /* ліміт пісочниці - зі своїм текстом */
        return vm_fail(vm, "Failed to compare two elements in the array.");
    }
    *out = arrv(a);
    return true;
}

/* ---------- Функції вищого порядку ---------- */
NATIVE(n_mapArr)
{
    Arr *a = NULL;
    Func *f = NULL;
    NEED(2);
    if (!as_list(vm, args[0], &a) || !as_func(vm, args[1], &f)) return false;
    Arr *r = arr_new(a->len);
    for (int32_t i = 0; i < a->len; i++) {
        Val x;
        if (!vm_invoke(vm, f, &a->items[i], 1, &x)) return false;
        arr_push(r, x);
    }
    *out = arrv(r);
    return true;
}

NATIVE(n_filter)
{
    Arr *a = NULL;
    Func *f = NULL;
    NEED(2);
    if (!as_list(vm, args[0], &a) || !as_func(vm, args[1], &f)) return false;
    Arr *r = arr_new(4);
    for (int32_t i = 0; i < a->len; i++) {
        Val x, item = a->items[i];
        bool keep;
        if (!vm_invoke(vm, f, &item, 1, &x) || !to_bool(vm, x, &keep)) return false;
        if (keep) arr_push(r, item);
    }
    *out = arrv(r);
    return true;
}

NATIVE(n_reduce)
{
    Arr *a = NULL;
    Func *f = NULL;
    NEED(3);
    if (!as_list(vm, args[0], &a) || !as_func(vm, args[1], &f)) return false;
    Val acc = args[2];
    for (int32_t i = 0; i < a->len; i++) {
        Val p[2] = { acc, a->items[i] };
        if (!vm_invoke(vm, f, p, 2, &acc)) return false;
    }
    *out = acc;
    return true;
}

NATIVE(n_callWithArgs)
{
    Func *f = NULL;
    Arr *a = NULL;
    NEED(2);
    if (!as_func(vm, args[0], &f) || !as_list(vm, args[1], &a)) return false;
    Val *copy = nx_alloc((size_t)(a->len + 1) * sizeof(Val));
    memcpy(copy, a->items, (size_t)a->len * sizeof(Val));
    bool ok = vm_invoke(vm, f, copy, a->len, out);
    free(copy);
    return ok;
}

/* ---------- JSON (NxJson.cs) ---------- */
static void json_str(SB *b, const Str *s)
{
    sb_putc(b, '"');
    for (int32_t i = 0; i < s->len; i++) {
        uint16_t c = s->s[i];
        switch (c) {
        case '"': sb_putc8(b, "\\\""); break;
        case '\\': sb_putc8(b, "\\\\"); break;
        case '\n': sb_putc8(b, "\\n"); break;
        case '\r': sb_putc8(b, "\\r"); break;
        case '\t': sb_putc8(b, "\\t"); break;
        default:
            if (c < 32) {   /* решта керівних: у JSON дозволені лише як \u00XX */
                char u[8];
                snprintf(u, sizeof u, "\\u%04x", c);
                sb_putc8(b, u);
            } else sb_putc(b, c);
        }
    }
    sb_putc(b, '"');
}

static void json_write(SB *b, Val v, int depth)
{
    if (b->over || (nx_heap && nx_heap->bomb)) return;
    if (depth > NX_MAX_DEPTH && (IS_ARR(v) || IS_MAP(v) || IS_DICT(v))) {   /* цикл у даних (Фаза E6) */
        if (nx_heap && !nx_heap->bomb) nx_heap->bomb = NX_BOMB_DEEP;
        return;
    }
    if (IS_NULL(v)) sb_putc8(b, "null");
    else if (IS_BOOL(v)) sb_putc8(b, v == V_TRUE ? "true" : "false");
    else if (IS_DOUBLE(v)) sb_double(b, as_double_raw(v));
    else if (IS_INT(v)) { char t[16]; snprintf(t, sizeof t, "%d", (int)as_int_raw(v)); sb_putc8(b, t); }
    else if (IS_STR(v)) json_str(b, AS_STR(v));
    else if (IS_ARR(v)) {
        Arr *a = AS_ARR(v);
        sb_putc(b, '[');
        for (int32_t i = 0; i < a->len && !b->over && !(nx_heap && nx_heap->bomb); i++) { if (i) sb_putc(b, ','); json_write(b, a->items[i], depth + 1); }
        sb_putc(b, ']');
    } else if (IS_MAP(v) || IS_DICT(v)) {
        Dict *d = AS_DICT(v);
        bool first = true;
        sb_putc(b, '{');
        for (int32_t i = 0; i < d->count && !b->over && !(nx_heap && nx_heap->bomb); i++) {
            if (!dict_live(d, i)) continue;
            Val k = d->ents[i].key;
            if (IS_DICT(v) && IS_STR(k) && str_eq_c(AS_STR(k), "__type")) continue;
            if (!first) sb_putc(b, ',');
            first = false;
            json_str(b, str_arg(k));
            sb_putc(b, ':');
            json_write(b, d->ents[i].val, depth + 1);
        }
        sb_putc(b, '}');
    } else json_str(b, str_arg(v));
}

NATIVE(n_toJson)
{
    SB b;
    NEED(1);
    sb_init(&b);
    json_write(&b, args[0], 0);
    *out = strv(sb_done(&b));
    return true;
}

static bool is_white(uint16_t c)
{
    return (c >= 9 && c <= 13) || c == ' ' || c == 0x85 || c == 0xA0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}

typedef struct JP { NyxVM *vm; const uint16_t *s; int32_t n, pos; } JP;

static bool jp_value(JP *p, Val *out, int depth);

static void jp_ws(JP *p) { while (p->pos < p->n && is_white(p->s[p->pos])) p->pos++; }

static bool jp_string(JP *p, Str **out)
{
    if (p->pos >= p->n || p->s[p->pos] != '"') return vm_fail(p->vm, "Очікувався рядок у JSON");
    p->pos++;
    SB b;
    sb_init(&b);
    while (p->pos < p->n && p->s[p->pos] != '"') {
        uint16_t c = p->s[p->pos];
        if (c == '\\' && p->pos + 1 < p->n) {
            uint16_t nx = p->s[p->pos + 1];
            if (nx == 'u') {
                unsigned code = 0;
                bool ok = p->pos + 6 <= p->n;
                for (int i = 0; ok && i < 4; i++) {
                    uint16_t h = p->s[p->pos + 2 + i];
                    code <<= 4;
                    if (h >= '0' && h <= '9') code |= h - '0';
                    else if (h >= 'a' && h <= 'f') code |= h - 'a' + 10;
                    else if (h >= 'A' && h <= 'F') code |= h - 'A' + 10;
                    else ok = false;
                }
                if (!ok) { free(b.s); return vm_fail(p->vm, "Невалідна \\u-послідовність у JSON на позиції %d", p->pos); }
                sb_putc(&b, (uint16_t)code);
                p->pos += 6;
                continue;
            }
            uint16_t r = nx == 'n' ? '\n' : nx == 't' ? '\t' : nx == 'r' ? '\r' : nx == 'b' ? '\b' : nx == 'f' ? '\f' : nx;
            sb_putc(&b, r);
            p->pos += 2;
        } else {
            sb_putc(&b, c);
            p->pos++;
        }
    }
    p->pos++;
    *out = sb_done(&b);
    return true;
}

static bool jp_expect(JP *p, const char *lit)
{
    int32_t n = (int32_t)strlen(lit);
    bool ok = p->pos + n <= p->n;
    for (int32_t i = 0; ok && i < n; i++) if (p->s[p->pos + i] != (uint16_t)lit[i]) ok = false;
    if (!ok) return vm_fail(p->vm, "Очікувалось '%s' у JSON на позиції %d", lit, p->pos);
    p->pos += n;
    return true;
}

static bool jp_value(JP *p, Val *out, int depth)
{
    jp_ws(p);
    if (p->pos >= p->n) return vm_fail(p->vm, "Неочікуваний кінець JSON");
    if (depth > 2000) return vm_fail(p->vm, "Занадто глибоке вкладення JSON");
    uint16_t c = p->s[p->pos];
    if (c == '{') {
        Dict *d = dict_new();
        p->pos++;
        jp_ws(p);
        if (p->pos < p->n && p->s[p->pos] == '}') { p->pos++; *out = MKPTR(TAG_MAP, d); return true; }
        for (;;) {
            Str *k;
            Val v;
            jp_ws(p);
            if (!jp_string(p, &k)) return false;
            jp_ws(p);
            if (p->pos >= p->n || p->s[p->pos] != ':') return vm_fail(p->vm, "Очікувалось ':' у JSON-об'єкті");
            p->pos++;
            if (!jp_value(p, &v, depth + 1)) return false;
            dict_set(d, strv(k), v);
            jp_ws(p);
            if (p->pos < p->n && p->s[p->pos] == ',') { p->pos++; continue; }
            if (p->pos < p->n && p->s[p->pos] == '}') { p->pos++; break; }
            return vm_fail(p->vm, "Очікувалось ',' або '}' у JSON-об'єкті");
        }
        *out = MKPTR(TAG_MAP, d);
        return true;
    }
    if (c == '[') {
        Arr *a = arr_new(4);
        p->pos++;
        jp_ws(p);
        if (p->pos < p->n && p->s[p->pos] == ']') { p->pos++; *out = arrv(a); return true; }
        for (;;) {
            Val v;
            if (!jp_value(p, &v, depth + 1)) return false;
            arr_push(a, v);
            jp_ws(p);
            if (p->pos < p->n && p->s[p->pos] == ',') { p->pos++; continue; }
            if (p->pos < p->n && p->s[p->pos] == ']') { p->pos++; break; }
            return vm_fail(p->vm, "Очікувалось ',' або ']' у JSON-масиві");
        }
        *out = arrv(a);
        return true;
    }
    if (c == '"') { Str *s; if (!jp_string(p, &s)) return false; *out = strv(s); return true; }
    if (c == 't') { if (!jp_expect(p, "true")) return false; *out = V_TRUE; return true; }
    if (c == 'f') { if (!jp_expect(p, "false")) return false; *out = V_FALSE; return true; }
    if (c == 'n') { if (!jp_expect(p, "null")) return false; *out = V_NULL; return true; }
    int32_t start = p->pos;
    while (p->pos < p->n) {
        uint16_t d = p->s[p->pos];
        if ((d >= '0' && d <= '9') || d == '-' || d == '+' || d == '.' || d == 'e' || d == 'E') p->pos++;
        else break;
    }
    Str *t = str_from_utf16(p->s + start, p->pos - start);
    double d = 0;
    if (!parse_net_double(t, &d)) {
        char *u = str_to_utf8(t, NULL);
        vm_fail(p->vm, "The input string '%s' was not in a correct format.", u);
        free(u);
        return false;
    }
    *out = num(d);
    return true;
}

NATIVE(n_fromJson)
{
    NEED(1);
    Str *s = str_arg(args[0]);
    JP p = { vm, s->s, s->len, 0 };
    return jp_value(&p, out, 0);
}

/* ---------- Регістр (InvariantCulture, проста карта Unicode) ---------- */
static uint16_t to_upper16(uint16_t c)
{
    if (c < 0x80) return (c >= 'a' && c <= 'z') ? (uint16_t)(c - 32) : c;
    if (c == 0xB5) return 0x39C;
    if (c == 0xFF) return 0x178;
    if ((c >= 0xE0 && c <= 0xFE && c != 0xF7)) return (uint16_t)(c - 32);
    if (c >= 0x100 && c <= 0x17F) {
        if (c == 0x131) return 'I';
        if (c == 0x17F) return 'S';
        if (c == 0x138 || c == 0x149 || c == 0x130) return c;
        if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) return (c & 1) ? c : (uint16_t)(c - 1);
        return (c & 1) ? (uint16_t)(c - 1) : c;
    }
    if (c >= 0x3B1 && c <= 0x3C9 && c != 0x3C2) return (uint16_t)(c - 32);
    if (c == 0x3C2) return 0x3A3;
    if (c == 0x3AC) return 0x386;
    if (c >= 0x3AD && c <= 0x3AF) return (uint16_t)(c - 37);
    if (c == 0x3CC) return 0x38C;
    if (c == 0x3CD || c == 0x3CE) return (uint16_t)(c - 63);
    if (c >= 0x430 && c <= 0x44F) return (uint16_t)(c - 32);
    if (c >= 0x450 && c <= 0x45F) return (uint16_t)(c - 80);
    if ((c >= 0x460 && c <= 0x481) || (c >= 0x48A && c <= 0x4BF) || (c >= 0x4D0 && c <= 0x52F)) return (c & 1) ? (uint16_t)(c - 1) : c;
    if (c >= 0x4C1 && c <= 0x4CE) return (c & 1) ? c : (uint16_t)(c - 1);
    if (c == 0x4CF) return 0x4C0;
    if (c >= 0x561 && c <= 0x586) return (uint16_t)(c - 48);
    if ((c >= 0x1E00 && c <= 0x1E95) || (c >= 0x1EA0 && c <= 0x1EFF)) return (c & 1) ? (uint16_t)(c - 1) : c;
    if (c >= 0xFF41 && c <= 0xFF5A) return (uint16_t)(c - 32);
    return c;
}

static uint16_t to_lower16(uint16_t c)
{
    if (c < 0x80) return (c >= 'A' && c <= 'Z') ? (uint16_t)(c + 32) : c;
    if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return (uint16_t)(c + 32);
    if (c >= 0x100 && c <= 0x17F) {
        if (c == 0x130) return 'i';
        if (c == 0x178) return 0xFF;
        if (c == 0x131 || c == 0x138 || c == 0x149 || c == 0x17F) return c;
        if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) return (c & 1) ? (uint16_t)(c + 1) : c;
        return (c & 1) ? c : (uint16_t)(c + 1);
    }
    if (c >= 0x391 && c <= 0x3A9 && c != 0x3A2) return (uint16_t)(c + 32);
    if (c == 0x386) return 0x3AC;
    if (c >= 0x388 && c <= 0x38A) return (uint16_t)(c + 37);
    if (c == 0x38C) return 0x3CC;
    if (c == 0x38E || c == 0x38F) return (uint16_t)(c + 63);
    if (c >= 0x410 && c <= 0x42F) return (uint16_t)(c + 32);
    if (c >= 0x400 && c <= 0x40F) return (uint16_t)(c + 80);
    if ((c >= 0x460 && c <= 0x481) || (c >= 0x48A && c <= 0x4BF) || (c >= 0x4D0 && c <= 0x52F)) return (c & 1) ? c : (uint16_t)(c + 1);
    if (c >= 0x4C1 && c <= 0x4CE) return (c & 1) ? (uint16_t)(c + 1) : c;
    if (c == 0x4C0) return 0x4CF;
    if (c >= 0x531 && c <= 0x556) return (uint16_t)(c + 48);
    if ((c >= 0x1E00 && c <= 0x1E95) || (c >= 0x1EA0 && c <= 0x1EFF)) return (c & 1) ? c : (uint16_t)(c + 1);
    if (c >= 0xFF21 && c <= 0xFF3A) return (uint16_t)(c + 32);
    return c;
}

static bool map_case(NyxVM *vm, Val *args, int argc, Val *out, bool up)
{
    NEED(1);
    Str *s = str_arg(args[0]);
    Str *r = str_new(s->len);
    for (int32_t i = 0; i < s->len; i++) r->s[i] = up ? to_upper16(s->s[i]) : to_lower16(s->s[i]);
    *out = strv(r);
    return true;
}
NATIVE(n_toUpper) { return map_case(vm, args, argc, out, true); }
NATIVE(n_toLower) { return map_case(vm, args, argc, out, false); }

/* ---------- Рядки ---------- */
static int32_t str_index_of(const Str *s, const Str *t, int32_t from)
{
    if (t->len == 0) return from <= s->len ? from : -1;
    for (int32_t i = from; i + t->len <= s->len; i++)
        if (s->s[i] == t->s[0] && memcmp(s->s + i, t->s, (size_t)t->len * 2) == 0) return i;
    return -1;
}

NATIVE(n_len)
{
    NEED(1);
    Val v = args[0];
    if (IS_ARR(v)) *out = num(AS_ARR(v)->len);
    else if (IS_STR(v)) *out = num(AS_STR(v)->len);
    else if (IS_DICT(v) || IS_MAP(v)) *out = num(dict_size(AS_DICT(v)));
    else *out = num(0);
    return true;
}

NATIVE(n_substring)
{
    int32_t start = 0, len = 0;
    NEED(2);
    Str *s = str_arg(args[0]);
    if (!trunc_to_int(vm, args[1], &start)) return false;
    if (argc > 2) { if (!trunc_to_int(vm, args[2], &len)) return false; }
    else len = s->len - start;
    if (start < 0) start = 0;
    if (len < 0) len = s->len - start;
    if ((long long)start + len > s->len) len = s->len - start;
    if (start > s->len) return vm_fail(vm, "startIndex cannot be larger than length of string. (Parameter 'startIndex')");
    if (len < 0) return vm_fail(vm, "Length cannot be less than zero. (Parameter 'length')");
    *out = strv(str_from_utf16(s->s + start, len));
    return true;
}

NATIVE(n_replace)
{
    NEED(3);
    Str *s = str_arg(args[0]), *o = str_arg(args[1]), *n = str_arg(args[2]);
    if (o->len == 0) return vm_fail(vm, "String cannot be of zero length. (Parameter 'oldValue')");
    SB b;
    sb_init(&b);
    int32_t i = 0, j;
    while ((j = str_index_of(s, o, i)) >= 0) {
        sb_puts16(&b, s->s + i, j - i);
        sb_putstr(&b, n);
        i = j + o->len;
    }
    sb_puts16(&b, s->s + i, s->len - i);
    *out = strv(sb_done(&b));
    return true;
}

NATIVE(n_contains)
{
    NEED(2);
    if (IS_ARR(args[0])) {
        Arr *a = AS_ARR(args[0]);
        bool f = false;
        for (int32_t i = 0; i < a->len && !f; i++) f = values_equal(a->items[i], args[1]);
        *out = BOOLV(f);
        return true;
    }
    *out = BOOLV(str_index_of(str_arg(args[0]), str_arg(args[1]), 0) >= 0);
    return true;
}

NATIVE(n_startsWith)
{
    NEED(2);
    Str *s = str_arg(args[0]), *t = str_arg(args[1]);
    *out = BOOLV(t->len <= s->len && memcmp(s->s, t->s, (size_t)t->len * 2) == 0);
    return true;
}

NATIVE(n_endsWith)
{
    NEED(2);
    Str *s = str_arg(args[0]), *t = str_arg(args[1]);
    *out = BOOLV(t->len <= s->len && memcmp(s->s + s->len - t->len, t->s, (size_t)t->len * 2) == 0);
    return true;
}

NATIVE(n_trim)
{
    NEED(1);
    Str *s = str_arg(args[0]);
    int32_t a = 0, b = s->len;
    while (a < b && is_white(s->s[a])) a++;
    while (b > a && is_white(s->s[b - 1])) b--;
    *out = strv(str_from_utf16(s->s + a, b - a));
    return true;
}

NATIVE(n_utf8ByteCount)
{
    size_t n;
    NEED(1);
    free(str_to_utf8(str_arg(args[0]), &n));
    *out = num((double)n);
    return true;
}

NATIVE(n_repeat)
{
    int32_t n = 0;
    NEED(2);
    Str *s = str_arg(args[0]);
    if (!trunc_to_int(vm, args[1], &n)) return false;
    if (n < 0) return vm_fail(vm, "Specified argument was out of the range of valid values. (Parameter 'count')");
    SB b;
    sb_init(&b);
    if (s->len > 0)   /* порожній рядок n разів - порожній, без мільярдів ітерацій */
        for (int32_t i = 0; i < n && !b.over; i++) sb_putstr(&b, s);
    *out = strv(sb_done(&b));
    return true;
}

NATIVE(n_indexOf)
{
    NEED(2);
    if (IS_ARR(args[0])) {
        Arr *a = AS_ARR(args[0]);
        int32_t r = -1;
        for (int32_t i = 0; i < a->len; i++) if (values_equal(a->items[i], args[1])) { r = i; break; }
        *out = num(r);
        return true;
    }
    *out = num(str_index_of(str_arg(args[0]), str_arg(args[1]), 0));
    return true;
}

NATIVE(n_reverse)
{
    NEED(1);
    if (IS_ARR(args[0])) {
        Arr *a = AS_ARR(args[0]);
        Arr *r = arr_new(a->len);
        for (int32_t i = a->len - 1; i >= 0; i--) arr_push(r, a->items[i]);
        *out = arrv(r);
        return true;
    }
    Str *s = str_arg(args[0]);
    Str *r = str_new(s->len);
    for (int32_t i = 0; i < s->len; i++) r->s[i] = s->s[s->len - 1 - i];
    *out = strv(r);
    return true;
}

NATIVE(n_split)
{
    NEED(2);
    Str *s = str_arg(args[0]), *sep = str_arg(args[1]);
    Arr *a = arr_new(4);
    if (sep->len == 0) { arr_push(a, strv(s)); *out = arrv(a); return true; }
    int32_t i = 0, j;
    while ((j = str_index_of(s, sep, i)) >= 0) {
        arr_push(a, strv(str_from_utf16(s->s + i, j - i)));
        i = j + sep->len;
    }
    arr_push(a, strv(str_from_utf16(s->s + i, s->len - i)));
    *out = arrv(a);
    return true;
}

NATIVE(n_join)
{
    Arr *a = NULL;
    NEED(2);
    if (!as_list(vm, args[0], &a)) return false;
    Str *sep = str_arg(args[1]);
    SB b;
    sb_init(&b);
    for (int32_t i = 0; i < a->len; i++) {
        if (i) sb_putstr(&b, sep);
        sb_format_value(&b, a->items[i]);
    }
    *out = strv(sb_done(&b));
    return true;
}

/* ---------- Масиви ---------- */
NATIVE(n_append)
{
    Arr *a = NULL;
    NEED(2);
    if (!as_list(vm, args[0], &a)) return false;
    arr_push(a, args[1]);
    *out = V_NULL;
    return true;
}

NATIVE(n_pop)
{
    Arr *a = NULL;
    NEED(1);
    if (!as_list(vm, args[0], &a)) return false;
    *out = a->len ? a->items[--a->len] : V_NULL;
    return true;
}

NATIVE(n_removeAt)
{
    Arr *a = NULL;
    int32_t i = 0;
    NEED(2);
    if (!as_list(vm, args[0], &a) || !trunc_to_int(vm, args[1], &i)) return false;
    if (i < 0 || i >= a->len)
        return vm_fail(vm, "Index was out of range. Must be non-negative and less than the size of the collection. (Parameter 'index')");
    memmove(a->items + i, a->items + i + 1, (size_t)(a->len - i - 1) * sizeof(Val));
    a->len--;
    /* збирач переглядає масив шматками: зсув міг перенести непереглянутий елемент у вже переглянуте */
    gc_barrier_n(a, a->items + i, a->len - i);
    *out = V_NULL;
    return true;
}

NATIVE(n_insert)
{
    Arr *a = NULL;
    int32_t i = 0;
    NEED(3);
    if (!as_list(vm, args[0], &a) || !trunc_to_int(vm, args[1], &i)) return false;
    if (i < 0 || i > a->len) return vm_fail(vm, "Index must be within the bounds of the List. (Parameter 'index')");
    arr_push(a, V_NULL);
    memmove(a->items + i + 1, a->items + i, (size_t)(a->len - 1 - i) * sizeof(Val));
    gc_barrier(a, args[2]);
    a->items[i] = args[2];
    *out = V_NULL;
    return true;
}

NATIVE(n_clear)
{
    Arr *a = NULL;
    NEED(1);
    if (!as_list(vm, args[0], &a)) return false;
    a->len = 0;
    *out = V_NULL;
    return true;
}

NATIVE(n_slice)
{
    Arr *a = NULL;
    int32_t s = 0, e = 0;
    NEED(2);
    if (!as_list(vm, args[0], &a) || !trunc_to_int(vm, args[1], &s)) return false;
    s = s < 0 ? 0 : s > a->len ? a->len : s;
    if (argc > 2) {
        if (!trunc_to_int(vm, args[2], &e)) return false;
        e = e < s ? s : e > a->len ? a->len : e;
    } else e = a->len;
    Arr *r = arr_new(e - s);
    for (int32_t i = s; i < e; i++) arr_push(r, a->items[i]);
    *out = arrv(r);
    return true;
}

NATIVE(n_unique)
{
    Arr *a = NULL;
    NEED(1);
    if (!as_list(vm, args[0], &a)) return false;
    Arr *r = arr_new(4);
    for (int32_t i = 0; i < a->len; i++) {
        bool seen = false;
        for (int32_t j = 0; j < r->len && !seen; j++) seen = values_equal(r->items[j], a->items[i]);
        if (!seen) arr_push(r, a->items[i]);
    }
    *out = arrv(r);
    return true;
}

/* ---------- Файли (лише stdio) ---------- */
static char *path_arg(Val v) { return str_to_utf8(str_arg(v), NULL); }

bool nx_is_regular_file(const char *p)
{
    FILE *f = nx_fopen(p, "rb");
    if (!f) return false;
    fgetc(f);
    bool ok = !ferror(f);   /* тека відкривається, але читання дає помилку */
    fclose(f);
    return ok;
}

bool nx_read_all(const char *p, char **data, size_t *len)
{
    FILE *f = nx_fopen(p, "rb");
    if (!f) return false;
    size_t cap = 4096, n = 0, k;
    char *buf = nx_alloc(cap);
    while ((k = fread(buf + n, 1, cap - n, f)) > 0) {
        n += k;
        if (n == cap) { cap *= 2; buf = nx_realloc(buf, cap); }
    }
    bool err = ferror(f) != 0;
    fclose(f);
    if (err) { free(buf); return false; }
    *data = buf;
    *len = n;
    return true;
}

/* File.ReadAllText: BOM UTF-8 / UTF-16 LE/BE, інакше UTF-8. */
Str *nx_decode_text(const char *d, size_t n)
{
    const unsigned char *u = (const unsigned char *)d;
    if (n >= 3 && u[0] == 0xEF && u[1] == 0xBB && u[2] == 0xBF) return str_from_utf8(d + 3, n - 3);
    if (n >= 2 && ((u[0] == 0xFF && u[1] == 0xFE) || (u[0] == 0xFE && u[1] == 0xFF))) {
        bool le = u[0] == 0xFF;
        Str *s = str_new((int32_t)((n - 2) / 2));
        for (int32_t i = 0; i < s->len; i++) {
            unsigned a = u[2 + 2 * i], b = u[3 + 2 * i];
            s->s[i] = (uint16_t)(le ? (a | (b << 8)) : ((a << 8) | b));
        }
        return s;
    }
    return str_from_utf8(d, n);
}

static bool file_not_found(NyxVM *vm, const char *p)
{
    return vm_fail(vm, "Could not find file '%s'.", p);
}

NATIVE(n_readFile)
{
    if (!vm_allowed(vm, NYX_ALLOW_FILES, "readFile")) return false;
    NEED(1);
    char *p = path_arg(args[0]), *d;
    size_t n;
    if (!nx_is_regular_file(p) || !nx_read_all(p, &d, &n)) { bool r = file_not_found(vm, p); free(p); return r; }
    *out = strv(nx_decode_text(d, n));
    free(d);
    free(p);
    return true;
}

NATIVE(n_readLines)
{
    if (!vm_allowed(vm, NYX_ALLOW_FILES, "readLines")) return false;
    NEED(1);
    char *p = path_arg(args[0]), *d;
    size_t n;
    if (!nx_is_regular_file(p) || !nx_read_all(p, &d, &n)) { bool r = file_not_found(vm, p); free(p); return r; }
    Str *s = nx_decode_text(d, n);
    free(d);
    free(p);
    Arr *a = arr_new(8);
    int32_t i = 0, st = 0;
    while (i < s->len) {
        if (s->s[i] == '\n' || s->s[i] == '\r') {
            arr_push(a, strv(str_from_utf16(s->s + st, i - st)));
            if (s->s[i] == '\r' && i + 1 < s->len && s->s[i + 1] == '\n') i++;
            st = i + 1;
        }
        i++;
    }
    if (st < s->len) arr_push(a, strv(str_from_utf16(s->s + st, s->len - st)));
    *out = arrv(a);
    return true;
}

static bool write_text(NyxVM *vm, Val *args, int argc, Val *out, const char *mode)
{
    if (!vm_allowed(vm, NYX_ALLOW_FILES, mode[0] == 'a' ? "appendFile" : "writeFile")) return false;
    NEED(2);
    char *p = path_arg(args[0]);
    size_t n;
    char *u = str_to_utf8(str_arg(args[1]), &n);
    FILE *f = nx_fopen(p, mode);
    if (!f) { vm_fail(vm, "Could not find a part of the path '%s'.", p); free(p); free(u); return false; }
    fwrite(u, 1, n, f);
    fclose(f);
    free(p);
    free(u);
    *out = V_TRUE;
    return true;
}
NATIVE(n_writeFile) { return write_text(vm, args, argc, out, "wb"); }
NATIVE(n_appendFile) { return write_text(vm, args, argc, out, "ab"); }

NATIVE(n_fileExists)
{
    if (!vm_allowed(vm, NYX_ALLOW_FILES, "fileExists")) return false;
    NEED(1);
    char *p = path_arg(args[0]);
    *out = BOOLV(nx_is_regular_file(p));
    free(p);
    return true;
}

NATIVE(n_deleteFile)
{
    if (!vm_allowed(vm, NYX_ALLOW_FILES, "deleteFile")) return false;
    NEED(1);
    char *p = path_arg(args[0]);
    if (!nx_is_regular_file(p)) { free(p); *out = V_FALSE; return true; }
    nx_remove(p);
    free(p);
    *out = V_TRUE;
    return true;
}

/* ---------- Вивід, вихід ---------- */
NATIVE(n_printNoNewLine)
{
    NEED(1);
    Str *s = net_to_string(args[0]);
    if (s) write_out_str(s);
    *out = V_NULL;
    return true;
}

NATIVE(n_exit)
{
    int32_t code = 0;
    if (!vm_allowed(vm, NYX_ALLOW_EXIT, "exit")) return false;
    NEED(1);
    (void)out;
    if (!trunc_to_int(vm, args[0], &code)) return false;
    vm->exit_code = code;
    vm->exiting = true;
    return false;
}

/* ---------- Реєстр ---------- */
typedef struct NEnt { const char *name; NativeFn fn; } NEnt;

static const NEnt NATIVES[] = {
    { "abs", n_abs }, { "sqrt", n_sqrt }, { "sin", n_sin }, { "cos", n_cos }, { "tan", n_tan },
    { "round", n_round }, { "floor", n_floor }, { "ceil", n_ceil }, { "pow", n_pow },
    { "max", n_max }, { "min", n_min }, { "clamp", n_clamp },
    { "asin", n_asin }, { "acos", n_acos }, { "atan", n_atan }, { "atan2", n_atan2 }, { "exp", n_exp },
    { "log", n_log }, { "sign", n_sign }, { "lerp", n_lerp }, { "pi", n_pi }, { "structName", n_structName },
    { "coroutine", n_coroutine }, { "resume", n_resume }, { "yield", n_yield }, { "wait", n_wait }, { "coDone", n_coDone }, { "toFixed", n_toFixed },
    { "randomInt", n_randomInt }, { "randomDouble", n_randomDouble },
    { "toString", n_toString }, { "toInt", n_toInt }, { "toDouble", n_toDouble }, { "typeOf", n_typeOf },
    { "isNumber", n_isNumber }, { "isString", n_isString }, { "isArray", n_isArray },
    { "isBool", n_isBool }, { "isNull", n_isNull },
    { "charCode", n_charCode }, { "fromCharCode", n_fromCharCode },
    { "newMap", n_newMap }, { "mapSet", n_mapSet }, { "mapGet", n_mapGet }, { "mapHas", n_mapHas },
    { "mapRemove", n_mapRemove }, { "mapKeys", n_mapKeys }, { "mapValues", n_mapValues },
    { "gc_stats", n_gc_stats }, { "gc_collect", n_gc_collect }, { "gc_limit", n_gc_limit },
    { "sort", n_sort }, { "mapArr", n_mapArr }, { "filter", n_filter }, { "reduce", n_reduce },
    { "callWithArgs", n_callWithArgs },
    { "toJson", n_toJson }, { "fromJson", n_fromJson },
    { "len", n_len }, { "substring", n_substring }, { "replace", n_replace },
    { "toUpper", n_toUpper }, { "toLower", n_toLower }, { "contains", n_contains },
    { "startsWith", n_startsWith }, { "endsWith", n_endsWith }, { "trim", n_trim },
    { "utf8ByteCount", n_utf8ByteCount }, { "repeat", n_repeat }, { "indexOf", n_indexOf },
    { "reverse", n_reverse }, { "split", n_split }, { "join", n_join },
    { "append", n_append }, { "pop", n_pop }, { "removeAt", n_removeAt }, { "insert", n_insert },
    { "clear", n_clear }, { "slice", n_slice }, { "unique", n_unique },
    { "readFile", n_readFile }, { "writeFile", n_writeFile }, { "appendFile", n_appendFile },
    { "fileExists", n_fileExists }, { "readLines", n_readLines }, { "deleteFile", n_deleteFile },
    { "printNoNewLine", n_printNoNewLine }, { "exit", n_exit },
};

NativeFn find_native(const Str *name)
{
    for (size_t i = 0; i < sizeof NATIVES / sizeof NATIVES[0]; i++)
        if (str_eq_c(name, NATIVES[i].name)) return NATIVES[i].fn;
    return NULL;
}
