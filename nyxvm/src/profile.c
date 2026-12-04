/* Простий профайлер nyxvm (Фаза E9): скільки разів викликано кожну функцію
 * скрипта, скільки часу в ній загалом (з викликаними) і власного (без
 * них). Вимкнений коштує одну перевірку на виклик і повернення.
 * Час вбудованих функцій входить у власний час того, хто їх викликав.
 * Помилка, яка розмотала кілька викликів, закриває їх на наступному
 * виклику чи поверненні (час - до того моменту). Корутина - один виклик:
 * час до першого yield; продовження після resume - у власному часі того,
 * хто викликав resume. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "nx.h"

typedef struct { int32_t addr; uint64_t calls, total_ns, self_ns; int32_t active; } ProfFn;
typedef struct { int32_t fn, depth; uint64_t start, child; } ProfFrame;

struct NxProf {
    ProfFn *fns; int32_t nfns, fcap;    /* за зростанням адреси */
    ProfFrame *st; int32_t nst, scap;
    uint64_t t0, t1;                     /* t1 - коли вимкнено (0 - ще працює) */
    char *report;
};

static uint64_t now_ns(void)
{
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}

static int32_t fn_index(struct NxProf *p, int32_t addr)
{
    int32_t lo = 0, hi = p->nfns;
    while (lo < hi) {
        int32_t mid = (lo + hi) / 2;
        if (p->fns[mid].addr < addr) lo = mid + 1; else hi = mid;
    }
    if (lo < p->nfns && p->fns[lo].addr == addr) return lo;
    if (p->nfns == p->fcap) {
        p->fcap = p->fcap ? p->fcap * 2 : 64;
        p->fns = nx_realloc(p->fns, (size_t)p->fcap * sizeof(ProfFn));
    }
    memmove(p->fns + lo + 1, p->fns + lo, (size_t)(p->nfns - lo) * sizeof(ProfFn));
    memset(&p->fns[lo], 0, sizeof(ProfFn));
    p->fns[lo].addr = addr;
    p->nfns++;
    for (int32_t i = 0; i < p->nst; i++) if (p->st[i].fn >= lo) p->st[i].fn++;
    return lo;
}

/* закрити кадр профілю: його час - функції, і як дочірній - батькові */
static void close_top(struct NxProf *p, uint64_t t)
{
    ProfFrame f = p->st[--p->nst];
    uint64_t el = t - f.start;
    ProfFn *fn = &p->fns[f.fn];
    fn->self_ns += el > f.child ? el - f.child : 0;
    if (--fn->active == 0) fn->total_ns += el;   /* рекурсія: загальний - лише зовнішній виклик */
    if (p->nst > 0) p->st[p->nst - 1].child += el;
}

/* кадри, глибші за depth, - залишки розмотаних помилкою викликів */
static void drop_deeper(struct NxProf *p, int32_t depth, uint64_t t)
{
    while (p->nst > 0 && p->st[p->nst - 1].depth > depth) close_top(p, t);
}

void nx_prof_enter(NyxVM *vm, int32_t addr)
{
    struct NxProf *p = vm->prof;
    uint64_t t = now_ns();
    drop_deeper(p, vm->ncalls - 1, t);
    int32_t i = fn_index(p, addr);
    if (p->nst == p->scap) {
        p->scap = p->scap ? p->scap * 2 : 64;
        p->st = nx_realloc(p->st, (size_t)p->scap * sizeof(ProfFrame));
    }
    p->fns[i].calls++;
    p->fns[i].active++;
    p->st[p->nst++] = (ProfFrame){ i, vm->ncalls, t, 0 };
}

void nx_prof_leave(NyxVM *vm)
{
    struct NxProf *p = vm->prof;
    uint64_t t = now_ns();
    drop_deeper(p, vm->ncalls, t);
    if (p->nst > 0 && p->st[p->nst - 1].depth == vm->ncalls) close_top(p, t);
}

void nx_prof_sync(NyxVM *vm, int32_t depth)
{
    drop_deeper(vm->prof, depth, now_ns());
}

static void prof_destroy(struct NxProf *p)
{
    if (!p) return;
    free(p->fns);
    free(p->st);
    free(p->report);
    free(p);
}

void nx_prof_free(NyxVM *vm)
{
    if (vm->prof_data != vm->prof) prof_destroy(vm->prof_data);
    prof_destroy(vm->prof);
    vm->prof = vm->prof_data = NULL;
}

void nyx_profile(NyxVM *vm, int on)
{
    if (on) {
        nx_prof_free(vm);
        struct NxProf *p = nx_alloc(sizeof *p);
        memset(p, 0, sizeof *p);
        p->t0 = now_ns();
        vm->prof = vm->prof_data = p;
    } else if (vm->prof) {
        struct NxProf *p = vm->prof;
        uint64_t t = now_ns();
        while (p->nst > 0) close_top(p, t);
        p->t1 = t;
        vm->prof = NULL;
    }
}

static int by_self(const void *a, const void *b)
{
    const ProfFn *x = a, *y = b;
    if (x->self_ns != y->self_ns) return x->self_ns < y->self_ns ? 1 : -1;
    return x->addr < y->addr ? -1 : x->addr > y->addr;
}

static void put(char **buf, size_t *len, size_t *cap, const char *s)
{
    size_t n = strlen(s);
    if (*len + n + 1 > *cap) {
        while (*len + n + 1 > *cap) *cap = *cap ? *cap * 2 : 1024;
        *buf = nx_realloc(*buf, *cap);
    }
    memcpy(*buf + *len, s, n + 1);
    *len += n;
}

const char *nyx_profile_report(NyxVM *vm)
{
    struct NxProf *p = vm->prof_data;
    if (!p) return "профайлер не вмикали (nyx_profile(vm, 1))";
    uint64_t t = p->t1 ? p->t1 : now_ns();
    ProfFn *s = nx_alloc((size_t)(p->nfns ? p->nfns : 1) * sizeof(ProfFn));
    memcpy(s, p->fns, (size_t)p->nfns * sizeof(ProfFn));
    /* незакриті виклики (профайлер ще працює) - до цієї миті */
    for (int32_t i = p->nst - 1; i >= 0; i--) {
        uint64_t el = t - p->st[i].start;
        s[p->st[i].fn].self_ns += el > p->st[i].child ? el - p->st[i].child : 0;
        bool outer = true;   /* рекурсія: загальний - лише зовнішній виклик */
        for (int32_t j = 0; j < i; j++) if (p->st[j].fn == p->st[i].fn) { outer = false; break; }
        if (outer) s[p->st[i].fn].total_ns += el;
    }
    qsort(s, (size_t)p->nfns, sizeof(ProfFn), by_self);
    char *buf = NULL, line[512];
    size_t len = 0, cap = 0;
    snprintf(line, sizeof line, "Профіль: %.3f мс, функцій %d (власний - без викликаних функцій скрипта)\n",
             (double)(t - p->t0) / 1e6, (int)p->nfns);
    put(&buf, &len, &cap, line);
    put(&buf, &len, &cap, "  власний, мс   усього, мс     викликів  функція\n");
    for (int32_t i = 0; i < p->nfns; i++) {
        Str *nm = nx_function_name_at(vm, s[i].addr);
        bool exact = false;
        for (int32_t k = 0; k < vm->nfuncs; k++)
            if (vm->funcs[k].addr == s[i].addr) { nm = vm->funcs[k].name; exact = true; break; }
        char *n8 = NULL, nb[64];
        if (exact && nm) n8 = str_to_utf8(nm, NULL);
        else { snprintf(nb, sizeof nb, "<лямбда, рядок %d>", nx_line_at(vm, s[i].addr)); }
        snprintf(line, sizeof line, "  %12.3f %12.3f %12llu  %s\n", (double)s[i].self_ns / 1e6,
                 (double)s[i].total_ns / 1e6, (unsigned long long)s[i].calls, n8 ? n8 : nb);
        free(n8);
        put(&buf, &len, &cap, line);
    }
    free(s);
    free(p->report);
    p->report = buf;
    return buf;
}
