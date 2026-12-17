/* Перенесення значень між VM (H3.2, потоки господаря): NyxPack - глибока
 * копія значення поза будь-якою купою. Створюється в потоці VM-джерела,
 * розпаковується в купу VM-одержувача (будь-коли, у будь-якому потоці) -
 * спільних об'єктів між VM не буває, тож і гонок на них.
 *
 * Пакет - масив вузлів (рядок, масив, мапа, структура, функція, об'єкт
 * програми); посилання між ними - значення з тегом об'єкта, у якому замість
 * адреси номер вузла. Спільні частини й цикли зберігаються (seen: адреса ->
 * вузол). Обхід без рекурсії: глибоко вкладені дані не вичерпують стек C.
 *
 * Як DeepCopy у C#-nx (ConcurrencyModule.cs): копіюються масиви, мапи,
 * структури, функції з захопленими значеннями; рядки й числа - як є.
 * Об'єкти програми - лише класів, позначених nyx_class_shareable (канал,
 * воркер): пакет тримає посилання, у VM-одержувачі - клас з тим самим
 * ім'ям. Корутина і решта об'єктів - помилка (C# віддав би той самий
 * об'єкт іншому потоку - тут спільних об'єктів між купами не буває). */
#include "nx.h"
#include <stdlib.h>
#include <string.h>

enum { PK_STR = 1, PK_ARR, PK_MAP, PK_DICT, PK_FUNC, PK_HOST, PK_STATIC, PK_GLOBALS };

typedef struct PNode {
    int kind;
    int32_t n;                 /* рядок - довжина; масив - елементи; мапа - пари; функція - захоплені */
    uint16_t *s;               /* рядок */
    Val *v;                    /* масив: n; мапа/структура/глобальні: 2n (ключ, значення); функція: n */
    /* функція */
    int32_t addr, *slots;
    Val name, native;          /* посилання на вузли-рядки або V_NULL */
    bool fresh;                /* адреса з поточної версії коду (Фаза E7) */
    /* об'єкт програми */
    char *cls;
    void *ptr;
    void (*retain)(void *ptr, void *ud);
    void (*release)(void *ptr, void *ud);
    void *ud;
    Opaque *stat;              /* PK_STATIC: службові об'єкти VM (статичні, лише читання) */
} PNode;

struct NyxPack {
    PNode *nodes; int32_t n, cap;
    Val root;
};

/* ---------- seen: адреса об'єкта -> номер вузла ---------- */
typedef struct Seen { const void **keys; int32_t *vals; size_t cap, n; } Seen;

static size_t seen_slot(const Seen *t, const void *k)
{
    uintptr_t h = (uintptr_t)k;
    h ^= h >> 17; h *= 0x9E3779B1u; h ^= h >> 13;
    return (size_t)h & (t->cap - 1);
}
static int32_t seen_get(const Seen *t, const void *k)
{
    if (!t->cap) return -1;
    for (size_t i = seen_slot(t, k);; i = (i + 1) & (t->cap - 1)) {
        if (!t->keys[i]) return -1;
        if (t->keys[i] == k) return t->vals[i];
    }
}
static void seen_put(Seen *t, const void *k, int32_t v)
{
    if ((t->n + 1) * 2 > t->cap) {
        Seen o = *t;
        t->cap = o.cap ? o.cap * 2 : 64;
        t->keys = nx_alloc(t->cap * sizeof(void *));
        t->vals = nx_alloc(t->cap * sizeof(int32_t));
        memset(t->keys, 0, t->cap * sizeof(void *));
        t->n = 0;
        for (size_t i = 0; i < o.cap; i++) if (o.keys[i]) seen_put(t, o.keys[i], o.vals[i]);
        free(o.keys);
        free(o.vals);
    }
    size_t i = seen_slot(t, k);
    while (t->keys[i]) i = (i + 1) & (t->cap - 1);
    t->keys[i] = k;
    t->vals[i] = v;
    t->n++;
}

/* ---------- пакування ---------- */
typedef struct Packer {
    NyxVM *vm;
    NyxPack *p;
    Seen seen;
    const void **todo; int32_t ntodo, todo_cap;   /* вузли, чий вміст ще не скопійовано */
    int32_t *todo_idx;
    const char *err;
} Packer;

static int32_t new_node(NyxPack *p, int kind)
{
    if (p->n == p->cap) {
        p->cap = p->cap ? p->cap * 2 : 16;
        p->nodes = nx_realloc(p->nodes, (size_t)p->cap * sizeof(PNode));
    }
    PNode *nd = &p->nodes[p->n];
    memset(nd, 0, sizeof *nd);
    nd->kind = kind;
    nd->name = nd->native = V_NULL;
    return p->n++;
}

static void todo_push(Packer *k, const void *obj, int32_t idx)
{
    if (k->ntodo == k->todo_cap) {
        k->todo_cap = k->todo_cap ? k->todo_cap * 2 : 32;
        k->todo = nx_realloc(k->todo, (size_t)k->todo_cap * sizeof(void *));
        k->todo_idx = nx_realloc(k->todo_idx, (size_t)k->todo_cap * sizeof(int32_t));
    }
    k->todo[k->ntodo] = obj;
    k->todo_idx[k->ntodo++] = idx;
}

static Val ref(unsigned tag, int32_t idx) { return MKPTR(tag, (uintptr_t)idx); }

/* Значення -> значення пакета (безпосереднє або посилання на вузол). */
static Val pack_val(Packer *k, Val v)
{
    if (k->err) return V_NULL;
    unsigned tag = VTAG(v);
    if (tag <= TAG_SPECIAL) return v;   /* числа, null, bool, int */
    void *obj = PTR(v);
    int32_t idx = seen_get(&k->seen, obj);
    if (idx >= 0) return ref(tag, idx);
    switch (tag) {
    case TAG_STR: {
        Str *s = obj;
        idx = new_node(k->p, PK_STR);
        PNode *nd = &k->p->nodes[idx];
        nd->n = s->len;
        nd->s = nx_alloc((size_t)(s->len ? s->len : 1) * 2);
        if (s->len) memcpy(nd->s, s->s, (size_t)s->len * 2);
        seen_put(&k->seen, obj, idx);
        return ref(tag, idx);
    }
    case TAG_ARR: idx = new_node(k->p, PK_ARR); break;
    case TAG_MAP: idx = new_node(k->p, PK_MAP); break;
    case TAG_DICT: idx = new_node(k->p, PK_DICT); break;
    case TAG_FUNC: idx = new_node(k->p, PK_FUNC); break;
    case TAG_OPAQUE: {
        Opaque *o = obj;
        if (o->kind == OPQ_VM || o->kind == OPQ_NATIVES) {
            idx = new_node(k->p, PK_STATIC);
            k->p->nodes[idx].stat = o;
            seen_put(&k->seen, obj, idx);
            return ref(tag, idx);
        }
        if (o->kind == OPQ_HOST) {
            HostObj *h = obj;
            if (!h->cls || !h->cls->share) { k->err = "object"; return V_NULL; }
            idx = new_node(k->p, PK_HOST);
            PNode *nd = &k->p->nodes[idx];
            nd->cls = str_to_utf8(h->cls->name, NULL);
            nd->ptr = h->ptr;
            nd->retain = h->cls->share;
            nd->release = h->cls->finalize;
            nd->ud = h->cls->ud;
            nd->retain(nd->ptr, nd->ud);   /* посилання пакета; звільняє nyx_pack_free */
            seen_put(&k->seen, obj, idx);
            return ref(tag, idx);
        }
        k->err = o->kind == OPQ_CORO ? "coroutine" : "object";
        return V_NULL;
    }
    default: k->err = "object"; return V_NULL;
    }
    seen_put(&k->seen, obj, idx);
    todo_push(k, obj, idx);
    return ref(tag, idx);
}

/* Вміст контейнера: дочірні значення (самі нові вузли - у чергу). */
static void pack_body(Packer *k, const void *obj, int32_t idx)
{
    int kind = k->p->nodes[idx].kind;
    if (kind == PK_ARR) {
        const Arr *a = obj;
        int32_t n = a->len;
        Val *v = nx_alloc((size_t)(n ? n : 1) * sizeof(Val));
        for (int32_t i = 0; i < n; i++) v[i] = pack_val(k, a->items[i]);
        k->p->nodes[idx].v = v;   /* після pack_val: nodes міг переїхати */
        k->p->nodes[idx].n = n;
    } else if (kind == PK_MAP || kind == PK_DICT) {
        const Dict *d = obj;
        int32_t n = dict_size(d), j = 0;
        Val *v = nx_alloc((size_t)(n ? n : 1) * 2 * sizeof(Val));
        for (int32_t i = 0; i < d->count && j < n; i++) {
            if (!dict_live(d, i)) continue;
            v[2 * j] = pack_val(k, d->ents[i].key);
            v[2 * j + 1] = pack_val(k, d->ents[i].val);
            j++;
        }
        k->p->nodes[idx].v = v;
        k->p->nodes[idx].n = j;
    } else if (kind == PK_FUNC) {
        Func *f = (Func *)obj;
        bool fresh = func_fresh(k->vm, f);   /* іменована зі старої версії - за іменем у новій */
        int32_t n = f->ncap;
        Val *v = nx_alloc((size_t)(n ? n : 1) * sizeof(Val));
        int32_t *slots = nx_alloc((size_t)(n ? n : 1) * sizeof(int32_t));
        for (int32_t i = 0; i < n; i++) { slots[i] = f->cap_slots[i]; v[i] = pack_val(k, f->cap_vals[i]); }
        Val name = f->name ? pack_val(k, strv(f->name)) : V_NULL;
        Val native = f->native ? pack_val(k, strv(f->native)) : V_NULL;
        PNode *nd = &k->p->nodes[idx];
        nd->v = v;
        nd->slots = slots;
        nd->n = n;
        nd->addr = f->addr;
        nd->fresh = fresh;
        nd->name = name;
        nd->native = native;
    }
}

static void pack_drain(Packer *k)
{
    while (k->ntodo > 0 && !k->err) {
        k->ntodo--;
        pack_body(k, k->todo[k->ntodo], k->todo_idx[k->ntodo]);
    }
}

static NyxPack *pack_finish(Packer *k)
{
    free(k->seen.keys);
    free(k->seen.vals);
    free(k->todo);
    free(k->todo_idx);
    if (!k->err) return k->p;
    const char *m = !strcmp(k->err, "coroutine")
        ? "корутину не можна передати в інший потік (spawn/канал)"
        : "цей об'єкт не можна передати в інший потік (spawn/канал): його клас не дозволяє (nyx_class_shareable)";
    free(k->vm->final_error);
    k->vm->final_error = strcpy(nx_alloc(strlen(m) + 1), m);
    nyx_pack_free(k->p);
    return NULL;
}

static void packer_init(Packer *k, NyxVM *vm)
{
    memset(k, 0, sizeof *k);
    k->vm = vm;
    k->p = nx_alloc(sizeof(NyxPack));
    memset(k->p, 0, sizeof *k->p);
    k->p->root = V_NULL;
}

NyxPack *nyx_pack(NyxVM *vm, NyxVal v)
{
    Packer k;
    packer_init(&k, vm);
    k.p->root = pack_val(&k, v);
    pack_drain(&k);
    return pack_finish(&k);
}

static NyxPack *pack_globals_except(NyxVM *vm, const char *skip)
{
    Packer k;
    packer_init(&k, vm);
    int32_t idx = new_node(k.p, PK_GLOBALS), n = 0;
    Val *v = nx_alloc((size_t)(vm->nglobals ? vm->nglobals : 1) * 2 * sizeof(Val));
    for (int32_t i = 0; i < vm->nglobals && !k.err; i++) {
        if (!vm->globals[i].set || (skip && skip[i])) continue;
        v[2 * n] = pack_val(&k, strv(vm->globals[i].name));
        v[2 * n + 1] = pack_val(&k, vm->globals[i].val);
        n++;
        pack_drain(&k);
    }
    k.p->nodes[idx].v = v;
    k.p->nodes[idx].n = n;
    k.p->root = ref(TAG_OPAQUE, idx);
    return pack_finish(&k);
}

/* Глобальні для воркера (spawn, обробники httpServer): копія кожної заданої глобальної. Глобальна, яку
 * не можна передати в інший потік (вікно, корутина, об'єкт класу без nyx_class_shareable - прямо чи
 * всередині масиву/мапи), не копіюється: у воркері вона не задана (читається як 0, як неініціалізована),
 * а spawn не падає через стан, якого воркер може й не торкатись. Явний аргумент spawn чи захоплене
 * лямбдою - як і раніше помилка (nyx_pack). */
NyxPack *nyx_pack_globals(NyxVM *vm)
{
    NyxPack *p = pack_globals_except(vm, NULL);
    if (p) return p;
    char *skip = nx_alloc((size_t)(vm->nglobals ? vm->nglobals : 1));
    memset(skip, 0, (size_t)(vm->nglobals ? vm->nglobals : 1));
    for (int32_t i = 0; i < vm->nglobals; i++) {
        if (!vm->globals[i].set) continue;
        NyxPack *one = nyx_pack(vm, vm->globals[i].val);
        if (one) nyx_pack_free(one);
        else skip[i] = 1;
    }
    p = pack_globals_except(vm, skip);
    free(skip);
    if (p) {
        free(vm->final_error);
        vm->final_error = NULL;
    }
    return p;
}

void nyx_pack_free(NyxPack *p)
{
    if (!p) return;
    for (int32_t i = 0; i < p->n; i++) {
        PNode *nd = &p->nodes[i];
        free(nd->s);
        free(nd->v);
        free(nd->slots);
        if (nd->kind == PK_HOST && nd->release) nd->release(nd->ptr, nd->ud);
        free(nd->cls);
    }
    free(p->nodes);
    free(p);
}

/* ---------- розпакування ---------- */
static NyxClass *class_by_name(NyxVM *vm, const char *name)
{
    for (int32_t i = 0; i < vm->nclasses; i++) {
        char *n = str_to_utf8(vm->classes[i]->name, NULL);
        int eq = !strcmp(n, name);
        free(n);
        if (eq) return vm->classes[i];
    }
    return NULL;
}

static Val un_val(const Val *made, Val v)
{
    return VTAG(v) <= TAG_SPECIAL ? v : made[(int32_t)(uintptr_t)PTR(v)];
}

/* Об'єкти всіх вузлів, потім вміст контейнерів: цикли й спільні частини
 * сходяться на ті самі нові об'єкти. Збирач тут не працює (безпечних точок
 * нема), тож ще не прив'язані об'єкти не зникнуть. */
static bool unpack_all(NyxVM *vm, const NyxPack *p, bool count, Val **out_made)
{
    Val *made = nx_alloc((size_t)(p->n ? p->n : 1) * sizeof(Val));
    for (int32_t i = 0; i < p->n; i++) {
        const PNode *nd = &p->nodes[i];
        switch (nd->kind) {
        case PK_STR: made[i] = strv(str_from_utf16(nd->s, nd->n)); break;
        case PK_ARR: made[i] = arrv(arr_new(nd->n)); break;
        case PK_MAP: made[i] = MKPTR(TAG_MAP, dict_new()); break;
        case PK_DICT: made[i] = MKPTR(TAG_DICT, dict_new()); break;
        case PK_FUNC: {
            Func *f = gc_new(GT_FUNC, sizeof(Func));
            memset(f, 0, sizeof *f);
            f->addr = nd->addr;
            /* стара лямбда лишається старою і тут: виклик дасть ту саму помилку */
            f->gen = nd->fresh ? vm->gen : vm->gen + 1;
            made[i] = MKPTR(TAG_FUNC, f);
            break;
        }
        case PK_HOST: {
            NyxClass *c = class_by_name(vm, nd->cls);
            if (!c) {
                free(vm->final_error);
                size_t n = strlen(nd->cls);
                vm->final_error = nx_alloc(n + 64);
                strcpy(vm->final_error, "у VM-одержувачі нема класу об'єкта '");
                strcat(vm->final_error, nd->cls);
                strcat(vm->final_error, "'");
                free(made);
                return false;
            }
            nd->retain(nd->ptr, nd->ud);   /* посилання нового об'єкта; звільнить finalize класу */
            made[i] = nyx_object(vm, c, nd->ptr);
            break;
        }
        case PK_STATIC: made[i] = MKPTR(TAG_OPAQUE, nd->stat); break;
        default: made[i] = V_NULL; break;
        }
        if (count && (nd->kind == PK_ARR || nd->kind == PK_MAP || nd->kind == PK_DICT)) vm->allocated++;
    }
    for (int32_t i = 0; i < p->n; i++) {
        const PNode *nd = &p->nodes[i];
        switch (nd->kind) {
        case PK_ARR: {
            Arr *a = AS_ARR(made[i]);
            for (int32_t j = 0; j < nd->n; j++) arr_push(a, un_val(made, nd->v[j]));
            break;
        }
        case PK_MAP: case PK_DICT: {
            Dict *d = AS_DICT(made[i]);
            for (int32_t j = 0; j < nd->n; j++) dict_set(d, un_val(made, nd->v[2 * j]), un_val(made, nd->v[2 * j + 1]));
            break;
        }
        case PK_FUNC: {
            Func *f = AS_FUNC(made[i]);
            if (!IS_NULL(nd->name)) f->name = AS_STR(un_val(made, nd->name));
            if (!IS_NULL(nd->native)) f->native = AS_STR(un_val(made, nd->native));
            if (nd->n) {
                f->cap_slots = nx_alloc((size_t)nd->n * sizeof(int32_t));
                f->cap_vals = nx_alloc((size_t)nd->n * sizeof(Val));
                for (int32_t j = 0; j < nd->n; j++) {
                    f->cap_slots[j] = nd->slots[j];
                    f->cap_vals[j] = un_val(made, nd->v[j]);
                }
                f->ncap = nd->n;
                gc_account(f, (long long)f->ncap * (long long)(sizeof(Val) + sizeof(int32_t)));
            }
            break;
        }
        default: break;
        }
    }
    *out_made = made;
    return true;
}

int nyx_unpack(NyxVM *vm, const NyxPack *p, int count_allocs, NyxVal *out)
{
    *out = V_NULL;
    if (!p) return NYX_OK;
    NxHeap *saved = nx_heap;
    nx_heap = &vm->heap;
    Val *made;
    bool ok = unpack_all(vm, p, count_allocs != 0, &made);
    if (ok) {
        *out = un_val(made, p->root);
        if (vm->heap.state == GCS_MARK) gc_mark_val(*out);
        free(made);
    }
    nx_heap = saved;
    return ok ? NYX_OK : NYX_ERR_RUNTIME;
}

int nyx_unpack_globals(NyxVM *vm, const NyxPack *p, int count_allocs)
{
    if (!p || VTAG(p->root) != TAG_OPAQUE) return NYX_OK;
    const PNode *g = &p->nodes[(int32_t)(uintptr_t)PTR(p->root)];
    if (g->kind != PK_GLOBALS) return NYX_OK;
    NxHeap *saved = nx_heap;
    nx_heap = &vm->heap;
    Val *made;
    bool ok = unpack_all(vm, p, count_allocs != 0, &made);
    nx_heap = saved;
    if (!ok) return NYX_ERR_RUNTIME;
    for (int32_t j = 0; j < g->n; j++) {
        char *name = str_to_utf8(AS_STR(un_val(made, g->v[2 * j])), NULL);
        nyx_set_global(vm, name, un_val(made, g->v[2 * j + 1]));
        free(name);
    }
    free(made);
    return NYX_OK;
}

/* ---------- решта для воркерів ---------- */
unsigned char *nyx_program_bytes(const NyxVM *vm, size_t *len)
{
    *len = 0;
    if (!vm->loaded || !vm->image) return NULL;
    unsigned char *b = nx_alloc(vm->image_len ? vm->image_len : 1);
    memcpy(b, vm->image, vm->image_len);
    *len = vm->image_len;
    return b;
}

int nyx_class_shareable(NyxClass *cls, void (*retain)(void *ptr, void *ud))
{
    if (!cls) return NYX_ERR_LOAD;
    cls->share = retain;
    return NYX_OK;
}

NyxClass *nyx_class_find(NyxVM *vm, const char *name)
{
    return name ? class_by_name(vm, name) : NULL;
}

long long nyx_alloc_count(const NyxVM *vm) { return vm->allocated; }
void nyx_alloc_count_add(NyxVM *vm, long long n) { vm->allocated += n; }
