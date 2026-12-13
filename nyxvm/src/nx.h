/* Внутрішній заголовок nyxvm: значення, об'єкти, стан VM. */
#ifndef NX_INTERNAL_H
#define NX_INTERNAL_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdio.h>
#include "../include/nyxvm.h"

/* ---------- Значення: 64 біти, NaN-boxing ----------
 * Звичайний double - число. NaN усередині VM завжди канонічний
 * (0x7FF8...), тож верхні 16 біт 0xFFF9..0xFFFF вільні під теги
 * (той самий розподіл, що в ARM64-бекенді, Фаза A2):
 *   FFF9 - особливі: null 0, false 1, true 2, «незаданий слот» 3;
 *          int32 = біт 32 + значення (лише 0 з `var x` / незаданої змінної -
 *          у C#-VM це окремий тип int, і він видний: ключ мапи 0 != 0.0)
 *   FFFA рядок, FFFB масив, FFFC мапа, FFFD функція, FFFE структура
 *   (словник рядок -> значення), FFFF непрозорий об'єкт.
 */
typedef uint64_t Val;

#define TAG_SPECIAL 0xFFF9u
#define TAG_STR     0xFFFAu
#define TAG_ARR     0xFFFBu
#define TAG_MAP     0xFFFCu
#define TAG_FUNC    0xFFFDu
#define TAG_DICT    0xFFFEu
#define TAG_OPAQUE  0xFFFFu

#define V_NULL   ((Val)0xFFF9000000000000ull)
#define V_FALSE  (V_NULL | 1u)
#define V_TRUE   (V_NULL | 2u)
#define V_UNSET  (V_NULL | 3u)
#define V_INTBIT ((Val)1u << 32)
#define CANON_NAN ((Val)0x7FF8000000000000ull)

#define VTAG(v) ((unsigned)((v) >> 48))
#define IS_DOUBLE(v) (VTAG(v) < TAG_SPECIAL)
#define IS_INT(v) (VTAG(v) == TAG_SPECIAL && ((v) & V_INTBIT))
#define IS_BOOL(v) ((v) == V_TRUE || (v) == V_FALSE)
#define IS_NULL(v) ((v) == V_NULL)
#define IS_STR(v) (VTAG(v) == TAG_STR)
#define IS_ARR(v) (VTAG(v) == TAG_ARR)
#define IS_MAP(v) (VTAG(v) == TAG_MAP)
#define IS_FUNC(v) (VTAG(v) == TAG_FUNC)
#define IS_DICT(v) (VTAG(v) == TAG_DICT)
#define IS_OPAQUE(v) (VTAG(v) == TAG_OPAQUE)
#define IS_NUMBER(v) (IS_DOUBLE(v) || IS_INT(v))
#define PTR(v) ((void *)(uintptr_t)((v) & 0x0000FFFFFFFFFFFFull))
#define MKPTR(tag, p) (((Val)(tag) << 48) | ((Val)(uintptr_t)(p) & 0x0000FFFFFFFFFFFFull))
#define BOOLV(b) ((b) ? V_TRUE : V_FALSE)

Val num(double d);
double as_double_raw(Val v); /* лише для IS_DOUBLE */
static inline Val intv(int32_t i) { return V_NULL | V_INTBIT | (uint32_t)i; }
static inline int32_t as_int_raw(Val v) { return (int32_t)(uint32_t)v; }

/* ---------- Об'єкти ---------- */
typedef struct Str {
    int32_t len;          /* у UTF-16 одиницях - як string.Length у C# */
    uint32_t hash;        /* 0 - ще не пораховано */
    uint16_t s[];
} Str;

typedef struct Arr {
    int32_t len, cap;
    Val *items;
} Arr;

/* Словник з порядком обходу точнісінько як у .NET Dictionary: записи в
 * масиві за порядком додавання, видалені - у LIFO-список вільних, і
 * наступне додавання займає останній звільнений запис. Від цього залежить
 * вивід mapKeys/print(мапа)/toJson. Мапа (ключ - будь-яке значення) і
 * структура (ключ - рядок) - той самий тип. */
typedef struct DEnt {
    Val key, val;
    uint32_t hash;
    int32_t next;         /* наступний у кошику; для вільних - наступний вільний */
} DEnt;

typedef struct Dict {
    int32_t *buckets;     /* індекс+1, 0 - порожньо */
    DEnt *ents;
    int32_t count;        /* скільки записів використано в ents (з вільними) */
    int32_t cap;
    int32_t free_list;    /* -1 - нема */
    int32_t free_count;
} Dict;

typedef struct Func {
    Str *name;            /* своя функція (адреса валідна) */
    Str *native;          /* посилання на вбудовану */
    int32_t addr;
    int32_t ncap;         /* захоплені значення лямбди (слот -> значення) */
    int32_t *cap_slots;
    Val *cap_vals;
    uint32_t gen;         /* версія коду (Фаза E7): після перезавантаження адреса стара */
} Func;

enum { OPQ_VM = 1, OPQ_NATIVES = 2, OPQ_HOST = 3, OPQ_CORO = 4 };
typedef struct Opaque { int kind; } Opaque;

/* C-функція господаря (Фаза E4, api.c) */
/* waits - може чекати (мережа, процеси, сон...): перед викликом скинути буфер print (12.12, host_waits) */
typedef struct HostFn { Str *name; int arity; NyxCFunction fn; void *ud; int waits; } HostFn;
struct NyxClass {
    struct NyxVM *vm;
    Str *name;
    void (*finalize)(void *ptr, void *ud);
    void (*share)(void *ptr, void *ud);   /* nyx_class_shareable: +1 посилання (H3.2) */
    void *ud;
    HostFn *methods; int nmethods, cap;
};
/* Об'єкт програми: TAG_OPAQUE з kind = OPQ_HOST, живе в купі (GT_HOST). */
typedef struct HostObj { int kind; struct NyxClass *cls; void *ptr; } HostObj;
static inline bool is_host_obj(uint64_t v);

/* ---------- Пам'ять ---------- */
void *nx_alloc(size_t n);
void *nx_realloc(void *p, size_t n);

/* ---------- Збирач сміття (Фаза E3, gc.c) ----------
 * Перед кожним об'єктом мови (рядок, масив, словник, функція) - заголовок.
 * Інкрементальний трикольоровий збирач з двома «білими» (як у Lua):
 * після маркування білі міняються місцями, і вимітання звільняє лише
 * «старий білий» - нові об'єкти під час вимітання не чіпає.
 * Збирач працює ЛИШЕ на безпечних точках - між інструкціями, коли на
 * C-стеку нема вбудованої функції (vm->native_depth == 0): тоді всі живі
 * значення - у коренях VM (стек, кадри, глобальні, константи), і жодне не
 * ховається в локальній змінній C. */
enum { GT_STR = 1, GT_ARR, GT_DICT, GT_FUNC, GT_HOST, GT_CORO };
enum { C_WHITE0 = 0, C_WHITE1 = 1, C_GRAY = 2, C_BLACK = 3, C_PERM = 4 };
enum { GCS_PAUSE = 0, GCS_MARK, GCS_SWEEP };

typedef struct GcHdr {
    struct GcHdr *next;   /* список усіх об'єктів купи */
    uint8_t type, color;
} GcHdr;
#define HDR(p) (((GcHdr *)(void *)(p)) - 1)

typedef struct GrayEnt { GcHdr *h; int32_t pos; } GrayEnt;

typedef struct NxHeap {
    GcHdr *all;
    GcHdr **sweep_at;     /* яке посилання вимітається далі */
    size_t bytes, threshold, next_step_at, peak_bytes;
    int state;
    uint8_t white;        /* поточний білий */
    GrayEnt *gray; int32_t ngray, gray_cap;
    bool full_requested;
    uint32_t budget_us;   /* бюджет одного кроку (мікросекунди) */
    int stress;           /* NX_GC_STRESS: повний цикл на кожній безпечній точці */
    /* статистика */
    uint64_t cycles, steps, freed_objects, fallbacks;
    uint64_t max_pause_ns, total_pause_ns;
    uint64_t over_budget;  /* кроків із бюджетом, що вийшли за нього */
    bool trace;            /* NX_GC_TRACE: купа після кожного циклу -> stderr */
    /* допомога збирачу (assist): виділення роблять борг роботи */
    uint64_t alloc_total;  /* усього виділено байтів (лише росте) */
    uint64_t alloc_mark;   /* alloc_total на момент останнього кроку */
    uint64_t cycle_alloc0; /* alloc_total на початку циклу */
    uint64_t assists;      /* кроків, що вийшли за бюджет, сплачуючи борг */
    /* пісочниця (Фаза E6) */
    size_t mem_limit;      /* 0 - без ліміту */
    int bomb;              /* NX_BOMB_*: вбудована функція впоролась із запобіжником */
} NxHeap;
/* Запобіжники всередині вбудованих функцій: рядок не росте понад ліміт,
 * друк/JSON не заходять глибше NX_MAX_DEPTH. VM перевіряє після інструкції. */
enum { NX_BOMB_NONE = 0, NX_BOMB_MEM, NX_BOMB_LONG, NX_BOMB_DEEP };
#define NX_MAX_DEPTH 2000
#define NX_MAX_NATIVE_DEPTH 200   /* вкладені колбеки (vm_invoke): кожен - кадри на стеку C */

/* Стан «поточної VM» - свій у кожного потоку (H3.2): кілька VM можуть
 * виконуватись у різних потоках одночасно, кожна - лише в одному потоці за
 * раз. Спільного змінного стану між VM немає (див. NX_TLS). */
#if defined(_MSC_VER) && !defined(__clang__)
#define NX_TLS __declspec(thread)
#else
#define NX_TLS _Thread_local
#endif
/* Купа, у яку йдуть нові об'єкти; NULL - постійні (константи програми,
 * статичні рядки): без заголовка в списку, збирач їх не чіпає. */
extern NX_TLS NxHeap *nx_heap;
/* Куди записувати постійні об'єкти (константи, імена) - список VM, що їх
 * звільняє nyx_free; NULL - назавжди (статичні службові рядки). */
extern NX_TLS GcHdr **nx_perm_owner;
void *gc_new(int type, size_t size);
void gc_account(void *obj, long long delta);  /* зміна розміру буферів */
void gc_mark_val(Val v);
static inline void gc_barrier(void *parent, Val v)
{
    if (nx_heap && nx_heap->state == GCS_MARK && HDR(parent)->color == C_BLACK) gc_mark_val(v);
}
static inline void gc_barrier_n(void *parent, const Val *v, int32_t n)
{
    if (nx_heap && nx_heap->state == GCS_MARK && HDR(parent)->color == C_BLACK)
        for (int32_t i = 0; i < n; i++) gc_mark_val(v[i]);
}
struct NyxVM;
void gc_init(NxHeap *h);
void gc_safepoint(struct NyxVM *vm);          /* крок, якщо назбирався борг */
void gc_full(struct NyxVM *vm);
void free_gc_obj(GcHdr *h);
bool gc_step(struct NyxVM *vm, uint64_t budget_ns); /* true - цикл завершився */

/* ---------- Рядки ---------- */
Str *str_new(int32_t len);
Str *str_from_utf16(const uint16_t *s, int32_t len);
Str *str_from_utf8(const char *s, size_t n);
Str *nx_decode_text(const char *d, size_t n);   /* як File.ReadAllText: BOM UTF-8/UTF-16 */
bool nx_is_regular_file(const char *p);
FILE *nx_fopen(const char *path, const char *mode);   /* шлях UTF-8 і на Windows */
int nx_remove(const char *path);
bool nx_read_all(const char *p, char **data, size_t *len);   /* data - nx_alloc, звільняти free */
int str_cmp_cp(const Str *a, const Str *b);   /* < > рядків: за кодпоінтами */
Str *str_c(const char *s);                 /* з UTF-8 C-рядка */
Str *str_concat(Str *a, Str *b);
bool str_eq(const Str *a, const Str *b);
uint32_t str_hash(Str *s);
int str_cmp_ordinal(const Str *a, const Str *b);
char *str_to_utf8(const Str *s, size_t *out_len); /* nx_alloc, з нулем у кінці */
bool str_eq_c(const Str *s, const char *ascii);
static inline Val strv(Str *s) { return MKPTR(TAG_STR, s); }
#define AS_STR(v) ((Str *)PTR(v))
#define AS_ARR(v) ((Arr *)PTR(v))
#define AS_DICT(v) ((Dict *)PTR(v))
#define AS_FUNC(v) ((Func *)PTR(v))

/* Будівник рядка UTF-16. */
typedef struct SB { uint16_t *s; int32_t len, cap; bool over; } SB;  /* over - запобіжник не дав рости (Фаза E6) */
void sb_init(SB *b);
void sb_putc(SB *b, uint16_t c);
void sb_puts16(SB *b, const uint16_t *s, int32_t n);
void sb_putstr(SB *b, const Str *s);
void sb_putc8(SB *b, const char *ascii);  /* ASCII/UTF-8 */
Str *sb_done(SB *b);

/* ---------- Масиви, словники ---------- */
Arr *arr_new(int32_t cap);
void arr_push(Arr *a, Val v);
static inline Val arrv(Arr *a) { return MKPTR(TAG_ARR, a); }

Dict *dict_new(void);
bool dict_get(Dict *d, Val key, Val *out);
bool dict_get_c(Dict *d, const char *ascii, Val *out);   /* ASCII-ключ без створення рядка */
void dict_set(Dict *d, Val key, Val val);
bool dict_remove(Dict *d, Val key);
int32_t dict_size(const Dict *d);
/* Обхід: for (i = 0; i < d->count; i++) if (dict_live(d, i)) ... */
static inline bool dict_live(const Dict *d, int32_t i) { return d->ents[i].next >= -1; }

/* ---------- Форматування й перетворення (як у C#-VM) ---------- */
Str *fmt_double(double d);                 /* double.ToString() .NET */
void sb_double(SB *b, double d);
Str *format_value(Val v);                  /* FormatValue: print/toString/join/+ */
void sb_format_value(SB *b, Val v);
Str *net_to_string(Val v);                 /* object.ToString() (null -> NULL) */
const char *net_type_name(Val v);          /* System.Double, ... для повідомлень */
bool values_equal(Val a, Val b);           /* EQ/NEQ */
bool parse_net_double(const Str *s, double *out); /* double.Parse(Invariant) */

/* ---------- VM ---------- */
typedef struct Frame {
    Val *slots;
    int32_t cap, used;
} Frame;

typedef struct CallRec { int32_t ret_ip; Frame frame; } CallRec;

typedef struct Handler {
    int32_t catch_addr, var_slot, stack_depth, call_depth;
} Handler;

/* Корутина (Фаза E5): TAG_OPAQUE з kind = OPQ_CORO, живе в купі (GT_CORO).
 * Поки призупинена - тут її шматок стану VM: значення стека, записи
 * викликів (адреса повернення + кадр того, хто викликав), поточний кадр,
 * обробники try (глибини - відносно основи). Поки виконується - усе це на
 * стеках VM, а тут порожньо. */
enum { CO_NEW = 0, CO_SUSP, CO_RUN, CO_DEAD };
typedef struct Coro {
    int kind;                  /* OPQ_CORO - як у Opaque */
    int state;
    Func *fn;
    Val *args; int32_t nargs;
    int32_t ip;
    Val *stack; int32_t nstack;
    CallRec *calls; int32_t ncalls;
    Frame cur; bool has_cur;
    Handler *handlers; int32_t nhandlers;
    double wait_left;          /* wait(сек): скільки ще чекати */
    uint32_t gen;              /* версія коду, у якій корутина почала виконуватись */
    struct NyxVM *vm;          /* чия: кадри повертаються в її пул (збирач звільняє без vm) */
} Coro;

/* Корутина, що зараз виконується (вкладені resume - стек). INLINE: resume
 * з байткоду - корутина виконується прямо в головному циклі (працює й
 * збирач), результат іде на стек. SYNC: resume з C чи з колбека - свій
 * цикл, результат у vm->co_out. */
enum { CORUN_INLINE = 0, CORUN_SYNC = 1 };
typedef struct CoRun {
    Coro *co;
    int32_t base_calls, base_sp, hfloor;  /* обробники нижче hfloor - зовнішні, корутина їх не бачить */
    int native_base;                      /* native_depth, на якій виконується тіло */
    int mode;
} CoRun;

static inline Coro *as_coro(uint64_t v)
{
    return (VTAG(v) == TAG_OPAQUE && ((Opaque *)PTR(v))->kind == OPQ_CORO) ? (Coro *)PTR(v) : NULL;
}

typedef struct FuncAddr { Str *name; int32_t addr; } FuncAddr;
typedef struct LineEnt { int32_t off, line; } LineEnt;

typedef struct NyxVM NyxVM;
typedef bool (*NativeFn)(NyxVM *vm, Val *args, int argc, Val *out);

typedef struct Global { Str *name; Val val; bool set; } Global;

/* Збирач можна запускати: немає C-кадрів, або всі вони оголосили, що їхні
 * значення закріплені (nyx_native_gc_safe). */
#define NX_GC_ALLOWED(vm) ((vm)->native_depth == (vm)->native_safe)

struct NyxVM {
    /* програма */
    uint8_t *code; int32_t code_len;
    Val *consts; int32_t nconsts;
    FuncAddr *funcs; int32_t nfuncs;
    Dict *func_index;          /* ім'я -> адреса (intv) */
    LineEnt *lines; int32_t nlines;
    Str **files; int32_t nfiles;           /* 1.2: [0] - вхідний файл (Фаза E9) */
    LineEnt *filemap; int32_t nfilemap;    /* off -> номер файлу (поле line) */
    NativeFn *native_cache;    /* за номером константи-імені */
    int32_t *global_cache;     /* за номером константи-імені: індекс+1 у globals */
    bool loaded;

    /* стан виконання */
    int32_t ip;
    Val *stack; int32_t sp, stack_cap;
    Frame cur;
    CallRec *calls; int32_t ncalls, calls_cap;
    /* слоти кадрів: пул вільних масивів (свій у кожної VM - nyx_free його
     * звільняє) і скільки байт слотів VM тримає зараз (для ліміту пам'яті) */
    Val **slot_pool; int32_t *slot_pool_cap; int32_t slot_pool_n, slot_pool_max;
    size_t frame_bytes;
    Handler *handlers; int32_t nhandlers, handlers_cap;
    Global *globals; int32_t nglobals, globals_cap;
    Dict *global_index;        /* ім'я -> intv(індекс) */

    /* помилка: або текст (внутрішня помилка VM), або кинуте значення */
    bool err_is_throw;
    Val err_val;
    char *err_msg;             /* UTF-8 */
    char *final_error;         /* для nyx_error */
    int exit_code;             /* exit(n) зі скрипта: >= 0 */
    bool exiting;

    /* облік виділень (NxGc) */
    long long allocated, since_check, alloc_limit;

    NxHeap heap;
    int native_depth;          /* > 0 - всередині вбудованої функції */
    int native_safe;           /* скільки з них (знизу) - nyx_native_gc_safe: збирач можна */

    /* вбудовування (Фаза E4, api.c) */
    HostFn *hostfns; int32_t nhost, host_cap;
    Dict *host_index;          /* ім'я -> intv(індекс у hostfns), постійний */
    int32_t *host_cache;       /* за номером константи-імені: індекс+1 */
    struct ExternEnt { Str *name; int32_t arity; } *externs; int32_t nexterns;
    struct NyxClass **classes; int32_t nclasses, classes_cap;
    Val *pins; int32_t npins, pins_cap, pin_free;
    char *tostr_buf;
    struct NxProf *prof;       /* профайлер (Фаза E9), NULL - вимкнено */
    struct NxProf *prof_data;  /* останні дані (лишаються після вимкнення) */
    char *raise_msg;
    GcHdr *perm;               /* постійні об'єкти цієї VM */
    bool ran;                  /* nyx_run уже виконався */
    uint8_t *image; size_t image_len;   /* копія завантаженого .nxb (H3.2: та сама програма у VM воркера) */

    /* корутини (Фаза E5) */
    CoRun *coruns; int32_t ncorun, corun_cap;
    bool yield_pending;        /* yield/wait викликано - призупинити після інструкції */
    Val yield_val, co_out;
    bool direct_call;          /* вбудовану функцію викликав сам CALL_NATIVE (не колбек) */
    bool skip_push;            /* resume (INLINE): CALL_NATIVE не кладе результат */

    /* пісочниця (Фаза E6) */
    unsigned allow;            /* NYX_ALLOW_*: що програма дала моду */
    unsigned long long insn_limit, insn_count;
    bool fatal;                /* помилка ліміту: try/catch її не ловить */
    bool guard;                /* є хоч один ліміт - step перевіряє перед інструкцією */
    uint32_t gen;              /* версія коду: +1 на кожне nyx_reload_* (Фаза E7) */
    int api_depth;             /* вкладеність входів з C (ліміт інструкцій - на зовнішній) */
    int32_t invoke_hfloor;     /* обробники try нижче - поза поточним колбеком (vm_invoke) */
    bool stdin_ended;          /* readLine/readInt не отримав жодного байта - кінець вводу (stdinEnded()) */
};

static inline bool is_host_obj(uint64_t v)
{
    return VTAG(v) == TAG_OPAQUE && ((Opaque *)PTR(v))->kind == OPQ_HOST;
}

/* api.c: функція господаря за іменем (NULL - нема) і її виклик */
HostFn *host_find(NyxVM *vm, Str *name);
/* vm.c: корутини (Фаза E5) */
bool n_coroutine(NyxVM *vm, Val *args, int argc, Val *out);
bool n_resume(NyxVM *vm, Val *args, int argc, Val *out);
bool n_yield(NyxVM *vm, Val *args, int argc, Val *out);
bool n_wait(NyxVM *vm, Val *args, int argc, Val *out);
bool n_coDone(NyxVM *vm, Val *args, int argc, Val *out);
void coro_free_parts(Coro *co);       /* для збирача: звільнити буфери й кадри */
Coro *coro_new(NyxVM *vm, Func *fn, const Val *args, int32_t nargs);
int vm_api_resume(NyxVM *vm, Coro *co, Val in, Val *out);
void gc_regray(void *obj);            /* gc.c: чорний об'єкт знову сірий (змінився цілком) */
bool vm_allowed(NyxVM *vm, unsigned flag, const char *fn);   /* пісочниця: false + помилка */
bool func_fresh(NyxVM *vm, Func *f);                          /* E7: адреса з поточної версії коду */
bool host_call(NyxVM *vm, HostFn *h, Val *args, int argc, Val *out);
bool host_method(NyxVM *vm, Val obj, Str *mname, Val *args, int argc, Val *out);
bool check_externs(NyxVM *vm);   /* false - vm->final_error */
int vm_api_call(NyxVM *vm, Func *f, int32_t addr, const Val *args, int argc, Val *out);
Global *global_by_name(NyxVM *vm, const char *name, bool create);
void api_free(NyxVM *vm);

/* Помилки: функції повертають false, текст - у vm->err_msg. */
bool vm_fail(NyxVM *vm, const char *fmt, ...);
bool vm_fail_cast(NyxVM *vm, Val v, const char *target);
bool to_double(NyxVM *vm, Val v, double *out);  /* Convert.ToDouble */
bool to_bool(NyxVM *vm, Val v, bool *out);      /* Convert.ToBoolean */
bool trunc_to_int(NyxVM *vm, Val v, int32_t *out);
int32_t sat_int(double d);                      /* (int)double у .NET 9+ */
int32_t wrap_i32(double d);                     /* бітові операції: за модулем 2^32 */
double to_int_d(double d);                      /* toInt: відкинути дріб, межа int64 */
Val to_int_val(double d);
bool record_alloc(NyxVM *vm);
bool vm_invoke(NyxVM *vm, Func *f, Val *args, int argc, Val *out);

/* Math.Max / Math.Min у .NET Core 3+ (NaN і -0.0 - як там) */
static inline double net_max(double a, double b)
{
    if (a != b) { if (a == a) return b < a ? a : b; return a; }
    return (b == 0 && 1 / b < 0) ? a : b;
}
static inline double net_min(double a, double b)
{
    if (a != b) { if (a == a) return a < b ? a : b; return a; }
    return (a == 0 && 1 / a < 0) ? a : b;
}

/* Кінець рядка print - як Environment.NewLine у .NET. Лише він; \n усередині
 * тексту пишеться як є, тож stdout має бути в двійковому режимі
 * (на Windows це робить tools/nyxvm_main.c; для господаря - E4). */
#ifdef _WIN32
#define NX_NEWLINE "\r\n"
#else
#define NX_NEWLINE "\n"
#endif

/* Вбудовані функції */
NativeFn find_native(const Str *name);
void write_out(const char *s, size_t n);
void write_out_str(const Str *s);
void flush_out(void);

/* Профайлер (profile.c, Фаза E9) */
void nx_prof_enter(NyxVM *vm, int32_t addr);
void nx_prof_leave(NyxVM *vm);
void nx_prof_sync(NyxVM *vm, int32_t depth);   /* закрити кадри, глибші за depth */
void nx_prof_free(NyxVM *vm);
Str *nx_function_name_at(NyxVM *vm, int32_t ip);
int nx_line_at(NyxVM *vm, int32_t ip);

#endif
