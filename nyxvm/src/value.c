/* Значення nyxvm: пам'ять, рядки, масиви, словники, форматування,
 * перетворення типів - у точності як у C#-VM (VirtualMachine.cs). */
#include "nx.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <locale.h>

/* ---------- UTF-8 ----------
 * Один символ з u[i..n): кодпоінт у *cp, повертає кількість спожитих байтів.
 * Зіпсоване - U+FFFD на кожну найдовшу неправильну підпослідовність («maximal subpart»,
 * Unicode 3.9, як Encoding.UTF8 у .NET і WHATWG): початковий байт і ті продовження, що ще
 * могли б дати правильний символ (E0 A0..BF, ED 80..9F, F0 90..BF, F4 80..8F; C0 C1 F5..FF
 * і продовження без початку - завжди по одному). */
static size_t utf8_next(const unsigned char *u, size_t n, size_t i, uint32_t *cp)
{
    unsigned c = u[i], lo = 0x80, hi = 0xBF;
    size_t need, k;
    uint32_t v;
    if (c < 0x80) { *cp = c; return 1; }
    if (c >= 0xC2 && c <= 0xDF) { need = 1; v = c & 0x1F; }
    else if (c >= 0xE0 && c <= 0xEF) { need = 2; v = c & 0x0F; if (c == 0xE0) lo = 0xA0; else if (c == 0xED) hi = 0x9F; }
    else if (c >= 0xF0 && c <= 0xF4) { need = 3; v = c & 0x07; if (c == 0xF0) lo = 0x90; else if (c == 0xF4) hi = 0x8F; }
    else { *cp = 0xFFFD; return 1; }
    for (k = 1; k <= need; k++) {
        if (i + k >= n || u[i + k] < lo || u[i + k] > hi) { *cp = 0xFFFD; return k; }
        v = (v << 6) | (u[i + k] & 0x3F);
        lo = 0x80; hi = 0xBF;
    }
    *cp = v;
    return need + 1;
}

/* ---------- Файли ----------
 * Шляхи - UTF-8 (так їх дає мова й вшитий компілятор). fopen на Windows
 * розуміє лише кодову сторінку ANSI, тож там - _wfopen/_wremove з UTF-16
 * (функції CRT, не Win32 API). */
#ifdef _WIN32
#include <wchar.h>
static wchar_t *utf8_to_wide(const char *s)
{
    size_t n = strlen(s), i = 0;
    wchar_t *w = nx_alloc((n + 1) * sizeof(wchar_t)), *o = w;
    const unsigned char *u = (const unsigned char *)s;
    while (i < n) {
        uint32_t cp;
        i += utf8_next(u, n, i, &cp);
        if (cp >= 0x10000) { cp -= 0x10000; *o++ = (wchar_t)(0xD800 + (cp >> 10)); *o++ = (wchar_t)(0xDC00 + (cp & 0x3FF)); }
        else *o++ = (wchar_t)cp;
    }
    *o = 0;
    return w;
}

FILE *nx_fopen(const char *path, const char *mode)
{
    wchar_t *wp = utf8_to_wide(path), *wm = utf8_to_wide(mode);
    FILE *f = _wfopen(wp, wm);
    free(wp);
    free(wm);
    return f;
}

int nx_remove(const char *path)
{
    wchar_t *wp = utf8_to_wide(path);
    int r = _wremove(wp);
    free(wp);
    return r;
}
#else
FILE *nx_fopen(const char *path, const char *mode) { return fopen(path, mode); }
int nx_remove(const char *path) { return remove(path); }
#endif

/* Порівняння рядків < > за кодпоінтами (= побайтово в UTF-8), як
 * CompareCodePoints у C#-VM: перша відмінна одиниця UTF-16 переводиться
 * в порядок кодпоінтів (сурогатні пари - більші за U+E000..U+FFFF). */
int str_cmp_cp(const Str *a, const Str *b)
{
    int32_t n = a->len < b->len ? a->len : b->len;
    for (int32_t i = 0; i < n; i++) {
        int x = a->s[i], y = b->s[i];
        if (x == y) continue;
        if (x >= 0xD800) x = x <= 0xDFFF ? x + 0x2000 : x - 0x800;
        if (y >= 0xD800) y = y <= 0xDFFF ? y + 0x2000 : y - 0x800;
        return x < y ? -1 : 1;
    }
    return a->len < b->len ? -1 : a->len > b->len;
}

/* ---------- Пам'ять ---------- */
void *nx_alloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p) { fputs("nyxvm: не вистачило пам'яті\n", stderr); exit(70); }
    return p;
}

void *nx_realloc(void *p, size_t n)
{
    void *q = realloc(p, n ? n : 1);
    if (!q) { fputs("nyxvm: не вистачило пам'яті\n", stderr); exit(70); }
    return q;
}

/* ---------- Числа ---------- */
Val num(double d)
{
    Val v;
    if (d != d) return CANON_NAN;
    memcpy(&v, &d, 8);
    return v;
}

double as_double_raw(Val v)
{
    double d;
    memcpy(&d, &v, 8);
    return d;
}

/* ---------- Рядки ---------- */
Str *str_new(int32_t len)
{
    Str *s = gc_new(GT_STR, sizeof(Str) + (size_t)len * 2);
    s->len = len;
    s->hash = 0;
    return s;
}

Str *str_from_utf16(const uint16_t *src, int32_t len)
{
    Str *s = str_new(len);
    if (len) memcpy(s->s, src, (size_t)len * 2);
    return s;
}

/* UTF-8 -> UTF-16. Зіпсовані послідовності - U+FFFD (як .NET). */
Str *str_from_utf8(const char *p, size_t n)
{
    const unsigned char *u = (const unsigned char *)p;
    SB b;
    sb_init(&b);
    size_t i = 0;
    while (i < n) {
        uint32_t cp;
        i += utf8_next(u, n, i, &cp);
        if (cp >= 0x10000) {
            cp -= 0x10000;
            sb_putc(&b, (uint16_t)(0xD800 + (cp >> 10)));
            sb_putc(&b, (uint16_t)(0xDC00 + (cp & 0x3FF)));
        } else {
            sb_putc(&b, (uint16_t)cp);
        }
    }
    return sb_done(&b);
}

Str *str_c(const char *s) { return str_from_utf8(s, strlen(s)); }

Str *str_concat(Str *a, Str *b)
{
    Str *r = str_new(a->len + b->len);
    if (a->len) memcpy(r->s, a->s, (size_t)a->len * 2);
    if (b->len) memcpy(r->s + a->len, b->s, (size_t)b->len * 2);
    return r;
}

bool str_eq(const Str *a, const Str *b)
{
    return a == b || (a->len == b->len && memcmp(a->s, b->s, (size_t)a->len * 2) == 0);
}

bool str_eq_c(const Str *s, const char *ascii)
{
    size_t n = strlen(ascii);
    if ((size_t)s->len != n) return false;
    for (size_t i = 0; i < n; i++) if (s->s[i] != (unsigned char)ascii[i]) return false;
    return true;
}

uint32_t str_hash(Str *s)
{
    if (s->hash) return s->hash;
    uint32_t h = 2166136261u;
    for (int32_t i = 0; i < s->len; i++) { h ^= s->s[i]; h *= 16777619u; }
    if (!h) h = 1;
    s->hash = h;
    return h;
}

int str_cmp_ordinal(const Str *a, const Str *b)
{
    int32_t n = a->len < b->len ? a->len : b->len;
    for (int32_t i = 0; i < n; i++)
        if (a->s[i] != b->s[i]) return (int)a->s[i] - (int)b->s[i];
    return a->len - b->len;
}

/* UTF-16 -> UTF-8; поодинокий сурогат -> U+FFFD (як Console/UTF8Encoding у .NET). */
char *str_to_utf8(const Str *s, size_t *out_len)
{
    char *o = nx_alloc((size_t)s->len * 3 + 1);
    size_t k = 0;
    for (int32_t i = 0; i < s->len; i++) {
        uint32_t c = s->s[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < s->len && s->s[i + 1] >= 0xDC00 && s->s[i + 1] <= 0xDFFF) {
            c = 0x10000 + ((c - 0xD800) << 10) + (s->s[i + 1] - 0xDC00);
            i++;
        } else if (c >= 0xD800 && c <= 0xDFFF) {
            c = 0xFFFD;
        }
        if (c < 0x80) o[k++] = (char)c;
        else if (c < 0x800) { o[k++] = (char)(0xC0 | (c >> 6)); o[k++] = (char)(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { o[k++] = (char)(0xE0 | (c >> 12)); o[k++] = (char)(0x80 | ((c >> 6) & 0x3F)); o[k++] = (char)(0x80 | (c & 0x3F)); }
        else { o[k++] = (char)(0xF0 | (c >> 18)); o[k++] = (char)(0x80 | ((c >> 12) & 0x3F)); o[k++] = (char)(0x80 | ((c >> 6) & 0x3F)); o[k++] = (char)(0x80 | (c & 0x3F)); }
    }
    o[k] = 0;
    if (out_len) *out_len = k;
    return o;
}

/* ---------- Будівник рядка ---------- */
void sb_init(SB *b) { b->s = NULL; b->len = 0; b->cap = 0; b->over = false; }

/* Запобіжник (Фаза E6): join/replace/repeat/toJson можуть з малого входу
 * за один виклик зробити гігантський рядок. Буфер не росте понад ліміт
 * пам'яті VM (понад 2x - збирати посеред вбудованої функції не можна) і
 * понад 2^29 символів (переповнення int32); тоді дописування ігнорується,
 * а VM одразу після інструкції зупиняє скрипт помилкою. */
#define SB_MAX_CHARS (1 << 29)
static bool sb_grow(SB *b, int32_t need)
{
    if (b->over) return false;
    if (need <= b->cap - b->len) return true;
    if (need > SB_MAX_CHARS - b->len) {
        b->over = true;
        if (nx_heap) nx_heap->bomb = NX_BOMB_LONG;
        return false;
    }
    int32_t nc = b->cap ? b->cap : 16;
    while (nc < b->len + need) nc = nc > SB_MAX_CHARS / 2 ? SB_MAX_CHARS : nc * 2;
    if (nx_heap && nx_heap->mem_limit) {
        size_t lim = nx_heap->mem_limit * 2, used = nx_heap->bytes;
        if ((size_t)nc * 2 > (used < lim ? lim - used : 0)) {
            b->over = true;
            nx_heap->bomb = NX_BOMB_MEM;
            return false;
        }
    }
    b->s = nx_realloc(b->s, (size_t)nc * 2);
    b->cap = nc;
    return true;
}

void sb_putc(SB *b, uint16_t c) { if (sb_grow(b, 1)) b->s[b->len++] = c; }

void sb_puts16(SB *b, const uint16_t *s, int32_t n)
{
    if (n <= 0 || !sb_grow(b, n)) return;
    memcpy(b->s + b->len, s, (size_t)n * 2);
    b->len += n;
}

void sb_putstr(SB *b, const Str *s) { sb_puts16(b, s->s, s->len); }

void sb_putc8(SB *b, const char *s)
{
    Str *t = str_c(s);
    sb_putstr(b, t);
}

Str *sb_done(SB *b)
{
    Str *s = str_from_utf16(b->s, b->len);
    free(b->s);
    sb_init(b);
    return s;
}

/* ---------- Масиви ---------- */
Arr *arr_new(int32_t cap)
{
    Arr *a = gc_new(GT_ARR, sizeof(Arr));
    a->len = 0;
    a->cap = cap > 0 ? cap : 4;
    a->items = nx_alloc((size_t)a->cap * sizeof(Val));
    gc_account(a, (long long)a->cap * (long long)sizeof(Val));
    return a;
}

void arr_push(Arr *a, Val v)
{
    if (a->len == a->cap) {
        gc_account(a, (long long)a->cap * (long long)sizeof(Val));
        a->cap *= 2;
        a->items = nx_realloc(a->items, (size_t)a->cap * sizeof(Val));
    }
    gc_barrier(a, v);
    a->items[a->len++] = v;
}

/* ---------- Словник ---------- */
/* Рівність ключів - object.Equals: double з double (NaN == NaN), int з int,
 * рядки за вмістом, bool за значенням; double і int - РІЗНІ ключі; решта
 * (масиви, мапи, функції) - за посиланням. */
static bool key_eq(Val a, Val b)
{
    if (a == b) return true;
    if (IS_DOUBLE(a) && IS_DOUBLE(b)) return as_double_raw(a) == as_double_raw(b);
    if (IS_STR(a) && IS_STR(b)) return str_eq(AS_STR(a), AS_STR(b));
    return false;
}

static uint32_t key_hash(Val k)
{
    if (IS_STR(k)) return str_hash(AS_STR(k));
    if (IS_DOUBLE(k)) {
        double d = as_double_raw(k);
        if (d == 0) d = 0; /* -0.0 і 0.0 рівні - однаковий хеш */
        Val b = num(d);
        return (uint32_t)(b ^ (b >> 32)) * 2654435761u;
    }
    return (uint32_t)(k ^ (k >> 29) ^ (k >> 47)) * 2654435761u;
}

Dict *dict_new(void)
{
    Dict *d = gc_new(GT_DICT, sizeof(Dict));
    memset(d, 0, sizeof *d);
    d->free_list = -1;
    return d;
}

static int32_t dict_find(Dict *d, Val key, uint32_t h)
{
    if (!d->cap) return -1;
    for (int32_t i = d->buckets[h % (uint32_t)d->cap] - 1; i >= 0; i = d->ents[i].next)
        if (d->ents[i].hash == h && key_eq(d->ents[i].key, key)) return i;
    return -1;
}

static void dict_resize(Dict *d, int32_t ncap)
{
    gc_account(d, (long long)(ncap - d->cap) * (long long)(sizeof(DEnt) + sizeof(int32_t)));
    d->ents = nx_realloc(d->ents, (size_t)ncap * sizeof(DEnt));
    free(d->buckets);
    d->buckets = nx_alloc((size_t)ncap * sizeof(int32_t));
    memset(d->buckets, 0, (size_t)ncap * sizeof(int32_t));
    d->cap = ncap;
    for (int32_t i = 0; i < d->count; i++) {
        if (!dict_live(d, i)) continue;
        uint32_t b = d->ents[i].hash % (uint32_t)ncap;
        d->ents[i].next = d->buckets[b] - 1;
        d->buckets[b] = i + 1;
    }
}

/* Значення за ASCII-ключем без створення рядка (ключ типу "__type"): хеш
 * той самий, що в str_hash. Без кешованих рядків-ключів - нема й спільного
 * між потоками стану (H3.2). */
bool dict_get_c(Dict *d, const char *ascii, Val *out)
{
    uint32_t h = 2166136261u;
    for (const char *p = ascii; *p; p++) { h ^= (unsigned char)*p; h *= 16777619u; }
    if (!h) h = 1;
    if (!d->cap) return false;
    for (int32_t i = d->buckets[h % (uint32_t)d->cap] - 1; i >= 0; i = d->ents[i].next)
        if (d->ents[i].hash == h && IS_STR(d->ents[i].key) && str_eq_c(AS_STR(d->ents[i].key), ascii)) {
            *out = d->ents[i].val;
            return true;
        }
    return false;
}

bool dict_get(Dict *d, Val key, Val *out)
{
    int32_t i = dict_find(d, key, key_hash(key));
    if (i < 0) return false;
    *out = d->ents[i].val;
    return true;
}

void dict_set(Dict *d, Val key, Val val)
{
    uint32_t h = key_hash(key);
    int32_t i = dict_find(d, key, h);
    gc_barrier(d, key);
    gc_barrier(d, val);
    if (i >= 0) { d->ents[i].val = val; return; }
    int32_t idx;
    if (d->free_count > 0) {
        idx = d->free_list;
        d->free_list = -3 - d->ents[idx].next;
        d->free_count--;
    } else {
        if (d->count == d->cap) {
            /* рехеш вільних записів не змінює їх місця - лише кошики */
            int32_t nc = d->cap ? d->cap * 2 : 4;
            /* free_list зберігається в next вільних записів - dict_resize
             * переписує next лише живих, тож вільні не зачіпає */
            dict_resize(d, nc);
        }
        idx = d->count++;
    }
    uint32_t b = h % (uint32_t)d->cap;
    d->ents[idx].key = key;
    d->ents[idx].val = val;
    d->ents[idx].hash = h;
    d->ents[idx].next = d->buckets[b] - 1;
    d->buckets[b] = idx + 1;
}

bool dict_remove(Dict *d, Val key)
{
    if (!d->cap) return false;
    uint32_t h = key_hash(key);
    uint32_t b = h % (uint32_t)d->cap;
    int32_t prev = -1;
    for (int32_t i = d->buckets[b] - 1; i >= 0; prev = i, i = d->ents[i].next) {
        if (d->ents[i].hash == h && key_eq(d->ents[i].key, key)) {
            if (prev < 0) d->buckets[b] = d->ents[i].next + 1;
            else d->ents[prev].next = d->ents[i].next;
            d->ents[i].key = V_NULL;
            d->ents[i].val = V_NULL;
            d->ents[i].next = -3 - d->free_list;   /* <= -2: вільний */
            d->free_list = i;
            d->free_count++;
            return true;
        }
    }
    return false;
}

int32_t dict_size(const Dict *d) { return d->count - d->free_count; }

/* ---------- Форматування чисел: double.ToString() у .NET Core 3+ ----------
 * Найкоротший запис, що читається назад у те саме число; експонента -
 * якщо порядок >= 17 або < -4: "1E+17", "1.5E-05" (мінімум дві цифри). */
static char locale_point(void)
{
    const char *p = localeconv()->decimal_point;
    return p && *p ? *p : '.';
}

static void shortest_digits(double d, char *digits, int *ndig, int *exp10)
{
    char buf[64];
    char pt = locale_point();
    for (int prec = 0; prec <= 16; prec++) {
        snprintf(buf, sizeof buf, "%.*e", prec, d);
        char tmp[64];
        strcpy(tmp, buf);
        if (strtod(tmp, NULL) == d) break;
    }
    /* buf: d[.ddd]e±XX */
    int k = 0;
    const char *p = buf;
    while (*p && *p != 'e') {
        if (*p >= '0' && *p <= '9') digits[k++] = *p;
        else if (*p != pt && *p != '.') { /* знак уже знятий */ }
        p++;
    }
    while (k > 1 && digits[k - 1] == '0') k--;
    digits[k] = 0;
    *ndig = k;
    *exp10 = atoi(p + 1);
}

void sb_double(SB *b, double d)
{
    if (d != d) { sb_putc8(b, "NaN"); return; }
    if (isinf(d)) { sb_putc8(b, d > 0 ? "Infinity" : "-Infinity"); return; }
    char out[400];
    int k = 0;
    if (d == 0) {
        if (signbit(d)) out[k++] = '-';
        out[k++] = '0';
        out[k] = 0;
        sb_putc8(b, out);
        return;
    }
    if (d < 0) { out[k++] = '-'; d = -d; }
    char digits[32];
    int nd, e;
    shortest_digits(d, digits, &nd, &e);
    if (e >= 17 || e < -4) {
        out[k++] = digits[0];
        if (nd > 1) {
            out[k++] = '.';
            for (int i = 1; i < nd; i++) out[k++] = digits[i];
        }
        k += snprintf(out + k, sizeof out - (size_t)k, "E%c%02d", e < 0 ? '-' : '+', e < 0 ? -e : e);
    } else if (e >= 0) {
        for (int i = 0; i <= e; i++) out[k++] = i < nd ? digits[i] : '0';
        if (nd > e + 1) {
            out[k++] = '.';
            for (int i = e + 1; i < nd; i++) out[k++] = digits[i];
        }
        out[k] = 0;
    } else {
        out[k++] = '0';
        out[k++] = '.';
        for (int i = 0; i < -e - 1; i++) out[k++] = '0';
        for (int i = 0; i < nd; i++) out[k++] = digits[i];
        out[k] = 0;
    }
    sb_putc8(b, out);
}

Str *fmt_double(double d)
{
    SB b;
    sb_init(&b);
    sb_double(&b, d);
    return sb_done(&b);
}

/* ---------- Текстові подання ---------- */
static const char *NET_LIST = "System.Collections.Generic.List`1[System.Object]";
static const char *NET_DICT = "System.Collections.Generic.Dictionary`2[System.String,System.Object]";

const char *net_type_name(Val v)
{
    if (IS_DOUBLE(v)) return "System.Double";
    if (IS_INT(v)) return "System.Int32";
    if (IS_BOOL(v)) return "System.Boolean";
    if (IS_STR(v)) return "System.String";
    if (IS_ARR(v)) return NET_LIST;
    if (IS_MAP(v)) return "NyxilumLang.Runtime.NxMap";
    if (IS_DICT(v)) return NET_DICT;
    if (IS_FUNC(v)) return "NyxilumLang.Runtime.NxFunctionRef";
    if (as_coro(v)) return "NyxilumLang.VM.NxCoroutine";
    if (IS_OPAQUE(v))
        return ((Opaque *)PTR(v))->kind == OPQ_VM ? "NyxilumLang.VM.VirtualMachine"
             : "System.Collections.Generic.Dictionary`2[System.String,System.Func`2[System.Object[],System.Object]]";
    return "null";
}

static void sb_func_name(SB *b, Func *f)
{
    sb_putc8(b, "<function ");
    if (f->native) sb_putstr(b, f->native);
    else if (f->name) sb_putstr(b, f->name);
    else sb_putc8(b, "lambda");
    sb_putc(b, '>');
}

/* object.ToString(): рядок - сам, число - як .NET, bool - True/False,
 * колекції - ім'я типу .NET. null -> NULL (викликач вирішує, що з ним). */
static void sb_net_to_string(SB *b, Val v)
{
    if (IS_STR(v)) sb_putstr(b, AS_STR(v));
    else if (IS_DOUBLE(v)) sb_double(b, as_double_raw(v));
    else if (IS_INT(v)) { char t[16]; snprintf(t, sizeof t, "%d", (int)as_int_raw(v)); sb_putc8(b, t); }
    else if (IS_BOOL(v)) sb_putc8(b, v == V_TRUE ? "True" : "False");
    else if (IS_FUNC(v)) sb_func_name(b, AS_FUNC(v));
    else if (as_coro(v)) sb_putc8(b, "<coroutine>");   /* NxCoroutine.ToString() */
    else sb_putc8(b, net_type_name(v));
}

Str *net_to_string(Val v)
{
    if (IS_NULL(v) || v == V_UNSET) return NULL;
    if (IS_STR(v)) return AS_STR(v);
    SB b;
    sb_init(&b);
    sb_net_to_string(&b, v);
    return sb_done(&b);
}

/* Глибина вкладеності друку (Фаза E6): масив, що містить сам себе, інакше
 * переповнив би стек C. Одна VM - один потік, тож статичний лічильник. */
static NX_TLS int fmt_depth;

void sb_format_value(SB *b, Val v)
{
    if (IS_NULL(v)) { sb_putc8(b, "null"); return; }
    if ((IS_ARR(v) || IS_MAP(v)) && (fmt_depth >= NX_MAX_DEPTH || b->over)) {
        if (fmt_depth >= NX_MAX_DEPTH && nx_heap && !nx_heap->bomb) nx_heap->bomb = NX_BOMB_DEEP;
        return;
    }
    if (IS_ARR(v)) {
        Arr *a = AS_ARR(v);
        fmt_depth++;
        sb_putc(b, '[');
        for (int32_t i = 0; i < a->len && !b->over && !(nx_heap && nx_heap->bomb); i++) {
            if (i) sb_putc8(b, ", ");
            sb_format_value(b, a->items[i]);
        }
        sb_putc(b, ']');
        fmt_depth--;
        return;
    }
    if (IS_MAP(v)) {
        Dict *d = AS_DICT(v);
        bool first = true;
        fmt_depth++;
        sb_putc(b, '{');
        for (int32_t i = 0; i < d->count && !b->over && !(nx_heap && nx_heap->bomb); i++) {
            if (!dict_live(d, i)) continue;
            if (!first) sb_putc8(b, ", ");
            first = false;
            sb_format_value(b, d->ents[i].key);
            sb_putc8(b, ": ");
            sb_format_value(b, d->ents[i].val);
        }
        sb_putc(b, '}');
        fmt_depth--;
        return;
    }
    if (IS_DICT(v)) {
        Val t;
        if (dict_get_c(AS_DICT(v), "__type", &t)) {
            sb_putc8(b, "<struct ");
            if (!IS_NULL(t)) sb_net_to_string(b, t);
            sb_putc(b, '>');
            return;
        }
    }
    sb_net_to_string(b, v);
}

Str *format_value(Val v)
{
    if (IS_STR(v)) return AS_STR(v);
    SB b;
    sb_init(&b);
    sb_format_value(&b, v);
    return sb_done(&b);
}

/* ValuesEqual: null лише з null; числа (double/int) - за значенням;
 * інакше object.Equals (рядки за вмістом, решта за посиланням). */
bool values_equal(Val a, Val b)
{
    if (IS_NULL(a) || IS_NULL(b)) return IS_NULL(a) && IS_NULL(b);
    if (IS_NUMBER(a) && IS_NUMBER(b)) {
        double x = IS_INT(a) ? as_int_raw(a) : as_double_raw(a);
        double y = IS_INT(b) ? as_int_raw(b) : as_double_raw(b);
        return x == y;
    }
    if (IS_STR(a) && IS_STR(b)) return str_eq(AS_STR(a), AS_STR(b));
    return a == b;
}

/* ---------- double.Parse(s, InvariantCulture) ----------
 * NumberStyles.Float | AllowThousands: пробіли з країв, знак, цифри з
 * комами-розділювачами тисяч, крапка, експонента; Infinity/NaN без
 * урахування регістру. */
static bool is_ws16(uint16_t c)
{
    return c == ' ' || (c >= 9 && c <= 13);
}

static bool ieq_ascii(const uint16_t *s, int32_t n, const char *w)
{
    int32_t m = (int32_t)strlen(w);
    if (n != m) return false;
    for (int32_t i = 0; i < n; i++) {
        uint16_t c = s[i];
        if (c >= 'A' && c <= 'Z') c = (uint16_t)(c + 32);
        if (c != (uint16_t)w[i]) return false;
    }
    return true;
}

bool parse_net_double(const Str *str, double *out)
{
    int32_t i = 0, n = str->len;
    const uint16_t *s = str->s;
    while (i < n && is_ws16(s[i])) i++;
    while (n > i && (is_ws16(s[n - 1]) || s[n - 1] == 0)) n--;
    if (i >= n) return false;
    bool neg = false;
    if (s[i] == '+' || s[i] == '-') { neg = s[i] == '-'; i++; }
    if (ieq_ascii(s + i, n - i, "infinity") || (n - i == 1 && s[i] == 0x221E)) { *out = neg ? -INFINITY : INFINITY; return true; }
    if (ieq_ascii(s + i, n - i, "nan")) { *out = NAN; return true; }
    char buf[512];
    int k = 0;
    if (neg) buf[k++] = '-';
    int digits = 0;
    char pt = locale_point();
    while (i < n && ((s[i] >= '0' && s[i] <= '9') || (s[i] == ',' && digits > 0))) {
        if (s[i] != ',') { if (k < 500) buf[k++] = (char)s[i]; digits++; }
        i++;
    }
    if (i < n && s[i] == '.') {
        if (k < 500) buf[k++] = pt;
        i++;
        while (i < n && s[i] >= '0' && s[i] <= '9') { if (k < 500) buf[k++] = (char)s[i]; digits++; i++; }
    }
    if (!digits) return false;
    if (i < n && (s[i] == 'e' || s[i] == 'E')) {
        int j = i + 1;
        char eb[16];
        int ek = 0;
        eb[ek++] = 'e';
        if (j < n && (s[j] == '+' || s[j] == '-')) eb[ek++] = (char)s[j++];
        int ed = 0;
        while (j < n && s[j] >= '0' && s[j] <= '9') { if (ek < 12) eb[ek++] = (char)s[j]; ed++; j++; }
        if (ed) { memcpy(buf + k, eb, (size_t)ek); k += ek; i = j; }
    }
    if (i != n) return false;
    buf[k] = 0;
    *out = strtod(buf, NULL);
    return true;
}
