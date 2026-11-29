/* Збирач сміття nyxvm (Фаза E3): інкрементальний трикольоровий
 * mark-sweep з двома «білими» і бюджетом часу на крок.
 *
 *   PAUSE  - нічого не робить, доки купа не виросте до порогу;
 *   MARK   - корені сірі, далі сірі об'єкти чорніють частинами (великий
 *            масив/словник - теж частинами, з запам'ятаною позицією);
 *            бар'єр запису: біле значення, покладене в ЧОРНИЙ об'єкт,
 *            сіріє (gc_barrier);
 *   атомарний крок - корені ще раз (стек і кадри не мають бар'єра),
 *            досушити сірі, поміняти білі;
 *   SWEEP  - частинами звільнити «старий білий», решту перефарбувати в
 *            поточний білий.
 * Простий (неінкрементальний) mark-sweep - той самий цикл одним кроком
 * (gc_full). */
#include "nx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

NxHeap *nx_heap;
GcHdr **nx_perm_owner;

#define MIN_THRESHOLD ((size_t)1 << 20)   /* 1 МБ */
#define STEP_BYTES ((size_t)64 << 10)     /* крок - після кожних 64 КБ виділень */
#define CHUNK 64                          /* скільки елементів масиву за раз */

static uint64_t now_ns(void)
{
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

void gc_init(NxHeap *h)
{
    memset(h, 0, sizeof *h);
    h->threshold = MIN_THRESHOLD;
    h->next_step_at = MIN_THRESHOLD;
    h->budget_us = 1000;
    const char *t = getenv("NX_GC_TRACE");
    h->trace = t && *t == '1';
}

void *gc_new(int type, size_t size)
{
    GcHdr *h = nx_alloc(sizeof(GcHdr) + size);
    h->type = (uint8_t)type;
    if (nx_heap) {
        /* під час маркування новий об'єкт одразу чорний: цей цикл його не
         * збере, а атомарний крок не мусить шукати нових - фаза скінченна */
        h->color = nx_heap->state == GCS_MARK ? C_BLACK : nx_heap->white;
        h->next = nx_heap->all;
        nx_heap->all = h;
        nx_heap->bytes += sizeof(GcHdr) + size;
        nx_heap->alloc_total += sizeof(GcHdr) + size;
        if (nx_heap->bytes > nx_heap->peak_bytes) nx_heap->peak_bytes = nx_heap->bytes;
    } else {
        h->color = C_PERM;
        if (nx_perm_owner) { h->next = *nx_perm_owner; *nx_perm_owner = h; }
        else h->next = NULL;
    }
    return h + 1;
}

void gc_account(void *obj, long long delta)
{
    if (!nx_heap || HDR(obj)->color == C_PERM) return;
    nx_heap->bytes = (size_t)((long long)nx_heap->bytes + delta);
    if (delta > 0) nx_heap->alloc_total += (uint64_t)delta;
    if (nx_heap->bytes > nx_heap->peak_bytes) nx_heap->peak_bytes = nx_heap->bytes;
}

static size_t obj_size(GcHdr *h)
{
    void *p = h + 1;
    switch (h->type) {
    case GT_STR: return sizeof(GcHdr) + sizeof(Str) + (size_t)((Str *)p)->len * 2;
    case GT_ARR: return sizeof(GcHdr) + sizeof(Arr) + (size_t)((Arr *)p)->cap * sizeof(Val);
    case GT_DICT: {
        Dict *d = p;
        return sizeof(GcHdr) + sizeof(Dict) + (size_t)d->cap * (sizeof(DEnt) + sizeof(int32_t));
    }
    case GT_FUNC: return sizeof(GcHdr) + sizeof(Func) + (size_t)((Func *)p)->ncap * (sizeof(Val) + sizeof(int32_t));
    case GT_HOST: return sizeof(GcHdr) + sizeof(HostObj);
    case GT_CORO: {
        Coro *c = p;
        return sizeof(GcHdr) + sizeof(Coro) + (size_t)(c->nargs + c->nstack) * sizeof(Val)
             + (size_t)c->ncalls * sizeof(CallRec) + (size_t)c->nhandlers * sizeof(Handler);
    }
    }
    return sizeof(GcHdr);
}

void free_gc_obj(GcHdr *h);
void free_gc_obj(GcHdr *h)
{
    void *p = h + 1;
    switch (h->type) {
    case GT_ARR: free(((Arr *)p)->items); break;
    case GT_DICT: free(((Dict *)p)->ents); free(((Dict *)p)->buckets); break;
    case GT_FUNC: free(((Func *)p)->cap_slots); free(((Func *)p)->cap_vals); break;
    case GT_HOST: {
        HostObj *o = p;
        if (o->cls && o->cls->finalize) o->cls->finalize(o->ptr, o->cls->ud);
        break;
    }
    case GT_CORO: coro_free_parts(p); break;
    }
    free(h);
}

/* ---------- Маркування ---------- */
static void gray_push(NxHeap *hp, GcHdr *h, int32_t pos)
{
    if (hp->ngray == hp->gray_cap) {
        hp->gray_cap = hp->gray_cap ? hp->gray_cap * 2 : 256;
        hp->gray = nx_realloc(hp->gray, (size_t)hp->gray_cap * sizeof(GrayEnt));
    }
    hp->gray[hp->ngray].h = h;
    hp->gray[hp->ngray].pos = pos;
    hp->ngray++;
}

static void mark_hdr(GcHdr *h)
{
    if (h->color > C_WHITE1) return;   /* сірий, чорний або постійний */
    /* рядок і об'єкт програми дітей не мають - одразу чорні, без сірого
     * стека (інакше мільйон рядків = мегабайти realloc-ів стека посеред кроку) */
    if (h->type == GT_STR || h->type == GT_HOST) { h->color = C_BLACK; return; }
    h->color = C_GRAY;
    gray_push(nx_heap, h, 0);
}

static void mark_str(Str *s) { if (s) mark_hdr(HDR(s)); }

void gc_mark_val(Val v)
{
    switch (VTAG(v)) {
    case TAG_STR: case TAG_ARR: case TAG_MAP: case TAG_FUNC: case TAG_DICT:
        mark_hdr(HDR(PTR(v)));
        break;
    case TAG_OPAQUE:   /* статичні VM/таблиця функцій - без заголовка */
        if (((Opaque *)PTR(v))->kind == OPQ_HOST || ((Opaque *)PTR(v))->kind == OPQ_CORO) mark_hdr(HDR(PTR(v)));
        break;
    default: break;
    }
}

/* Зачорнити один сірий запис; повертає виконану роботу в байтах
 * (скільки пам'яті проскановано) - у тих самих одиницях, що й борг. */
static void coro_mark_frame(const Frame *f)
{
    for (int32_t i = 0; i < f->used && i < f->cap; i++) gc_mark_val(f->slots[i]);
}

/* Об'єкт змінився цілком (корутина зберегла в себе стан VM): якщо вже
 * чорний посеред маркування - знову сірий, щоб збирач проглянув заново. */
void gc_regray(void *obj)
{
    GcHdr *h = HDR(obj);
    if (nx_heap && nx_heap->state == GCS_MARK && h->color == C_BLACK) {
        h->color = C_GRAY;
        gray_push(nx_heap, h, 0);
    }
}

static size_t blacken(NxHeap *hp)
{
    GrayEnt e = hp->gray[--hp->ngray];
    GcHdr *h = e.h;
    void *p = h + 1;
    /* чорний одразу, ще до кінця сканування: тоді бар'єр ловить і запис
     * у вже проскановану частину масиву */
    h->color = C_BLACK;
    switch (h->type) {
    case GT_ARR: {
        Arr *a = p;
        int32_t end = e.pos + CHUNK < a->len ? e.pos + CHUNK : a->len;
        for (int32_t i = e.pos; i < end; i++) gc_mark_val(a->items[i]);
        if (end < a->len) gray_push(hp, h, end);
        return (size_t)(end - e.pos) * sizeof(Val) + sizeof(GcHdr) + sizeof(Arr);
    }
    case GT_DICT: {
        Dict *d = p;
        int32_t end = e.pos + CHUNK < d->count ? e.pos + CHUNK : d->count;
        for (int32_t i = e.pos; i < end; i++)
            if (dict_live(d, i)) { gc_mark_val(d->ents[i].key); gc_mark_val(d->ents[i].val); }
        if (end < d->count) gray_push(hp, h, end);
        return (size_t)(end - e.pos) * (sizeof(DEnt) + sizeof(int32_t)) + sizeof(GcHdr) + sizeof(Dict);
    }
    case GT_FUNC: {
        Func *f = p;
        mark_str(f->name);
        mark_str(f->native);
        for (int32_t i = 0; i < f->ncap; i++) gc_mark_val(f->cap_vals[i]);
        return obj_size(h);
    }
    case GT_CORO: {
        Coro *c = p;
        if (c->fn) mark_hdr(HDR(c->fn));
        for (int32_t i = 0; i < c->nargs; i++) gc_mark_val(c->args[i]);
        for (int32_t i = 0; i < c->nstack; i++) gc_mark_val(c->stack[i]);
        for (int32_t i = 0; i < c->ncalls; i++) coro_mark_frame(&c->calls[i].frame);
        if (c->has_cur) coro_mark_frame(&c->cur);
        return obj_size(h);
    }
    }
    return obj_size(h);
}

static void mark_frame(const Frame *f)
{
    for (int32_t i = 0; i < f->used && i < f->cap; i++) gc_mark_val(f->slots[i]);
}

static void mark_roots(NyxVM *vm)
{
    for (int32_t i = 0; i < vm->sp; i++) gc_mark_val(vm->stack[i]);
    mark_frame(&vm->cur);
    for (int32_t i = 0; i < vm->ncalls; i++) mark_frame(&vm->calls[i].frame);
    for (int32_t i = 0; i < vm->nglobals; i++) if (vm->globals[i].set) gc_mark_val(vm->globals[i].val);
    gc_mark_val(vm->err_val);
    for (int32_t i = 0; i < vm->npins; i++) gc_mark_val(vm->pins[i]);
    for (int32_t i = 0; i < vm->ncorun; i++) mark_hdr(HDR(vm->coruns[i].co));
    gc_mark_val(vm->yield_val);
    gc_mark_val(vm->co_out);
    /* константи, імена функцій і глобальних - постійні, збирач їх не бачить */
}

/* Корені ще раз (стек і кадри без бар'єра). Знайшлися нові сірі -
 * назад до інкрементального маркування (false); ні - міняємо білі. */
static bool atomic(NyxVM *vm)
{
    NxHeap *hp = &vm->heap;
    mark_roots(vm);
    if (hp->ngray) return false;
    hp->white ^= 1;           /* старий білий тепер означає «мертвий» */
    hp->state = GCS_SWEEP;
    hp->sweep_at = &hp->all;
    return true;
}

/* ---------- Вимітання ---------- */
/* n об'єктів; повертає роботу в байтах (розмір переглянутих). */
static size_t sweep_some(NxHeap *hp, size_t n)
{
    uint8_t dead = hp->white ^ 1;
    size_t done = 0, bytes = 0;
    while (done < n && *hp->sweep_at) {
        GcHdr *h = *hp->sweep_at;
        size_t sz = obj_size(h);
        bytes += sz;
        if (h->color == dead) {
            *hp->sweep_at = h->next;
            hp->bytes -= sz;
            hp->freed_objects++;
            free_gc_obj(h);
        } else {
            h->color = hp->white;
            hp->sweep_at = &h->next;
        }
        done++;
    }
    return bytes;
}

static void finish_cycle(NxHeap *hp)
{
    hp->state = GCS_PAUSE;
    hp->cycles++;
    /* Поріг - від ЖИВОЇ пам'яті, а не від купи наприкінці циклу: та вже
     * містить усе, виділене під час циклу. Інакше відставання збирача
     * піднімає поріг, поріг - відставання (під навантаженням CPU купа
     * так доросла до 400 МБ замість 7). */
    uint64_t during = hp->alloc_total - hp->cycle_alloc0;
    size_t live = hp->bytes > during ? hp->bytes - (size_t)during : hp->bytes / 2;
    /* купа одразу після вимітання - жива пам'ять (+ виділене за цикл);
     * її тренд у часі показує витік краще, ніж разовий пік */
    if (hp->trace) fprintf(stderr, "[gc-cycle] %llu %zu\n", (unsigned long long)hp->cycles, hp->bytes);
    size_t t = live * 2;
    hp->threshold = t > MIN_THRESHOLD ? t : MIN_THRESHOLD;
    hp->next_step_at = hp->threshold > hp->bytes ? hp->threshold : hp->bytes + STEP_BYTES;
    hp->alloc_mark = hp->alloc_total;
}

/* Один крок у межах бюджету. budget_ns == 0 - без ліміту часу (до кінця
 * циклу). min_work - борг у байтах: крок не закінчиться, доки його не
 * сплачено, навіть за межами бюджету (допомога збирачу). */
bool gc_step_assist(NyxVM *vm, uint64_t budget_ns, size_t min_work);
bool gc_step(NyxVM *vm, uint64_t budget_ns) { return gc_step_assist(vm, budget_ns, 0); }

bool gc_step_assist(NyxVM *vm, uint64_t budget_ns, size_t min_work)
{
    NxHeap *hp = &vm->heap;
    NxHeap *saved = nx_heap;
    nx_heap = hp;
    uint64_t t0 = now_ns(), last = t0, slice = 0;
    size_t work = 0, iters = 0, check_at = 8;
    bool finished = false, assisted = false;
    for (;;) {
        if (hp->state == GCS_PAUSE) {
            hp->state = GCS_MARK;
            hp->cycle_alloc0 = hp->alloc_total;
            mark_roots(vm);
            work += (size_t)vm->sp * sizeof(Val);
        } else if (hp->state == GCS_MARK) {
            if (hp->ngray) work += blacken(hp);
            else { atomic(vm); work += (size_t)vm->sp * sizeof(Val) + 64; }
        } else {
            work += sweep_some(hp, 16);
            if (!*hp->sweep_at) { finish_cycle(hp); finished = true; break; }
        }
        if (budget_ns && ++iters >= check_at) {
            /* зупинитися, якщо ще один такий самий відрізок роботи вийде за
             * бюджет: пауза не перевищує бюджет (крім атомарного кроку) -
             * але лише коли борг сплачено */
            uint64_t t = now_ns();
            if (t - last > slice) slice = t - last;
            last = t;
            if (t - t0 + 2 * slice >= budget_ns) {
                if (work >= min_work) break;
                assisted = true;
            }
            check_at = iters + 8;
        }
    }
    if (assisted) hp->assists++;
    uint64_t pause = now_ns() - t0;
    hp->steps++;
    hp->total_pause_ns += pause;
    if (pause > hp->max_pause_ns) hp->max_pause_ns = pause;
    if (budget_ns && pause > budget_ns) hp->over_budget++;
    nx_heap = saved;
    return finished;
}

void gc_full(NyxVM *vm)
{
    /* недороблений цикл міг пропустити сміття, що з'явилося під час
     * маркування - тому дороблюємо поточний і проганяємо ще один повний */
    if (vm->heap.state != GCS_PAUSE) gc_step(vm, 0);
    gc_step(vm, 0);
}

void gc_safepoint(NyxVM *vm)
{
    NxHeap *hp = &vm->heap;
    if (hp->stress == 2) {     /* крихітний крок на кожній точці: маркування
                                  переплітається з кожною зміною об'єктів */
        gc_step(vm, 1);
        return;
    }
    if (hp->stress || hp->full_requested) {
        hp->full_requested = false;
        gc_full(vm);
        return;
    }
    if (hp->bytes < hp->next_step_at) return;
    /* останній запобіжник: купа вчетверо більша за поріг - дороблюємо цикл
     * одним кроком (довга пауза, рахується в fallbacks) */
    if (hp->state != GCS_PAUSE && hp->bytes > hp->threshold * 4) {
        hp->fallbacks++;
        gc_step(vm, 0);
        hp->alloc_mark = hp->alloc_total;
        return;
    }
    /* Допомога збирачу (як GC assist у Go / stepmul у Lua): кожен виділений
     * з минулого кроку байт - борг роботи. Типово 2 байти роботи на байт
     * (цикл ~ 1.5 x поріг роботи встигає, поки купа не виросла на 0.75 x
     * порогу); купа понад 1.5 x порогу - коефіцієнт подвоюється кожні
     * +25%, до 64. Коли CPU вільний, бюджет часу встигає більше за борг;
     * коли процесор зайнятий, борг гарантує, що збирач не відстане. */
    /* виділене за паузу між циклами - не борг: цикл ще не почався */
    if (hp->state == GCS_PAUSE) hp->alloc_mark = hp->alloc_total;
    uint64_t alloc = hp->alloc_total - hp->alloc_mark;
    double over = (double)hp->bytes / (double)hp->threshold;
    double ratio = 2.0;
    if (over > 1.5) {
        int k = 1 + (int)((over - 1.5) / 0.25);
        ratio = k >= 5 ? 64.0 : 2.0 * (double)(1 << k);
    }
    double debt = (double)alloc * ratio;
    gc_step_assist(vm, (uint64_t)hp->budget_us * 1000u, debt > 1e15 ? (size_t)-1 : (size_t)debt);
    hp->alloc_mark = hp->alloc_total;
    if (hp->state != GCS_PAUSE) hp->next_step_at = hp->bytes + STEP_BYTES;
}

Str *str_perm(const char *s)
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
