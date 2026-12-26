/* Інтерпретатор nyxvm - побайтовий двійник VirtualMachine.cs.
 * Помилки - кодом повернення (false + vm->err_msg), без longjmp:
 * вкладені виклики з вбудованих функцій (sort, mapArr...) просто
 * передають false нагору. */
#include "nx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>

enum {
    OP_LOAD_CONST, OP_LOAD_VAR, OP_STORE_VAR,
    OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD,
    OP_EQ, OP_NEQ, OP_LT, OP_LTE, OP_GT, OP_GTE,
    OP_AND, OP_OR, OP_NOT,
    OP_BIT_AND, OP_BIT_OR, OP_BIT_XOR, OP_SHL, OP_SHR, OP_BIT_NOT,
    OP_JUMP, OP_JUMP_IF_FALSE, OP_CALL, OP_RETURN,
    OP_PRINT,
    OP_READ_LINE, OP_READ_INT, OP_READ_DOUBLE,
    OP_READ_FILE, OP_WRITE_FILE, OP_APPEND_FILE, OP_FILE_EXISTS,
    OP_SQRT, OP_ABS, OP_POW, OP_SIN, OP_COS, OP_TAN,
    OP_ROUND, OP_FLOOR, OP_CEIL, OP_MAX, OP_MIN,
    OP_TO_STRING, OP_TO_INT, OP_TO_DOUBLE, OP_LEN,
    OP_ARRAY_NEW, OP_ARRAY_GET, OP_ARRAY_SET,
    OP_STRUCT_NEW, OP_STRUCT_GET, OP_STRUCT_SET,
    OP_CALL_NATIVE, OP_CALL_METHOD,
    OP_TRY_BEGIN, OP_TRY_END, OP_THROW,
    OP_MAKE_CLOSURE, OP_CALL_VALUE,
    OP_GET_GLOBAL, OP_SET_GLOBAL,
    OP_POP,
    OP_HALT,
    OP_STATE_SKIP   /* Фаза E7: "var state" вже має значення - за ініціалізатор */
};

#define MAX_CALL_DEPTH 10000

/* ---------- Помилки ---------- */
bool vm_fail(NyxVM *vm, const char *fmt, ...)
{
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    free(vm->err_msg);
    vm->err_msg = nx_alloc(strlen(buf) + 1);
    strcpy(vm->err_msg, buf);
    vm->err_is_throw = false;
    return false;
}

static bool vm_fail_str(NyxVM *vm, const char *prefix, const Str *s, const char *suffix)
{
    char *u = str_to_utf8(s, NULL);
    vm_fail(vm, "%s%s%s", prefix, u, suffix);
    free(u);
    return false;
}

bool vm_fail_cast(NyxVM *vm, Val v, const char *target)
{
    if (IS_NULL(v) || v == V_UNSET) return vm_fail(vm, "Object reference not set to an instance of an object.");
    return vm_fail(vm, "Unable to cast object of type '%s' to type '%s'.", net_type_name(v), target);
}

/* ---------- Перетворення (Convert.* у .NET) ---------- */
bool to_double(NyxVM *vm, Val v, double *out)
{
    if (IS_DOUBLE(v)) { *out = as_double_raw(v); return true; }
    if (IS_INT(v)) { *out = as_int_raw(v); return true; }
    if (IS_BOOL(v)) { *out = v == V_TRUE ? 1.0 : 0.0; return true; }
    if (IS_NULL(v)) { *out = 0; return true; }
    if (IS_STR(v)) {
        if (parse_net_double(AS_STR(v), out)) return true;
        return vm_fail_str(vm, "The input string '", AS_STR(v), "' was not in a correct format.");
    }
    return vm_fail_cast(vm, v, "System.IConvertible");
}

static bool ws_or_nul(uint16_t c) { return c == 0 || c == ' ' || (c >= 9 && c <= 13) || c == 0x85 || c == 0xA0; }

bool to_bool(NyxVM *vm, Val v, bool *out)
{
    if (IS_BOOL(v)) { *out = v == V_TRUE; return true; }
    if (IS_DOUBLE(v)) { *out = as_double_raw(v) != 0 || isnan(as_double_raw(v)); return true; }
    if (IS_INT(v)) { *out = as_int_raw(v) != 0; return true; }
    if (IS_NULL(v)) { *out = false; return true; }
    if (IS_STR(v)) {
        Str *s = AS_STR(v);
        int32_t a = 0, b = s->len;
        while (a < b && ws_or_nul(s->s[a])) a++;
        while (b > a && ws_or_nul(s->s[b - 1])) b--;
        static const char *W[2] = { "false", "true" };
        for (int w = 0; w < 2; w++) {
            int32_t n = (int32_t)strlen(W[w]);
            if (b - a != n) continue;
            int32_t i;
            for (i = 0; i < n; i++) {
                uint16_t c = s->s[a + i];
                if (c >= 'A' && c <= 'Z') c = (uint16_t)(c + 32);
                if (c != (uint16_t)W[w][i]) break;
            }
            if (i == n) { *out = w == 1; return true; }
        }
        return vm_fail_str(vm, "String '", s, "' was not recognized as a valid Boolean.");
    }
    return vm_fail_cast(vm, v, "System.IConvertible");
}

int32_t sat_int(double d)
{
    if (d != d) return 0;
    if (d >= 2147483647.0) return 2147483647;
    if (d <= -2147483648.0) return (int32_t)-2147483647 - 1;
    return (int32_t)d;
}

/* Бітові операції: число -> int32 загортанням за модулем 2^32 (як ToInt32 у JS), а не насиченням:
   0x96000000 (2516582400) >> 24 & 255 = 150. NaN/нескінченність -> 0. Для чисел у межах int32 - те саме,
   що sat_int. C#-еталон насичував ((int)double), розбіжність свідома (decisions.txt 13.12.2026). */
int32_t wrap_i32(double d)
{
    if (!isfinite(d)) return 0;
    if (d > -2147483649.0 && d < 2147483648.0) return (int32_t)d;
    double m = fmod(trunc(d), 4294967296.0);
    if (m < 0) m += 4294967296.0;
    return (int32_t)(uint32_t)m;
}

/* toInt: відкинути дробову частину, межа - int64 (а не int32, як було). NaN -> 0. */
double to_int_d(double d)
{
    if (d != d) return 0;
    if (d >= 9223372036854775807.0) return 9223372036854775807.0;
    if (d <= -9223372036854775808.0) return -9223372036854775808.0;
    return trunc(d) + 0.0;   /* -0 -> +0, як float64(int64(d)) у nyxvm-nx */
}

/* у межах int32 - ціле значення (intv), поза ними - число */
Val to_int_val(double d)
{
    double t = to_int_d(d);
    if (t >= -2147483648.0 && t <= 2147483647.0) return intv((int32_t)t);
    return num(t);
}

bool trunc_to_int(NyxVM *vm, Val v, int32_t *out)
{
    double d;
    if (!to_double(vm, v, &d)) return false;
    *out = sat_int(d);
    return true;
}

/* NxGc.RecordAllocation: ліміт перевіряється раз на 256 виділень. */
bool record_alloc(NyxVM *vm)
{
    vm->allocated++;
    if (++vm->since_check < 256) return true;
    vm->since_check = 0;
    if (vm->alloc_limit > 0 && vm->allocated > vm->alloc_limit)
        return vm_fail(vm, "GC ліміт перевищено: виділено %lld об'єктів, ліміт %lld", vm->allocated, vm->alloc_limit);
    return true;
}

/* ---------- Стек, кадри ---------- */
/* sp вгору до to (після виклику/корутини): якщо код зняв більше, ніж поклав (зіпсований чи зловмисний
   .nxb), слоти між ними - null, не старі значення (їхні об'єкти збирач міг звільнити). Аудит 13.12;
   так само spRestore у nyxvm-nx/vm.nx */
static void sp_restore(NyxVM *vm, int to)
{
    while (vm->sp < to) vm->stack[vm->sp++] = V_NULL;
    vm->sp = to;
}

static void push(NyxVM *vm, Val v)
{
    if (vm->sp == vm->stack_cap) {
        vm->stack_cap *= 2;
        vm->stack = nx_realloc(vm->stack, (size_t)vm->stack_cap * sizeof(Val));
    }
    vm->stack[vm->sp++] = v;
}

#define POP(dst) do { if (vm->sp == 0) return vm_fail(vm, "Stack empty"); (dst) = vm->stack[--vm->sp]; } while (0)

/* Пул масивів слотів: після RETURN кадр ніхто не тримає (замикання
 * копіюють значення). Пул у кожної VM свій і обмежений: великі масиви
 * (рідкісні функції з сотнями змінних) не тримаються, а звільняються. */
#define SLOT_POOL_MAX 4096
#define SLOT_POOL_BIG 1024

static Frame frame_new(NyxVM *vm)
{
    Frame f;
    if (vm->slot_pool_n > 0) {
        vm->slot_pool_n--;
        f.slots = vm->slot_pool[vm->slot_pool_n];
        f.cap = vm->slot_pool_cap[vm->slot_pool_n];
    } else {
        f.cap = 8;
        f.slots = nx_alloc((size_t)f.cap * sizeof(Val));
        for (int32_t i = 0; i < f.cap; i++) f.slots[i] = V_UNSET;
        vm->frame_bytes += (size_t)f.cap * sizeof(Val);
    }
    f.used = 0;
    return f;
}

static void frame_free(NyxVM *vm, Frame *f)
{
    if (f->cap > SLOT_POOL_BIG || vm->slot_pool_n >= SLOT_POOL_MAX) {
        vm->frame_bytes -= (size_t)f->cap * sizeof(Val);
        free(f->slots);
        f->slots = NULL;
        return;
    }
    for (int32_t i = 0; i < f->used; i++) f->slots[i] = V_UNSET;
    if (vm->slot_pool_n == vm->slot_pool_max) {
        vm->slot_pool_max = vm->slot_pool_max ? vm->slot_pool_max * 2 : 64;
        vm->slot_pool = nx_realloc(vm->slot_pool, (size_t)vm->slot_pool_max * sizeof(Val *));
        vm->slot_pool_cap = nx_realloc(vm->slot_pool_cap, (size_t)vm->slot_pool_max * sizeof(int32_t));
    }
    vm->slot_pool[vm->slot_pool_n] = f->slots;
    vm->slot_pool_cap[vm->slot_pool_n] = f->cap;
    vm->slot_pool_n++;
    f->slots = NULL;
}

/* Слотів локальних змінних у кадрі - не більше 65536: компілятор нумерує
 * їх з нуля в межах функції, більший номер - зіпсований .nxb, і без межі
 * один STORE_VAR просив би гігабайти (знайдено фазингом, SELFHOST_ROADMAP Q3). */
#define NX_MAX_SLOT (1 << 16)

static int32_t frame_grow_to(const Frame *f, int32_t idx)
{
    return f->cap * 2 > idx + 1 ? f->cap * 2 : idx + 1;
}

static void frame_set(NyxVM *vm, Frame *f, int32_t idx, Val v)
{
    if (idx < 0 || idx >= NX_MAX_SLOT) return;
    if (idx >= f->cap) {
        int32_t old = f->cap, nc = frame_grow_to(f, idx);
        f->slots = nx_realloc(f->slots, (size_t)nc * sizeof(Val));
        vm->frame_bytes += (size_t)(nc - old) * sizeof(Val);
        for (int32_t i = old; i < nc; i++) f->slots[i] = V_UNSET;
        f->cap = nc;
    }
    f->slots[idx] = v;
    if (idx >= f->used) f->used = idx + 1;
}

static void mem_limit_fail(NyxVM *vm);

/* Перед записом у слот idx поточного кадру: зіпсований номер - помилка;
 * ріст кадру рахується в ліміт пам'яті пісочниці (слоти не в купі збирача,
 * а 10000 вкладених викликів з великими кадрами - це гігабайти). */
static bool slot_ok(NyxVM *vm, int32_t idx)
{
    if (idx >= NX_MAX_SLOT) return vm_fail(vm, "файл .nxb зіпсований: слот змінної %d", idx);
    if (idx < vm->cur.cap) return true;
    size_t grow = (size_t)(frame_grow_to(&vm->cur, idx) - vm->cur.cap) * sizeof(Val);
    if (vm->heap.mem_limit && vm->frame_bytes + grow > vm->heap.mem_limit) {
        mem_limit_fail(vm);
        return false;
    }
    return true;
}

static bool frame_get(const Frame *f, int32_t idx, Val *out)
{
    if (idx < 0 || idx >= f->cap || f->slots[idx] == V_UNSET) return false;
    *out = f->slots[idx];
    return true;
}

static bool push_call(NyxVM *vm, int32_t addr)
{
    if (vm->ncalls >= MAX_CALL_DEPTH)
        return vm_fail(vm, "Перевищено максимальну глибину викликів (%d) — схоже на нескінченну рекурсію без умови виходу.", MAX_CALL_DEPTH);
    if (vm->ncalls == vm->calls_cap) {
        vm->calls_cap = vm->calls_cap ? vm->calls_cap * 2 : 64;
        vm->calls = nx_realloc(vm->calls, (size_t)vm->calls_cap * sizeof(CallRec));
    }
    vm->calls[vm->ncalls].ret_ip = vm->ip;
    vm->calls[vm->ncalls].frame = vm->cur;
    vm->ncalls++;
    vm->cur = frame_new(vm);
    vm->ip = addr;
    if (vm->prof) nx_prof_enter(vm, addr);
    return true;
}

/* Чи стільки аргументів, скільки параметрів у функції за адресою addr. Тіло починається з STORE_VAR на кожен
 * параметр (і лише на них: стек кадру спершу порожній), тож кількість видно з самого коду. value - виклик функції-значення:
 * функція без параметрів може не брати того, що їй дають (after(lp, 5, func() { ... }) при fn(id)), тоді *argc = 0.
 * Метод рахує і self. */
static bool args_ok(NyxVM *vm, int32_t addr, int32_t *pargc, bool value)
{
    int32_t n = 0, argc = *pargc;
    for (int32_t p = addr; p >= 0 && p < vm->code_len - 4 && vm->code[p] == OP_STORE_VAR; p += 5) n++;
    if (value && n == 0) *pargc = 0;
    if (n == *pargc) return true;
    Str *name = NULL;
    for (int32_t i = 0; i < vm->nfuncs && !name; i++)
        if (vm->funcs[i].addr == addr) name = vm->funcs[i].name;
    SB b;
    sb_init(&b);
    if (name) {
        int32_t self = 0;
        for (int32_t i = 0; i < name->len; i++) if (name->s[i] == '.') self = 1;
        sb_putc8(&b, self ? "Метод '" : "Функція '");
        sb_putstr(&b, name);
        sb_putc8(&b, "'");
        n -= self;
        argc -= self;
    } else sb_putc8(&b, "Лямбда");
    char t[80];
    snprintf(t, sizeof t, " чекає %d арг., а передано %d", n, argc);
    sb_putc8(&b, t);
    return vm_fail_str(vm, "", sb_done(&b), "");
}

static void apply_captured(NyxVM *vm, Func *f)
{
    for (int32_t i = 0; i < f->ncap; i++) frame_set(vm, &vm->cur, f->cap_slots[i], f->cap_vals[i]);
}

/* ---------- Рядки джерела, traceback ---------- */
static int line_at(NyxVM *vm, int32_t ip)
{
    for (int32_t i = vm->nlines - 1; i >= 0; i--)
        if (vm->lines[i].off <= ip) return vm->lines[i].line;
    return -1;
}

/* Фаза E9: "vec.nx: " для коду з імпортованого модуля, нічого - для
 * вхідного файлу (як FilePrefix у C#-VM) */
static int32_t file_at(NyxVM *vm, int32_t ip)
{
    for (int32_t i = vm->nfilemap - 1; i >= 0; i--)
        if (vm->filemap[i].off <= ip) return vm->filemap[i].line;
    return 0;
}

static void put_file(NyxVM *vm, SB *b, int32_t ip)
{
    int32_t f = file_at(vm, ip);
    if (f > 0 && f < vm->nfiles) { sb_putstr(b, vm->files[f]); sb_putc8(b, ": "); }
}

/* "[файл: ]рядок N: " - префікс тексту помилки */
static void put_where(NyxVM *vm, SB *b, int32_t ip)
{
    int line = line_at(vm, ip);
    if (line <= 0) return;
    char t[48];
    put_file(vm, b, ip);
    snprintf(t, sizeof t, "рядок %d: ", line);
    sb_putc8(b, t);
}

static Str *function_name_at(NyxVM *vm, int32_t ip)
{
    /* перша інструкція (JUMP) перестрибує тіла всіх функцій: усе після її цілі - основний код */
    if (vm->code_len >= 5 && vm->code[0] == 23) {
        int32_t to;
        memcpy(&to, vm->code + 1, 4);
        if (ip >= to) return NULL;
    }
    Str *best = NULL;
    int32_t best_addr = -1;
    for (int32_t i = 0; i < vm->nfuncs; i++)
        if (vm->funcs[i].addr <= ip && vm->funcs[i].addr > best_addr) {
            best_addr = vm->funcs[i].addr;
            best = vm->funcs[i].name;
        }
    return best;
}

Str *nx_function_name_at(NyxVM *vm, int32_t ip) { return function_name_at(vm, ip); }
int nx_line_at(NyxVM *vm, int32_t ip) { return line_at(vm, ip); }

typedef struct TbFrame { Str *name; int line; int32_t ip, file; } TbFrame;

static bool tb_eq(TbFrame a, TbFrame b)
{
    if (a.line != b.line || a.file != b.file) return false;
    if (!a.name || !b.name) return a.name == b.name;
    return str_eq(a.name, b.name);
}

static void build_traceback(NyxVM *vm, SB *b)
{
    if (vm->ncalls == 0) return;
    TbFrame *fr = nx_alloc((size_t)(vm->ncalls + 1) * sizeof(TbFrame));
    int n = 0;
    TbFrame t = { function_name_at(vm, vm->ip), line_at(vm, vm->ip), vm->ip, file_at(vm, vm->ip) };
    if (t.line > 0) fr[n++] = t;
    for (int32_t i = vm->ncalls - 1; i >= 0; i--) {   /* Stack: від верхнього */
        int32_t ret = vm->calls[i].ret_ip;
        TbFrame u = { function_name_at(vm, ret), line_at(vm, ret), ret, file_at(vm, ret) };
        if (u.line <= 0) continue;
        if (n > 0 && tb_eq(fr[n - 1], u)) continue;
        fr[n++] = u;
    }
    /* дедублікація суміжних (перший кадр теж) */
    if (n > 1) {
        sb_putc8(b, "Traceback (найглибший виклик — останній):\n");
        for (int i = n - 1; i >= 0; i--) {
            char tmp[64];
            sb_putc8(b, "  ");
            put_file(vm, b, fr[i].ip);
            snprintf(tmp, sizeof tmp, "рядок %d, у ", fr[i].line);
            sb_putc8(b, tmp);
            if (fr[i].name) {
                sb_putstr(b, fr[i].name);
                sb_putc8(b, "()\n");
            } else sb_putc8(b, "<основний код>\n");
        }
    }
    free(fr);
}

/* ---------- try/catch ---------- */
static void unwind_to_handler(NyxVM *vm, Val err)
{
    Handler h = vm->handlers[--vm->nhandlers];
    if (h.stack_depth < 0) h.stack_depth = 0;   /* лише зі зловмисного .nxb (try нижче бази корутини) */
    if (vm->sp > h.stack_depth) vm->sp = h.stack_depth;
    while (vm->ncalls > h.call_depth) {
        frame_free(vm, &vm->cur);
        vm->cur = vm->calls[--vm->ncalls].frame;
    }
    frame_set(vm, &vm->cur, h.var_slot, IS_NULL(err) ? strv(str_new(0)) : err);
    vm->ip = h.catch_addr;
}

/* Значення помилки для catch: кинуте значення як є, або
 * "рядок N: " + текст внутрішньої помилки. */
static Val error_value(NyxVM *vm)
{
    if (vm->err_is_throw) return vm->err_val;
    SB b;
    sb_init(&b);
    put_where(vm, &b, vm->ip);
    sb_putc8(&b, vm->err_msg ? vm->err_msg : "");
    return strv(sb_done(&b));
}

/* ---------- Глобальні ---------- */
static Global *global_at(NyxVM *vm, int32_t ci)
{
    if (ci >= 0 && ci < vm->nconsts && vm->global_cache[ci]) return &vm->globals[vm->global_cache[ci] - 1];
    Val name = (ci >= 0 && ci < vm->nconsts) ? vm->consts[ci] : V_NULL;
    Val idx;
    int32_t gi;
    if (dict_get(vm->global_index, name, &idx)) gi = as_int_raw(idx);
    else {
        if (vm->nglobals == vm->globals_cap) {
            vm->globals_cap = vm->globals_cap ? vm->globals_cap * 2 : 16;
            vm->globals = nx_realloc(vm->globals, (size_t)vm->globals_cap * sizeof(Global));
        }
        gi = vm->nglobals++;
        vm->globals[gi].name = IS_STR(name) ? AS_STR(name) : NULL;
        vm->globals[gi].val = V_NULL;
        vm->globals[gi].set = false;
        dict_set(vm->global_index, name, intv(gi));
    }
    if (ci >= 0 && ci < vm->nconsts) vm->global_cache[ci] = gi + 1;
    return &vm->globals[gi];
}

/* ---------- Вивід ---------- */
/* Буфер stdout - свій у кожного потоку (H3.2): print з VM у різних потоках
 * не ділить стану; господар скидає його flush_out перед передачею керування
 * іншому потоку (spawn, канал), щоб порядок рядків був причинно правильний. */
static NX_TLS char outbuf[1 << 16];
static NX_TLS size_t outlen;

void flush_out(void)
{
    if (outlen) { fwrite(outbuf, 1, outlen, stdout); outlen = 0; }
    fflush(stdout);
}

void write_out(const char *s, size_t n)
{
    if (n > sizeof outbuf - outlen) {
        if (outlen) { fwrite(outbuf, 1, outlen, stdout); outlen = 0; }
        if (n > sizeof outbuf) { fwrite(s, 1, n, stdout); return; }
    }
    memcpy(outbuf + outlen, s, n);
    outlen += n;
}

void write_out_str(const Str *s)
{
    size_t n;
    char *u = str_to_utf8(s, &n);
    write_out(u, n);
    free(u);
}

/* ---------- Зчитування рядка stdin (Console.ReadLine) ---------- */
int nyx_stdin_ended(NyxVM *vm) { return vm->stdin_ended ? 1 : 0; }   /* свій у кожної VM, як у nyxvm-nx */

static Str *read_line(NyxVM *vm)
{
    flush_out();
    size_t cap = 256, n = 0;
    char *buf = nx_alloc(cap);
    int c;
    bool any = false;
    while ((c = fgetc(stdin)) != EOF) {
        any = true;
        if (c == '\n') break;
        if (n + 1 >= cap) { cap *= 2; buf = nx_realloc(buf, cap); }
        buf[n++] = (char)c;
    }
    if (!any) { free(buf); vm->stdin_ended = true; return NULL; }   /* stdinEnded(): "" від EOF, не порожній рядок */
    if (n > 0 && buf[n - 1] == '\r') n--;
    Str *s = str_from_utf8(buf, n);
    free(buf);
    return s;
}

static int32_t read_arg(NyxVM *vm)
{
    const uint8_t *p = vm->code + vm->ip;
    vm->ip += 4;
    return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

static bool pop_num(NyxVM *vm, double *d)
{
    Val v;
    POP(v);
    if (IS_DOUBLE(v)) { *d = as_double_raw(v); return true; }
    return to_double(vm, v, d);
}

static bool pop_bool(NyxVM *vm, bool *b)
{
    Val v;
    POP(v);
    if (v == V_TRUE) { *b = true; return true; }
    if (v == V_FALSE) { *b = false; return true; }
    return to_bool(vm, v, b);
}

static Val const_at(NyxVM *vm, int32_t i)
{
    return (i >= 0 && i < vm->nconsts) ? vm->consts[i] : V_NULL;
}

static bool call_native_by_name(NyxVM *vm, Str *name, Val *args, int argc, Val *out)
{
    vm->direct_call = false;   /* виклик з колбека чи CALL_VALUE - не прямий */
    HostFn *h = host_find(vm, name);
    if (h) return host_call(vm, h, args, argc, out);
    NativeFn fn = find_native(name);
    if (!fn) return vm_fail_str(vm, "The given key '", name, "' was not present in the dictionary.");
    return fn(vm, args, argc, out) && !vm->heap.bomb;
}

/* ---------- Перевантаження операторів (Фаза E5) ---------- */
/* Тип структури (поле __type) або NULL, якщо значення - не структура. */
static Str *struct_type(Val v)
{
    Val tv;
    if (!IS_DICT(v) || !dict_get_c(AS_DICT(v), "__type", &tv)) return NULL;
    return net_to_string(tv);
}

static bool find_method(NyxVM *vm, Str *type, const char *method, int32_t *addr)
{
    SB sb;
    sb_init(&sb);
    sb_putstr(&sb, type);
    sb_putc(&sb, '.');
    sb_putc8(&sb, method);
    Val a;
    if (!dict_get(vm->func_index, strv(sb_done(&sb)), &a)) return false;
    *addr = as_int_raw(a);
    return true;
}

static bool op_fail(NyxVM *vm, const char *fmt, Str *type, const char *op)
{
    char *t = str_to_utf8(type, NULL);
    vm_fail(vm, fmt, op, t, t, op);
    free(t);
    return false;
}

/* a op b, де хоч один операнд - словник. Як StructOp у C#-VM (тексти
 * помилок однакові): структура ліворуч з методом operatorX - ставимо його
 * виклик (self = a, аргумент = b), *done = true. *done = false - звичайна
 * семантика оператора. false - помилка. */
static bool struct_op(NyxVM *vm, const char *op, Val a, Val b, bool *done)
{
    *done = false;
    Str *ta = struct_type(a), *tb = struct_type(b);
    if (!ta && !tb) return true;
    bool eq = op[0] == '=' || op[0] == '!';
    if (eq && (IS_NULL(a) || IS_NULL(b))) return true;
    char mname[16];
    snprintf(mname, sizeof mname, "operator%s", op);
    int32_t addr;
    if (ta) {
        if (find_method(vm, ta, mname, &addr)) {
            push(vm, a);
            push(vm, b);
            *done = true;
            return push_call(vm, addr);
        }
        if (eq || (op[0] == '+' && IS_STR(b))) return true;
        return op_fail(vm, "Оператор '%s' не визначено для структури '%s' (потрібен метод func %s.operator%s(o))", ta, op);
    }
    if (eq || (op[0] == '+' && IS_STR(a))) return true;
    double z;
    if (op[0] == '-' && IS_NUMBER(a) && to_double(vm, a, &z) && z == 0) {
        /* унарний мінус компілюється як 0 - x */
        if (find_method(vm, tb, "operator neg", &addr)) {
            push(vm, b);
            *done = true;
            return push_call(vm, addr);
        }
        char *t = str_to_utf8(tb, NULL);
        vm_fail(vm, "Унарний '-' не визначено для структури '%s' (потрібен метод func %s.operator-())", t, t);
        free(t);
        return false;
    }
    char *t = str_to_utf8(tb, NULL);
    vm_fail(vm, "Оператор '%s': структура '%s' праворуч, а ліворуч - ні; пиши структуру ліворуч (v * 2, а не 2 * v)", op, t);
    free(t);
    return false;
}

/* - * / %: числа, а для структур - їхній operatorX (Фаза E5). break
 * усередині do-while - вихід без push: результат поверне метод. */
#define ARITH(SYM, EXPR) do { \
        POP(b); POP(a); \
        if (IS_DOUBLE(a) && IS_DOUBLE(b)) { x = as_double_raw(a); y = as_double_raw(b); } \
        else { \
            if (IS_DICT(a) || IS_DICT(b)) { \
                if (!struct_op(vm, SYM, a, b, &bb)) return false; \
                if (bb) break; \
            } \
            if (!to_double(vm, b, &y) || !to_double(vm, a, &x)) return false; \
        } \
        push(vm, num(EXPR)); \
    } while (0)

/* корутини (нижче) - потрібні в exec і step */
enum { ST_OK, ST_HALT, ST_ERROR };
static int step(NyxVM *vm);
static int32_t hfloor(NyxVM *vm);
static void coro_suspend(NyxVM *vm);
static void coro_finish(NyxVM *vm);
static bool coro_fail(NyxVM *vm);
static void api_enter(NyxVM *vm);
static int api_leave(NyxVM *vm, int rc);

/* Одна інструкція. false - помилка (vm->err_*), *halt - кінець програми. */
static bool exec(NyxVM *vm, bool *halt)
{
    uint8_t op = vm->code[vm->ip++];
    Val a, b, c;
    double x, y;
    bool bb;
    switch (op) {
    case OP_LOAD_CONST: push(vm, const_at(vm, read_arg(vm))); break;
    case OP_LOAD_VAR: {
        int32_t i = read_arg(vm);
        push(vm, frame_get(&vm->cur, i, &a) ? a : intv(0));
        break;
    }
    case OP_STORE_VAR: {
        int32_t i = read_arg(vm);
        if (!slot_ok(vm, i)) return false;
        POP(a);
        frame_set(vm, &vm->cur, i, a);
        break;
    }
    case OP_GET_GLOBAL: { Global *g = global_at(vm, read_arg(vm)); push(vm, g->set ? g->val : intv(0)); break; }
    case OP_SET_GLOBAL: { Global *g = global_at(vm, read_arg(vm)); POP(a); g->val = a; g->set = true; break; }
    case OP_ADD:
        POP(b); POP(a);
        if (IS_DOUBLE(a) && IS_DOUBLE(b)) push(vm, num(as_double_raw(a) + as_double_raw(b)));
        else {
            if (IS_DICT(a) || IS_DICT(b)) {
                if (!struct_op(vm, "+", a, b, &bb)) return false;
                if (bb) break;
            }
            if (IS_STR(a) || IS_STR(b)) {
                Str *t = str_concat(format_value(a), format_value(b));
                if (vm->heap.bomb) return false;   /* "текст" + масив, що містить сам себе */
                push(vm, strv(t));
            }
            else {
                if (!to_double(vm, a, &x) || !to_double(vm, b, &y)) return false;
                push(vm, num(x + y));
            }
        }
        break;
    case OP_SUB: ARITH("-", x - y); break;
    case OP_MUL: ARITH("*", x * y); break;
    case OP_DIV: ARITH("/", x / y); break;
    case OP_MOD: ARITH("%", fmod(x, y)); break;
    case OP_LT:
        if (vm->sp >= 2 && IS_STR(vm->stack[vm->sp - 1]) && IS_STR(vm->stack[vm->sp - 2])) {
            int c = str_cmp_cp(AS_STR(vm->stack[vm->sp - 2]), AS_STR(vm->stack[vm->sp - 1]));
            vm->sp -= 2;
            push(vm, BOOLV(c < 0));
            break;
        }
        if (!pop_num(vm, &y) || !pop_num(vm, &x)) return false;
        push(vm, BOOLV(x < y));
        break;
    case OP_LTE:
        if (vm->sp >= 2 && IS_STR(vm->stack[vm->sp - 1]) && IS_STR(vm->stack[vm->sp - 2])) {
            int c = str_cmp_cp(AS_STR(vm->stack[vm->sp - 2]), AS_STR(vm->stack[vm->sp - 1]));
            vm->sp -= 2;
            push(vm, BOOLV(c <= 0));
            break;
        }
        if (!pop_num(vm, &y) || !pop_num(vm, &x)) return false;
        push(vm, BOOLV(x <= y));
        break;
    case OP_GT:
        if (vm->sp >= 2 && IS_STR(vm->stack[vm->sp - 1]) && IS_STR(vm->stack[vm->sp - 2])) {
            int c = str_cmp_cp(AS_STR(vm->stack[vm->sp - 2]), AS_STR(vm->stack[vm->sp - 1]));
            vm->sp -= 2;
            push(vm, BOOLV(c > 0));
            break;
        }
        if (!pop_num(vm, &y) || !pop_num(vm, &x)) return false;
        push(vm, BOOLV(x > y));
        break;
    case OP_GTE:
        if (vm->sp >= 2 && IS_STR(vm->stack[vm->sp - 1]) && IS_STR(vm->stack[vm->sp - 2])) {
            int c = str_cmp_cp(AS_STR(vm->stack[vm->sp - 2]), AS_STR(vm->stack[vm->sp - 1]));
            vm->sp -= 2;
            push(vm, BOOLV(c >= 0));
            break;
        }
        if (!pop_num(vm, &y) || !pop_num(vm, &x)) return false;
        push(vm, BOOLV(x >= y));
        break;
    case OP_EQ: case OP_NEQ:
        POP(b); POP(a);
        if (IS_DICT(a) || IS_DICT(b)) {
            if (!struct_op(vm, op == OP_EQ ? "==" : "!=", a, b, &bb)) return false;
            if (bb) break;
        }
        push(vm, BOOLV(values_equal(a, b) == (op == OP_EQ)));
        break;
    case OP_AND: { bool p, q; if (!pop_bool(vm, &q) || !pop_bool(vm, &p)) return false; push(vm, BOOLV(p && q)); break; }
    case OP_OR: { bool p, q; if (!pop_bool(vm, &q) || !pop_bool(vm, &p)) return false; push(vm, BOOLV(p || q)); break; }
    case OP_NOT: if (!pop_bool(vm, &bb)) return false; push(vm, BOOLV(!bb)); break;
    case OP_BIT_AND: case OP_BIT_OR: case OP_BIT_XOR: case OP_SHL: case OP_SHR: {
        if (!pop_num(vm, &y)) return false;
        uint32_t bi = (uint32_t)wrap_i32(y);
        if (!pop_num(vm, &x)) return false;
        uint32_t ai = (uint32_t)wrap_i32(x);
        int32_t r;
        switch (op) {
        case OP_BIT_AND: r = (int32_t)(ai & bi); break;
        case OP_BIT_OR: r = (int32_t)(ai | bi); break;
        case OP_BIT_XOR: r = (int32_t)(ai ^ bi); break;
        case OP_SHL: r = (int32_t)(ai << (bi & 31)); break;
        default: {
            int32_t sa = (int32_t)ai;
            unsigned sh = bi & 31;
            r = sa >= 0 ? (int32_t)((uint32_t)sa >> sh) : (int32_t)~(~(uint32_t)sa >> sh);
        }
        }
        push(vm, num((double)r));
        break;
    }
    case OP_BIT_NOT: if (!pop_num(vm, &x)) return false; push(vm, num((double)(int32_t)~(uint32_t)wrap_i32(x))); break;
    case OP_JUMP: vm->ip = read_arg(vm); break;
    case OP_JUMP_IF_FALSE: { int32_t t = read_arg(vm); if (!pop_bool(vm, &bb)) return false; if (!bb) vm->ip = t; break; }
    case OP_CALL: { int32_t t = read_arg(vm); if (!push_call(vm, t)) return false; break; }
    case OP_RETURN:
        if (vm->ncalls > 0) {
            Val r = V_NULL;
            if (vm->sp > 0) r = vm->stack[--vm->sp];
            while (vm->nhandlers > 0 && vm->handlers[vm->nhandlers - 1].call_depth >= vm->ncalls) vm->nhandlers--;
            if (vm->prof) nx_prof_leave(vm);
            vm->ncalls--;
            vm->ip = vm->calls[vm->ncalls].ret_ip;
            frame_free(vm, &vm->cur);
            vm->cur = vm->calls[vm->ncalls].frame;
            push(vm, r);
            if (vm->ncorun > 0 && vm->ncalls == vm->coruns[vm->ncorun - 1].base_calls) coro_finish(vm);
        }
        break;
    case OP_PRINT:
        POP(a);
        if (!IS_NULL(a)) {
            Str *t = format_value(a);
            if (vm->heap.bomb) return false;   /* запобіжник: обрізаний текст не друкуємо, step зупинить */
            write_out_str(t);
        }
        write_out(NX_NEWLINE, sizeof NX_NEWLINE - 1);
        break;
    case OP_READ_LINE: {
        if (!vm_allowed(vm, NYX_ALLOW_STDIN, "readLine")) return false;
        Str *s = read_line(vm);
        push(vm, strv(s ? s : str_new(0)));
        break;
    }
    case OP_READ_INT: case OP_READ_DOUBLE:
        if (!vm_allowed(vm, NYX_ALLOW_STDIN, op == OP_READ_INT ? "readInt" : "readDouble")) return false;
        for (;;) {
            Str *s = read_line(vm);
            if (!s) return vm_fail(vm, op == OP_READ_INT ? "Ввід закінчився: readInt() не отримав числа"
                                                         : "Ввід закінчився: readDouble() не отримав числа");
            double d;
            if (op == OP_READ_INT) {
                /* int.TryParse: пробіли з країв, знак, лише цифри, у межах int */
                int32_t i0 = 0, n = s->len;
                while (i0 < n && (s->s[i0] == ' ' || (s->s[i0] >= 9 && s->s[i0] <= 13))) i0++;
                while (n > i0 && (s->s[n - 1] == ' ' || (s->s[n - 1] >= 9 && s->s[n - 1] <= 13))) n--;
                bool neg = false, ok = i0 < n;
                if (ok && (s->s[i0] == '-' || s->s[i0] == '+')) { neg = s->s[i0] == '-'; i0++; ok = i0 < n; }
                long long v = 0;
                for (int32_t i = i0; ok && i < n; i++) {
                    if (s->s[i] < '0' || s->s[i] > '9') ok = false;
                    else { v = v * 10 + (s->s[i] - '0'); if (v > 2147483648LL) ok = false; }
                }
                if (ok && (neg ? v <= 2147483648LL : v <= 2147483647LL)) { push(vm, num(neg ? -(double)v : (double)v)); break; }
            } else if (parse_net_double(s, &d)) { push(vm, num(d)); break; }
            write_out("Введіть число: ", strlen("Введіть число: "));
        }
        break;
    case OP_SQRT: if (!pop_num(vm, &x)) return false; push(vm, num(sqrt(x))); break;
    case OP_ABS: if (!pop_num(vm, &x)) return false; push(vm, num(fabs(x))); break;
    case OP_POW: if (!pop_num(vm, &y) || !pop_num(vm, &x)) return false; push(vm, num(pow(x, y))); break;
    case OP_SIN: if (!pop_num(vm, &x)) return false; push(vm, num(sin(x))); break;
    case OP_COS: if (!pop_num(vm, &x)) return false; push(vm, num(cos(x))); break;
    case OP_TAN: if (!pop_num(vm, &x)) return false; push(vm, num(tan(x))); break;
    case OP_ROUND: if (!pop_num(vm, &x)) return false; push(vm, num(nearbyint(x))); break;
    case OP_FLOOR: if (!pop_num(vm, &x)) return false; push(vm, num(floor(x))); break;
    case OP_CEIL: if (!pop_num(vm, &x)) return false; push(vm, num(ceil(x))); break;
    case OP_LEN:
        POP(a);
        if (IS_ARR(a)) push(vm, num(AS_ARR(a)->len));
        else if (IS_STR(a)) push(vm, num(AS_STR(a)->len));
        else if (IS_DICT(a)) push(vm, num(dict_size(AS_DICT(a))));
        else push(vm, num(0));
        break;
    case OP_ARRAY_NEW: {
        int32_t n = read_arg(vm);
        if (n < 0 || n > vm->sp) return vm_fail(vm, "Stack empty");
        Arr *arr = arr_new(n);
        memcpy(arr->items, vm->stack + vm->sp - n, (size_t)n * sizeof(Val));
        gc_barrier_n(arr, arr->items, n);
        arr->len = n;
        vm->sp -= n;
        if (!record_alloc(vm)) return false;
        push(vm, arrv(arr));
        break;
    }
    case OP_ARRAY_GET: {
        int32_t idx;
        POP(b);
        if (!trunc_to_int(vm, b, &idx)) return false;
        POP(a);
        if (IS_STR(a)) {
            Str *s = AS_STR(a);
            if (idx < 0 || idx >= s->len) return vm_fail(vm, "Індекс %d поза межами рядка (довжина %d).", idx, s->len);
            push(vm, strv(str_from_utf16(&s->s[idx], 1)));
            break;
        }
        if (!IS_ARR(a)) return vm_fail(vm, "Спроба звернутися до елемента масиву, але значення зліва - null або не масив.");
        if (idx < 0 || idx >= AS_ARR(a)->len) return vm_fail(vm, "Індекс %d поза межами масиву (довжина %d).", idx, AS_ARR(a)->len);
        push(vm, AS_ARR(a)->items[idx]);
        break;
    }
    case OP_ARRAY_SET: {
        int32_t idx;
        POP(c); POP(b);
        if (!trunc_to_int(vm, b, &idx)) return false;
        POP(a);
        if (!IS_ARR(a)) return vm_fail(vm, "Спроба присвоїти елемент масиву, але значення зліва - null або не масив.");
        if (idx < 0 || idx >= AS_ARR(a)->len) return vm_fail(vm, "Індекс %d поза межами масиву (довжина %d).", idx, AS_ARR(a)->len);
        gc_barrier(AS_ARR(a), c);
        AS_ARR(a)->items[idx] = c;
        break;
    }
    case OP_STRUCT_NEW: {
        int32_t n = read_arg(vm);
        Dict *d = dict_new();
        for (int32_t i = 0; i < n; i++) {
            POP(b); POP(a);
            if (!IS_STR(a)) return vm_fail_cast(vm, a, "System.String");
            dict_set(d, a, b);
        }
        if (!record_alloc(vm)) return false;
        push(vm, MKPTR(TAG_DICT, d));
        break;
    }
    case OP_STRUCT_GET: {
        POP(b); POP(a);
        if (!IS_STR(b)) return vm_fail_cast(vm, b, "System.String");
        if (!IS_DICT(a)) return vm_fail_str(vm, "Спроба звернутися до поля '", AS_STR(b), "', але значення зліва - null або не структура.");
        if (!dict_get(AS_DICT(a), b, &c)) return vm_fail_str(vm, "У структурі немає поля '", AS_STR(b), "'.");
        push(vm, c);
        break;
    }
    case OP_STRUCT_SET: {
        POP(c); POP(b); POP(a);
        if (!IS_STR(b)) return vm_fail_cast(vm, b, "System.String");
        if (!IS_DICT(a)) return vm_fail_str(vm, "Спроба присвоїти поле '", AS_STR(b), "', але значення зліва - null або не структура.");
        dict_set(AS_DICT(a), b, c);
        break;
    }
    case OP_CALL_NATIVE: {
        int32_t ni = read_arg(vm), argc = read_arg(vm);
        /* аргументи - зі стеку; більше, ніж на ньому є (+ запас на null), -
         * лише зіпсований .nxb, а без межі nx_alloc просив би гігабайти */
        if (argc < 0 || argc > vm->sp + 256) return vm_fail(vm, "файл .nxb зіпсований: %d аргументів виклику", argc);
        Val *args = nx_alloc((size_t)(argc > 0 ? argc : 1) * sizeof(Val));
        for (int32_t i = argc - 1; i >= 0; i--) args[i] = vm->sp > 0 ? vm->stack[--vm->sp] : V_NULL;
        /* спершу функції господаря (extern), потім вбудовані */
        if (vm->nhost > 0 && ni >= 0 && ni < vm->nconsts) {
            int32_t hi = vm->host_cache[ni];
            if (hi == 0) {
                Val nm = vm->consts[ni];
                HostFn *hf = IS_STR(nm) ? host_find(vm, AS_STR(nm)) : NULL;
                hi = hf ? (int32_t)(hf - vm->hostfns) + 1 : -1;
                vm->host_cache[ni] = hi;
            }
            if (hi > 0) {
                Val r = V_NULL;
                bool ok = host_call(vm, &vm->hostfns[hi - 1], args, argc, &r);
                free(args);
                if (!ok) return false;
                push(vm, r);
                break;
            }
        }
        NativeFn fn = (ni >= 0 && ni < vm->nconsts) ? vm->native_cache[ni] : NULL;
        if (!fn) {
            Val name = const_at(vm, ni);
            if (!IS_STR(name)) { free(args); return vm_fail_cast(vm, name, "System.String"); }
            fn = find_native(AS_STR(name));
            if (!fn) {
                free(args);
                return vm_fail_str(vm, "Функція '", AS_STR(name), "' недоступна в nyxvm (її має надати програма-господар)");
            }
            if (ni >= 0 && ni < vm->nconsts) vm->native_cache[ni] = fn;
        }
        Val r = V_NULL;
        vm->native_depth++;
        vm->direct_call = true;
        bool ok = fn(vm, args, argc, &r);
        vm->direct_call = false;
        vm->native_depth--;
        free(args);
        if (!ok || vm->heap.bomb) return false;   /* запобіжник (E6): step дасть помилку */
        if (vm->skip_push) vm->skip_push = false;   /* resume: корутина вже на стеках */
        else push(vm, r);
        break;
    }
    case OP_CALL_METHOD: {
        int32_t ni = read_arg(vm), argc = read_arg(vm);
        Val mname = const_at(vm, ni);
        if (!IS_STR(mname)) return vm_fail_cast(vm, mname, "System.String");
        if (argc < 0 || argc >= vm->sp) return vm_fail(vm, "Index was out of range. Must be non-negative and less than the size of the collection. (Parameter 'index')");
        Val obj = vm->stack[vm->sp - 1 - argc];
        Val tv;
        if (IS_DICT(obj) && dict_get_c(AS_DICT(obj), "__type", &tv)) {
            Str *tn = net_to_string(tv);
            if (!tn) return vm_fail(vm, "Object reference not set to an instance of an object.");
            SB sb;
            sb_init(&sb);
            sb_putstr(&sb, tn);
            sb_putc(&sb, '.');
            sb_putstr(&sb, AS_STR(mname));
            Str *full = sb_done(&sb);
            Val addr;
            if (!dict_get(vm->func_index, strv(full), &addr)) {
                SB m;
                sb_init(&m);
                sb_putc8(&m, "Метод '");
                sb_putstr(&m, AS_STR(mname));
                sb_putc8(&m, "' не знайдено у структурі '");
                sb_putstr(&m, tn);
                sb_putc8(&m, "'");
                Str *ms = sb_done(&m);
                return vm_fail_str(vm, "", ms, "");
            }
            int32_t nargs = argc + 1;
            if (!args_ok(vm, as_int_raw(addr), &nargs, false) || !push_call(vm, as_int_raw(addr))) return false;
        } else if (is_host_obj(obj)) {
            Val *args = nx_alloc((size_t)(argc + 1) * sizeof(Val));
            memcpy(args, vm->stack + vm->sp - 1 - argc, (size_t)(argc + 1) * sizeof(Val));
            vm->sp -= argc + 1;
            Val r = V_NULL;
            bool ok = host_method(vm, obj, AS_STR(mname), args, argc + 1, &r);
            free(args);
            if (!ok) return false;
            push(vm, r);
        } else {
            return vm_fail_str(vm, "Спроба виклику методу '", AS_STR(mname), "' на об'єкті, що не є структурою");
        }
        break;
    }
    case OP_MAKE_CLOSURE: {
        int32_t addr = read_arg(vm), si = read_arg(vm);
        Val lst = const_at(vm, si);
        Func *f = gc_new(GT_FUNC, sizeof(Func));
        memset(f, 0, sizeof *f);
        f->addr = addr;
        f->gen = vm->gen;
        if (IS_ARR(lst)) {
            Arr *sl = AS_ARR(lst);
            f->cap_slots = nx_alloc((size_t)(sl->len + 1) * sizeof(int32_t));
            f->cap_vals = nx_alloc((size_t)(sl->len + 1) * sizeof(Val));
            for (int32_t i = 0; i < sl->len; i++) {
                double d;
                if (!to_double(vm, sl->items[i], &d)) return false;
                d = nearbyint(d);
                /* як Convert.ToInt32 у C#-VM (без UB на завеликому double) */
                if (!(d > -2147483648.5 && d < 2147483647.5)) return vm_fail(vm, "Value was either too large or too small for an Int32.");
                int32_t slot = (int32_t)d;
                Val v;
                if (frame_get(&vm->cur, slot, &v)) {
                    int32_t k;
                    for (k = 0; k < f->ncap && f->cap_slots[k] != slot; k++) {}
                    f->cap_slots[k] = slot;
                    f->cap_vals[k] = v;
                    if (k == f->ncap) f->ncap++;
                }
            }
        }
        gc_account(f, (long long)f->ncap * (long long)(sizeof(Val) + sizeof(int32_t)));
        gc_barrier_n(f, f->cap_vals, f->ncap);
        push(vm, MKPTR(TAG_FUNC, f));
        break;
    }
    case OP_CALL_VALUE: {
        int32_t argc = read_arg(vm);
        if (argc < 0 || argc > vm->sp + 256) return vm_fail(vm, "файл .nxb зіпсований: %d аргументів виклику", argc);
        Val *args = nx_alloc((size_t)(argc > 0 ? argc : 1) * sizeof(Val));
        for (int32_t i = argc - 1; i >= 0; i--) args[i] = vm->sp > 0 ? vm->stack[--vm->sp] : V_NULL;
        Val fv;
        if (vm->sp == 0) { free(args); return vm_fail(vm, "Stack empty"); }
        fv = vm->stack[--vm->sp];
        if (!IS_FUNC(fv)) {
            Val tn = V_NULL;
            free(args);
            call_native_by_name(vm, str_c("typeOf"), &fv, 1, &tn);
            return vm_fail_str(vm, "Викликати можна лише функцію, а це ", AS_STR(tn), "");
        }
        Func *f = AS_FUNC(fv);
        if (f->native) {
            Val r = V_NULL;
            vm->native_depth++;
            bool ok = call_native_by_name(vm, f->native, args, argc, &r);
            vm->native_depth--;
            free(args);
            if (!ok) return false;
            push(vm, r);
            break;
        }
        if (!func_fresh(vm, f) || !args_ok(vm, f->addr, &argc, true)) { free(args); return false; }
        if (!push_call(vm, f->addr)) { free(args); return false; }
        apply_captured(vm, f);
        for (int32_t i = 0; i < argc; i++) push(vm, args[i]);
        free(args);
        break;
    }
    case OP_TRY_BEGIN: {
        int32_t ca = read_arg(vm), slot = read_arg(vm);
        if (slot >= NX_MAX_SLOT) return vm_fail(vm, "файл .nxb зіпсований: слот змінної %d", slot);
        if (vm->nhandlers == vm->handlers_cap) {
            vm->handlers_cap = vm->handlers_cap ? vm->handlers_cap * 2 : 16;
            vm->handlers = nx_realloc(vm->handlers, (size_t)vm->handlers_cap * sizeof(Handler));
        }
        Handler h = { ca, slot, vm->sp, vm->ncalls };
        vm->handlers[vm->nhandlers++] = h;
        break;
    }
    /* не нижче межі корутини/колбека: TRY_END у їхньому тілі не знімає try того, хто викликав
       (компілятор завжди ставить TRY_END у пару; так лише з підробленим .nxb). 13.12.2026 */
    case OP_TRY_END: if (vm->nhandlers > hfloor(vm)) vm->nhandlers--; break;
    case OP_THROW: {
        Val t = vm->sp > 0 ? vm->stack[--vm->sp] : strv(str_c("помилка"));
        if (vm->nhandlers > hfloor(vm)) { unwind_to_handler(vm, t); break; }
        Str *s = net_to_string(t);
        if (!s) s = str_c("помилка");
        return vm_fail_str(vm, "", s, "");
    }
    case OP_POP: if (vm->sp > 0) vm->sp--; break;
    case OP_HALT: *halt = true; break;
    case OP_STATE_SKIP: {
        Global *g = global_at(vm, read_arg(vm));
        int32_t t = read_arg(vm);
        if (g->set) vm->ip = t;
        break;
    }
    case OP_MAX: case OP_MIN:
        if (!pop_num(vm, &y) || !pop_num(vm, &x)) return false;
        push(vm, num(op == OP_MAX ? net_max(x, y) : net_min(x, y)));
        break;
    case OP_TO_STRING: {
        POP(a);
        Str *s = net_to_string(a);
        push(vm, strv(s ? s : str_c("null")));
        break;
    }
    case OP_TO_INT: { double d; POP(a); if (!to_double(vm, a, &d)) return false; push(vm, num(to_int_d(d))); break; }
    case OP_TO_DOUBLE: POP(a); if (!to_double(vm, a, &x)) return false; push(vm, num(x)); break;
    case OP_READ_FILE: case OP_WRITE_FILE: case OP_APPEND_FILE: case OP_FILE_EXISTS:
        return vm_fail(vm, "Опкод %d (історичний файловий) nyxvm не підтримує", op);
    default:
        return vm_fail(vm, "Невідомий опкод %d", op);
    }
    return true;
}

/* ---------- Корутини (Фаза E5) ----------
 * Як Coroutines.cs у C#-VM (поведінка й тексти помилок однакові), але без
 * вкладеного циклу: resume з байткоду переносить корутину на стеки VM і
 * повертається в головний цикл, тож у корутині працюють безпечні точки
 * збирача. yield знімає її шматок стану назад в об'єкт Coro. */
/* Обробники try нижче межі не ловлять помилку тут: зовнішні для корутини
 * або для колбека вбудованої функції (sort/mapArr/...) - помилка спершу
 * виходить з вбудованої функції, а тоді її ловить зовнішній try. */
static int32_t hfloor(NyxVM *vm)
{
    int32_t f = vm->ncorun > 0 ? vm->coruns[vm->ncorun - 1].hfloor : 0;
    return vm->invoke_hfloor > f ? vm->invoke_hfloor : f;
}

Coro *coro_new(NyxVM *vm, Func *fn, const Val *args, int32_t nargs)
{
    Coro *co = gc_new(GT_CORO, sizeof(Coro));
    memset(co, 0, sizeof *co);
    co->gen = vm->gen;
    co->vm = vm;
    co->kind = OPQ_CORO;
    co->state = CO_NEW;
    co->fn = fn;
    if (nargs > 0) {
        co->args = nx_alloc((size_t)nargs * sizeof(Val));
        memcpy(co->args, args, (size_t)nargs * sizeof(Val));
        co->nargs = nargs;
    }
    /* під час позначення нова корутина одразу чорна: fn і аргументи - через бар'єр */
    gc_barrier(co, MKPTR(TAG_FUNC, fn));
    gc_barrier_n(co, co->args, co->nargs);
    return co;
}

void coro_free_parts(Coro *co)
{
    free(co->args);
    free(co->stack);
    for (int32_t i = 0; i < co->ncalls; i++) frame_free(co->vm, &co->calls[i].frame);
    free(co->calls);
    if (co->has_cur) frame_free(co->vm, &co->cur);
    free(co->handlers);
    co->args = co->stack = NULL;
    co->calls = NULL;
    co->handlers = NULL;
    co->nargs = co->nstack = co->ncalls = co->nhandlers = 0;
    co->has_cur = false;
}

/* Перенести корутину на стеки VM і почати/продовжити (x - результат yield). */
static bool coro_enter(NyxVM *vm, Coro *co, Val x, int mode, int native_base)
{
    CoRun r = { co, vm->ncalls, vm->sp, vm->nhandlers, native_base, mode };
    /* профайлер: виклик - лише перший запуск корутини, resume - ні */
    struct NxProf *prof = vm->prof;
    if (co->state != CO_NEW) vm->prof = NULL;
    bool pushed = push_call(vm, co->state == CO_NEW ? co->fn->addr : co->ip);
    vm->prof = prof;
    if (!pushed) return false;
    if (co->state == CO_NEW) {
        apply_captured(vm, co->fn);
        for (int32_t i = 0; i < co->nargs; i++) push(vm, co->args[i]);
    } else {
        frame_free(vm, &vm->cur);
        if (vm->ncalls + co->ncalls > vm->calls_cap) {
            while (vm->ncalls + co->ncalls > vm->calls_cap) vm->calls_cap *= 2;
            vm->calls = nx_realloc(vm->calls, (size_t)vm->calls_cap * sizeof(CallRec));
        }
        if (co->ncalls > 0) memcpy(vm->calls + vm->ncalls, co->calls, (size_t)co->ncalls * sizeof(CallRec));
        vm->ncalls += co->ncalls;
        vm->cur = co->cur;
        for (int32_t i = 0; i < co->nstack; i++) push(vm, co->stack[i]);
        push(vm, x);
        for (int32_t i = 0; i < co->nhandlers; i++) {
            if (vm->nhandlers == vm->handlers_cap) {
                vm->handlers_cap = vm->handlers_cap ? vm->handlers_cap * 2 : 16;
                vm->handlers = nx_realloc(vm->handlers, (size_t)vm->handlers_cap * sizeof(Handler));
            }
            Handler h = co->handlers[i];
            h.stack_depth += r.base_sp;
            h.call_depth += r.base_calls;
            vm->handlers[vm->nhandlers++] = h;
        }
        free(co->stack); co->stack = NULL; co->nstack = 0;
        free(co->calls); co->calls = NULL; co->ncalls = 0;
        free(co->handlers); co->handlers = NULL; co->nhandlers = 0;
        co->has_cur = false;
    }
    co->state = CO_RUN;
    if (vm->ncorun == vm->corun_cap) {
        vm->corun_cap = vm->corun_cap ? vm->corun_cap * 2 : 8;
        vm->coruns = nx_realloc(vm->coruns, (size_t)vm->corun_cap * sizeof(CoRun));
    }
    vm->coruns[vm->ncorun++] = r;
    return true;
}

/* yield/wait: зняти шматок стану корутини в Coro і повернутися до resume. */
static void coro_suspend(NyxVM *vm)
{
    vm->yield_pending = false;
    CoRun r = vm->coruns[--vm->ncorun];
    Coro *co = r.co;
    Val yv = vm->yield_val;
    vm->yield_val = V_NULL;
    if (vm->sp > r.base_sp) vm->sp--;   /* null - результат yield(), покладений викликом */
    co->ip = vm->ip;
    co->nstack = vm->sp - r.base_sp;
    if (co->nstack < 0) co->nstack = 0;   /* корутина зняла чужий стек (зловмисний .nxb): інакше size_t у gc.c obj_size */
    if (co->nstack > 0) {
        co->stack = nx_alloc((size_t)co->nstack * sizeof(Val));
        memcpy(co->stack, vm->stack + r.base_sp, (size_t)co->nstack * sizeof(Val));
    }
    sp_restore(vm, r.base_sp);
    co->ncalls = vm->ncalls - r.base_calls - 1;
    if (co->ncalls > 0) {
        co->calls = nx_alloc((size_t)co->ncalls * sizeof(CallRec));
        memcpy(co->calls, vm->calls + r.base_calls + 1, (size_t)co->ncalls * sizeof(CallRec));
    }
    co->cur = vm->cur;
    if (vm->prof) nx_prof_sync(vm, r.base_calls);   /* кадри корутини зійшли зі стеку */
    co->has_cur = true;
    vm->cur = vm->calls[r.base_calls].frame;
    vm->ip = vm->calls[r.base_calls].ret_ip;
    vm->ncalls = r.base_calls;
    co->nhandlers = vm->nhandlers - r.hfloor;
    if (co->nhandlers < 0) co->nhandlers = 0;   /* TRY_END нижче hfloor (зловмисний .nxb) */
    if (co->nhandlers > 0) {
        co->handlers = nx_alloc((size_t)co->nhandlers * sizeof(Handler));
        for (int32_t i = 0; i < co->nhandlers; i++) {
            Handler h = vm->handlers[r.hfloor + i];
            h.stack_depth -= r.base_sp;
            if (h.stack_depth < 0) h.stack_depth = 0;   /* аудит 13.12 */
            h.call_depth -= r.base_calls;
            co->handlers[i] = h;
        }
    }
    vm->nhandlers = r.hfloor;
    co->state = CO_SUSP;
    gc_regray(co);   /* значення переїхали з коренів у об'єкт */
    if (r.mode == CORUN_INLINE) push(vm, yv);
    else vm->co_out = yv;
}

/* Функція корутини повернулась (RETURN уже відновив ip і кадр викликача). */
static void coro_finish(NyxVM *vm)
{
    CoRun r = vm->coruns[--vm->ncorun];
    Coro *co = r.co;
    vm->nhandlers = r.hfloor;
    co->state = CO_DEAD;
    coro_free_parts(co);
    if (r.mode == CORUN_SYNC) vm->co_out = vm->sp > r.base_sp ? vm->stack[--vm->sp] : V_NULL;
}

/* Помилка, яку корутина не зловила: корутина мертва, стан VM - як до
 * resume, текст - "у корутині, рядок N: ...". true - корутина була SYNC. */
static bool coro_fail(NyxVM *vm)
{
    CoRun r = vm->coruns[--vm->ncorun];
    int line = line_at(vm, vm->ip);
    SB fb;
    sb_init(&fb);
    put_file(vm, &fb, vm->ip);
    char *file = str_to_utf8(sb_done(&fb), NULL);
    char *inner;
    if (vm->err_is_throw) {
        Str *s = net_to_string(vm->err_val);
        inner = s ? str_to_utf8(s, NULL) : NULL;
    } else if (vm->err_msg) {
        inner = nx_alloc(strlen(vm->err_msg) + 1);
        strcpy(inner, vm->err_msg);
    } else inner = NULL;
    if (line > 0) vm_fail(vm, "у корутині, %sрядок %d: %s", file, line, inner ? inner : "");
    else vm_fail(vm, "у корутині: %s", inner ? inner : "");
    free(inner);
    free(file);
    int32_t ret_ip = vm->calls[r.base_calls].ret_ip;
    while (vm->ncalls > r.base_calls) {
        frame_free(vm, &vm->cur);
        vm->cur = vm->calls[--vm->ncalls].frame;
    }
    vm->ip = ret_ip;
    sp_restore(vm, r.base_sp);
    vm->nhandlers = r.hfloor;
    vm->yield_pending = false;
    vm->yield_val = V_NULL;
    r.co->state = CO_DEAD;
    coro_free_parts(r.co);
    return r.mode == CORUN_SYNC;
}

/* Спільна частина resume (з байткоду й з C): перевірки й таймер wait.
 * 1 - запускати, 0 - ще чекає (результат null), -1 - помилка. */
static int resume_check(NyxVM *vm, Coro *co, Val *x)
{
    if (co->state == CO_DEAD) { vm_fail(vm, "resume: корутина вже завершилась"); return -1; }
    if (co->state == CO_RUN) { vm_fail(vm, "resume: корутина вже виконується"); return -1; }
    if (co->gen != vm->gen) {
        /* Фаза E7: скрипт перезавантажено. Ще не запущена - стартує з функції
         * нової версії; призупинена посеред старого коду - мертва. */
        if (co->state == CO_SUSP) {
            co->state = CO_DEAD;
            vm_fail(vm, "resume: корутина призупинена в попередній версії скрипта (до перезавантаження) - створіть її заново");
            return -1;
        }
        if (!func_fresh(vm, co->fn)) return -1;
        co->gen = vm->gen;
    }
    if (co->wait_left > 0) {
        /* wait(сек): resume лише відлічує dt, код корутини не запускає */
        co->wait_left -= IS_DOUBLE(*x) ? as_double_raw(*x) : 0;
        if (co->wait_left > 0) return 0;
        co->wait_left = 0;
        *x = V_NULL;
    }
    return 1;
}

static bool run_sync(NyxVM *vm, Coro *co, bool safepoints)
{
    while (co->state == CO_RUN) {
        if (safepoints && NX_GC_ALLOWED(vm) &&
            (vm->heap.bytes >= vm->heap.next_step_at || vm->heap.stress || vm->heap.full_requested))
            gc_safepoint(vm);
        int st = step(vm);
        if (st == ST_ERROR) return false;
        if (st == ST_HALT) break;
    }
    return true;
}

bool n_coroutine(NyxVM *vm, Val *args, int argc, Val *out)
{
    if (argc < 1 || !IS_FUNC(args[0]) || AS_FUNC(args[0])->native)
        return vm_fail(vm, "coroutine(f, ...): потрібна функція скрипта");
    int32_t nargs = argc - 1;
    if (!func_fresh(vm, AS_FUNC(args[0])) || !args_ok(vm, AS_FUNC(args[0])->addr, &nargs, true)) return false;
    Coro *co = coro_new(vm, AS_FUNC(args[0]), args + 1, nargs);
    *out = MKPTR(TAG_OPAQUE, co);
    return true;
}

bool n_resume(NyxVM *vm, Val *args, int argc, Val *out)
{
    bool direct = vm->direct_call;
    vm->direct_call = false;
    Coro *co = argc > 0 ? as_coro(args[0]) : NULL;
    if (!co) return vm_fail(vm, "resume(co, x): перший аргумент - корутина (coroutine(f))");
    Val x = argc > 1 ? args[1] : V_NULL;
    int c = resume_check(vm, co, &x);
    if (c < 0) return false;
    *out = V_NULL;
    if (c == 0) return true;
    if (direct) {
        /* з байткоду: корутина виконується в головному циклі */
        if (!coro_enter(vm, co, x, CORUN_INLINE, vm->native_depth - 1)) return false;
        vm->skip_push = true;
        return true;
    }
    /* з колбека вбудованої функції (mapArr(cos, resume)...): свій цикл */
    if (!coro_enter(vm, co, x, CORUN_SYNC, vm->native_depth)) return false;
    if (!run_sync(vm, co, false)) return false;
    *out = vm->co_out;
    vm->co_out = V_NULL;
    return true;
}

static bool do_yield(NyxVM *vm, Val v, const char *what, double wait)
{
    if (vm->ncorun == 0)
        return vm_fail(vm, "%s() можна лише всередині корутини (coroutine(f) + resume)", what);
    CoRun *r = &vm->coruns[vm->ncorun - 1];
    if (vm->native_depth != r->native_base + 1)
        return vm_fail(vm, "%s() не можна з колбека вбудованої функції (sort, mapArr, filter...) - лише з коду самої корутини", what);
    r->co->wait_left = wait;
    vm->yield_pending = true;
    vm->yield_val = v;
    return true;
}

bool n_yield(NyxVM *vm, Val *args, int argc, Val *out)
{
    *out = V_NULL;
    return do_yield(vm, argc > 0 ? args[0] : V_NULL, "yield", 0);
}

bool n_wait(NyxVM *vm, Val *args, int argc, Val *out)
{
    double sec = 0;
    if (argc > 0 && !to_double(vm, args[0], &sec)) return false;
    *out = V_NULL;
    return do_yield(vm, V_NULL, "wait", sec);
}

bool n_coDone(NyxVM *vm, Val *args, int argc, Val *out)
{
    Coro *co = argc > 0 ? as_coro(args[0]) : NULL;
    if (!co) return vm_fail(vm, "coDone(co): потрібна корутина");
    *out = BOOLV(co->state == CO_DEAD);
    return true;
}

/* nyx_resume: корутина з C. Як vm_api_call - помилка не лишає VM у
 * зламаному стані, текст - у nyx_error. */
int vm_api_resume(NyxVM *vm, Coro *co, Val in, Val *out)
{
    *out = V_NULL;
    NxHeap *saved_heap = nx_heap;
    nx_heap = &vm->heap;
    api_enter(vm);
    int32_t saved_ip = vm->ip, saved_sp = vm->sp, saved_nh = vm->nhandlers;
    bool ok = true;
    int c = resume_check(vm, co, &in);
    if (c < 0) ok = false;
    else if (c > 0) {
        vm->ip = -1;   /* кадр, викликаний з C, - без рядка у traceback */
        ok = coro_enter(vm, co, in, CORUN_SYNC, vm->native_depth) && run_sync(vm, co, true);
        if (ok) { *out = vm->co_out; vm->co_out = V_NULL; }
    }
    if (!ok) {
        free(vm->final_error);
        vm->final_error = vm->exiting ? NULL : (vm->err_msg ? strcpy(nx_alloc(strlen(vm->err_msg) + 1), vm->err_msg) : NULL);
        if (vm->exiting) {
            static const char m[] = "скрипт викликав exit()";
            vm->final_error = strcpy(nx_alloc(sizeof m), m);
        }
    }
    sp_restore(vm, saved_sp);
    vm->nhandlers = saved_nh;
    vm->ip = saved_ip;
    flush_out();
    nx_heap = saved_heap;
    return api_leave(vm, ok ? NYX_OK : NYX_ERR_RUNTIME);
}

/* Крок як Step() у C#-VM: помилка при активному try - одразу до обробника. */

/* ---------- Гаряче перезавантаження (Фаза E7) ---------- */
/* Функція-значення, створене до перезавантаження: іменовану знаходимо за
 * іменем у новій версії, лямбду - ні (її код міг змінитись як завгодно). */
bool func_fresh(NyxVM *vm, Func *f)
{
    if (f->native || f->gen == vm->gen) return true;
    Val a;
    if (f->name && dict_get(vm->func_index, strv(f->name), &a)) {
        f->addr = as_int_raw(a);
        f->gen = vm->gen;
        return true;
    }
    if (f->name) return vm_fail_str(vm, "Функції '", f->name, "' після перезавантаження скрипта нема");
    return vm_fail(vm, "Лямбда створена в попередній версії скрипта (до перезавантаження) - створіть її заново");
}

/* ---------- Пісочниця (Фаза E6) ---------- */
bool vm_allowed(NyxVM *vm, unsigned flag, const char *fn)
{
    if (vm->allow & flag) return true;
    const char *what = flag == NYX_ALLOW_FILES ? "файлів" : flag == NYX_ALLOW_STDIN ? "вводу (stdin)" : "завершення процесу";
    const char *perm = flag == NYX_ALLOW_FILES ? "NYX_ALLOW_FILES" : flag == NYX_ALLOW_STDIN ? "NYX_ALLOW_STDIN" : "NYX_ALLOW_EXIT";
    return vm_fail(vm, "%s: мод не має доступу до %s - програма не дала дозволу (%s)", fn, what, perm);
}

static bool limit_fail(NyxVM *vm, const char *msg)
{
    vm_fail(vm, "%s", msg);
    vm->fatal = true;
    return false;
}

/* Купа понад ліміт: на безпечній точці спершу повне збирання (може, це
 * сміття); у колбеку вбудованої функції збирати не можна - там межа 2x. */
static bool memory_ok(NyxVM *vm)
{
    if (NX_GC_ALLOWED(vm)) {
        gc_full(vm);
        return vm->heap.bytes <= vm->heap.mem_limit;
    }
    return vm->heap.bytes <= vm->heap.mem_limit * 2;
}

static void mem_limit_fail(NyxVM *vm)
{
    char m[160];
    snprintf(m, sizeof m, "мод зупинено: пам'ять понад ліміт програми (%llu байт)", (unsigned long long)vm->heap.mem_limit);
    limit_fail(vm, m);
}

/* Запобіжник спрацював у вбудованій функції - зупиняємо скрипт. */
static void bomb_fail(NyxVM *vm)
{
    int k = vm->heap.bomb;
    vm->heap.bomb = NX_BOMB_NONE;
    if (k == NX_BOMB_MEM) mem_limit_fail(vm);
    else if (k == NX_BOMB_LONG) vm_fail(vm, "Рядок задовгий (понад %d символів)", 1 << 29);
    else vm_fail(vm, "Занадто глибока вкладеність даних (понад %d рівнів) - масив чи мапа містить сам себе?", NX_MAX_DEPTH);
}

/* Вхід з C (nyx_run/nyx_call/nyx_resume): ліміт інструкцій - на зовнішній. */
static void api_enter(NyxVM *vm)
{
    if (vm->api_depth++ == 0) {
        vm->insn_count = 0;
        vm->fatal = false;
        vm->heap.bomb = NX_BOMB_NONE;
    }
}

static int api_leave(NyxVM *vm, int rc)
{
    vm->api_depth--;
    if (rc == NYX_ERR_RUNTIME && vm->fatal) rc = NYX_ERR_LIMIT;
    return rc;
}

/* Ліміти програми перед інструкцією; false - мод зупинено. Окремо від
 * step: без лімітів швидкий шлях - одне читання vm->guard. */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline, cold))
#endif
static bool guard_ok(NyxVM *vm)
{
    if (vm->insn_limit && ++vm->insn_count > vm->insn_limit) {
        char m[256];
        snprintf(m, sizeof m, "мод зупинено: понад %llu інструкцій за один виклик (ліміт програми) - нескінченний цикл?", vm->insn_limit);
        return limit_fail(vm, m);
    }
    if (vm->heap.mem_limit && vm->heap.bytes > vm->heap.mem_limit && !memory_ok(vm)) {
        mem_limit_fail(vm);
        return false;
    }
    return true;
}

static int step(NyxVM *vm)
{
    bool halt = false;
    /* адреса поза кодом (зіпсований .nxb: стрибок чи виклик кудись) - як
     * IndexOutOfRangeException у C#-VM, а не читання чужої пам'яті */
    if ((uint32_t)vm->ip >= (uint32_t)vm->code_len) vm_fail(vm, "Index was outside the bounds of the array.");
    else if ((!vm->guard || guard_ok(vm)) && exec(vm, &halt)) {
        if (vm->yield_pending) coro_suspend(vm);
        return halt ? ST_HALT : ST_OK;
    }
    if (vm->heap.bomb) bomb_fail(vm);
    if (vm->exiting) return ST_ERROR;
    for (;;) {
        /* помилку ліміту try/catch мода не ловить */
        if (!vm->fatal && vm->nhandlers > hfloor(vm)) {
            unwind_to_handler(vm, error_value(vm));
            return ST_OK;
        }
        /* усередині колбека вбудованої функції - помилка спершу виходить з
         * неї (як виняток крізь нативний кадр у C#-VM) */
        if (vm->ncorun == 0 || vm->native_depth != vm->coruns[vm->ncorun - 1].native_base) return ST_ERROR;
        /* корутина помилку не зловила: вона мертва, а помилка летить далі
         * з місця resume (SYNC - до того, хто запустив цикл) */
        if (coro_fail(vm)) return ST_ERROR;
    }
}

bool vm_invoke(NyxVM *vm, Func *f, Val *args, int argc, Val *out)
{
    if (f->native) return call_native_by_name(vm, f->native, args, argc, out);
    if (!func_fresh(vm, f)) return false;
    /* рекурсія крізь колбек (f викликає mapArr(.., f)) росте на стеку C, а
     * не на стеку VM: без межі - переповнення стека й падіння програми
     * (стек потоку на Windows - 1 МБ). Фаза E6. */
    if (vm->native_depth > NX_MAX_NATIVE_DEPTH)
        return vm_fail(vm, "Занадто глибока вкладеність колбеків вбудованих функцій (понад %d) - рекурсія крізь sort/mapArr/filter?", NX_MAX_NATIVE_DEPTH);
    if (!args_ok(vm, f->addr, &argc, true)) return false;
    int32_t saved = vm->ip, target = vm->ncalls, saved_floor = vm->invoke_hfloor;
    if (!push_call(vm, f->addr)) return false;
    /* InvokeFunctionValue бере new Frame() - те саме */
    apply_captured(vm, f);
    for (int i = 0; i < argc; i++) push(vm, args[i]);
    vm->invoke_hfloor = vm->nhandlers;
    while (vm->ncalls > target) {
        int r = step(vm);
        if (r == ST_HALT) break;
        if (r == ST_ERROR) { vm->invoke_hfloor = saved_floor; return false; }
    }
    vm->invoke_hfloor = saved_floor;
    *out = vm->sp > 0 ? vm->stack[--vm->sp] : V_NULL;
    vm->ip = saved;
    return true;
}

/* Виклик функції скрипта з C (nyx_call/nyx_call_value). f - значення-
 * функція або NULL (тоді addr). Помилка не лишає VM у зламаному стані:
 * кадри, стек і обробники повертаються як були. */
int vm_api_call(NyxVM *vm, Func *f, int32_t addr, const Val *args, int argc, Val *out)
{
    if (out) *out = V_NULL;
    /* з функції господаря під час виконання (напр. сервер, що викликає
     * обробник, запущений з верхнього рівня) - можна і до кінця nyx_run */
    if (!vm->ran && vm->native_depth == 0) {
        free(vm->final_error);
        static const char m[] = "спершу nyx_run: функції скрипта викликаються після виконання верхнього рівня";
        vm->final_error = nx_alloc(sizeof m);
        memcpy(vm->final_error, m, sizeof m);
        return NYX_ERR_RUNTIME;
    }
    NxHeap *saved_heap = nx_heap;
    nx_heap = &vm->heap;
    api_enter(vm);
    int32_t saved_ip = vm->ip, saved_sp = vm->sp, saved_nh = vm->nhandlers, target = vm->ncalls;
    bool ok = true;
    Val r = V_NULL;
    if (f && f->native) {
        ok = call_native_by_name(vm, f->native, (Val *)args, argc, &r);
    } else {
        vm->ip = -1;   /* кадр, викликаний з C, - без рядка у traceback */
        /* скрипт -> C -> nyx_call -> скрипт -> ...: кадри на стеку C, як у колбеках */
        ok = vm->native_depth > NX_MAX_NATIVE_DEPTH
            ? vm_fail(vm, "Занадто глибока вкладеність викликів скрипт -> програма -> скрипт (понад %d)", NX_MAX_NATIVE_DEPTH)
            : (!f || func_fresh(vm, f)) && args_ok(vm, f ? f->addr : addr, &argc, true) && push_call(vm, f ? f->addr : addr);
        if (ok) {
            if (f) apply_captured(vm, f);
            for (int i = 0; i < argc; i++) push(vm, args[i]);
            while (vm->ncalls > target) {
                if (NX_GC_ALLOWED(vm) &&
                    (vm->heap.bytes >= vm->heap.next_step_at || vm->heap.stress || vm->heap.full_requested))
                    gc_safepoint(vm);
                int st = step(vm);
                if (st == ST_HALT) break;
                if (st == ST_ERROR) { ok = false; break; }
            }
        }
        if (ok) r = vm->sp > saved_sp ? vm->stack[--vm->sp] : V_NULL;
    }
    if (!ok) {
        SB b;
        sb_init(&b);
        if (!vm->exiting) {
            build_traceback(vm, &b);
            put_where(vm, &b, vm->ip);
            sb_putc8(&b, vm->err_msg ? vm->err_msg : "");
        } else sb_putc8(&b, "скрипт викликав exit()");
        Str *m = sb_done(&b);
        free(vm->final_error);
        vm->final_error = str_to_utf8(m, NULL);
        while (vm->ncalls > target) {
            frame_free(vm, &vm->cur);
            vm->ncalls--;
            vm->cur = vm->calls[vm->ncalls].frame;
        }
    }
    sp_restore(vm, saved_sp);
    vm->nhandlers = saved_nh;
    vm->ip = saved_ip;
    flush_out();
    nx_heap = saved_heap;
    if (!ok) return api_leave(vm, NYX_ERR_RUNTIME);
    if (out) *out = r;
    return api_leave(vm, NYX_OK);
}

/* Глобальна змінна за іменем (nyx_get_global/nyx_set_global). Ключ
 * пошуку тимчасовий (щокадрові виклики не мусять нічого накопичувати);
 * нова змінна отримує постійне ім'я цієї VM. */
Global *global_by_name(NyxVM *vm, const char *name, bool create)
{
    NxHeap *saved = nx_heap;
    GcHdr **so = nx_perm_owner;
    nx_heap = NULL;
    nx_perm_owner = NULL;
    Str *tmp = str_c(name);
    Val idx;
    bool found = dict_get(vm->global_index, strv(tmp), &idx);
    free(HDR(tmp));
    if (!found && create) {
        nx_perm_owner = &vm->perm;
        Str *k = str_c(name);
        if (vm->nglobals == vm->globals_cap) {
            vm->globals_cap = vm->globals_cap ? vm->globals_cap * 2 : 16;
            vm->globals = nx_realloc(vm->globals, (size_t)vm->globals_cap * sizeof(Global));
        }
        int32_t ng = vm->nglobals++;
        vm->globals[ng].name = k;
        vm->globals[ng].val = V_NULL;
        vm->globals[ng].set = false;
        dict_set(vm->global_index, strv(k), intv(ng));
        idx = intv(ng);
        found = true;
    }
    nx_heap = saved;
    nx_perm_owner = so;
    return found ? &vm->globals[as_int_raw(idx)] : NULL;
}

/* ---------- Публічне API ---------- */
NyxVM *nyx_new(void)
{
    NyxVM *vm = nx_alloc(sizeof(NyxVM));
    memset(vm, 0, sizeof *vm);
    vm->stack_cap = 256;
    vm->stack = nx_alloc((size_t)vm->stack_cap * sizeof(Val));
    /* nyx_new можна викликати і з C-функції іншої VM (spawn): поточну купу
     * потоку повертаємо як була */
    NxHeap *saved = nx_heap;
    GcHdr **so = nx_perm_owner;
    nx_heap = NULL;
    nx_perm_owner = &vm->perm;
    vm->global_index = dict_new();     /* постійний: ключі - константи */
    nx_heap = saved;
    nx_perm_owner = so;
    vm->exit_code = -1;
    gc_init(&vm->heap);
    vm->err_val = V_NULL;
    return vm;
}

void nyx_free(NyxVM *vm)
{
    if (!vm) return;
    /* купа програми - уся разом (постійні об'єкти живуть до кінця процесу) */
    for (GcHdr *h = vm->heap.all; h;) {
        GcHdr *n = h->next;
        free_gc_obj(h);
        h = n;
    }
    vm->heap.all = NULL;
    free(vm->heap.gray);
    api_free(vm);
    /* постійні об'єкти цієї VM (константи, імена) і буфери програми */
    for (GcHdr *h = vm->perm; h;) {
        GcHdr *n = h->next;
        free_gc_obj(h);
        h = n;
    }
    free(vm->code);
    free(vm->image);
    free(vm->consts);
    free(vm->funcs);
    free(vm->lines);
    free(vm->files);
    free(vm->filemap);
    free(vm->native_cache);
    free(vm->global_cache);
    free(vm->stack);
    if (vm->cur.slots) frame_free(vm, &vm->cur);
    for (int32_t i = 0; i < vm->ncalls; i++) frame_free(vm, &vm->calls[i].frame);
    free(vm->calls);
    free(vm->handlers);
    free(vm->coruns);
    free(vm->globals);
    if (nx_heap == &vm->heap) nx_heap = NULL;
    free(vm->err_msg);
    free(vm->final_error);
    for (int32_t i = 0; i < vm->slot_pool_n; i++) free(vm->slot_pool[i]);
    free(vm->slot_pool);
    free(vm->slot_pool_cap);
    free(vm);
}

const char *nyx_error(const NyxVM *vm) { return vm->final_error ? vm->final_error : ""; }

void nyx_gc_set_budget(NyxVM *vm, unsigned budget_us) { vm->heap.budget_us = budget_us ? budget_us : 1; }
void nyx_gc_set_stress(NyxVM *vm, int on) { vm->heap.stress = on; }

int nyx_gc_step(NyxVM *vm, unsigned budget_us)
{
    if (vm->native_depth > 0) return 0;   /* не з колбека */
    return gc_step(vm, (uint64_t)(budget_us ? budget_us : 1) * 1000u) ? 1 : 0;
}

void nyx_gc_collect(NyxVM *vm) { if (vm->native_depth == 0) gc_full(vm); else vm->heap.full_requested = true; }

void nyx_gc_info(const NyxVM *vm, NyxGcInfo *out)
{
    const NxHeap *h = &vm->heap;
    out->bytes = h->bytes;
    out->peak_bytes = h->peak_bytes;
    out->cycles = h->cycles;
    out->steps = h->steps;
    out->freed_objects = h->freed_objects;
    out->fallbacks = h->fallbacks;
    out->max_pause_us = (double)h->max_pause_ns / 1000.0;
    out->total_pause_ms = (double)h->total_pause_ns / 1e6;
    out->over_budget = h->over_budget;
    out->assists = h->assists;
}

void nyx_set_alloc_limit(NyxVM *vm, long long max_objects) { vm->alloc_limit = max_objects > 0 ? max_objects : 0; }

void nyx_native_gc_safe(NyxVM *vm)
{
    if (vm->native_depth > 0 && vm->native_safe == vm->native_depth - 1) vm->native_safe++;
}

/* Службові об'єкти верхнього кадру: спільні для всіх VM, лише читання. */
static Opaque o_vm = { OPQ_VM }, o_nat = { OPQ_NATIVES };

static void top_frame(NyxVM *vm)
{
    vm->ip = 0;
    if (vm->cur.slots) frame_free(vm, &vm->cur);   /* повторний запуск після nyx_reload_* */
    vm->cur = frame_new(vm);
    /* як Run(): слоти 0 і 1 верхнього кадру - сама VM і таблиця функцій */
    frame_set(vm, &vm->cur, 0, MKPTR(TAG_OPAQUE, &o_vm));
    frame_set(vm, &vm->cur, 1, MKPTR(TAG_OPAQUE, &o_nat));
}

/* VM воркера (H3.2): як new VirtualMachine(parent, globals) у C# - верхній
 * рівень не виконується, глобальні дає господар, функції вже можна кликати. */
int nyx_ready(NyxVM *vm)
{
    if (!vm->loaded) return NYX_ERR_LOAD;
    NxHeap *saved = nx_heap;
    nx_heap = &vm->heap;
    top_frame(vm);
    nx_heap = saved;
    vm->ran = true;
    return NYX_OK;
}

int nyx_run(NyxVM *vm)
{
    if (!vm->loaded) return NYX_ERR_LOAD;
    nx_heap = &vm->heap;
    top_frame(vm);
    api_enter(vm);
    while (vm->ip < vm->code_len) {
        if (vm->heap.bytes >= vm->heap.next_step_at || vm->heap.stress || vm->heap.full_requested) gc_safepoint(vm);
        int r = step(vm);
        if (r == ST_HALT) break;
        if (r == ST_ERROR) {
            if (vm->exiting) break;
            SB b;
            sb_init(&b);
            build_traceback(vm, &b);
            put_where(vm, &b, vm->ip);
            sb_putc8(&b, vm->err_msg ? vm->err_msg : "");
            Str *m = sb_done(&b);
            free(vm->final_error);
            vm->final_error = str_to_utf8(m, NULL);
            flush_out();
            return api_leave(vm, NYX_ERR_RUNTIME);
        }
    }
    flush_out();
    vm->ran = true;
    return api_leave(vm, NYX_OK);
}

void nyx_allow(NyxVM *vm, unsigned flags) { vm->allow = flags & NYX_ALLOW_ALL; }


void nyx_set_limits(NyxVM *vm, unsigned long long max_instructions, size_t max_memory_bytes)
{
    vm->insn_limit = max_instructions;
    vm->heap.mem_limit = max_memory_bytes;
    vm->guard = max_instructions || max_memory_bytes;
}

/* Код виходу, заданий exit(n) у скрипті; -1 - не викликався. */
int nyx_exit_code(const NyxVM *vm) { return vm->exiting ? vm->exit_code : -1; }
