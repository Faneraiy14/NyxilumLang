/* Потоки (H3.2): кілька VM у різних потоках одночасно, кожна - у своєму.
 * Кожен потік створює свою VM (половина - компілює потоки.nx вшитим
 * компілятором, решта - з готового байткоду), розпаковує дані, запаковані
 * головною VM (nyx_pack), виконує work під GC-stress і віддає результат
 * пакетом назад. Плюс об'єкт програми спільного класу (nyx_class_shareable):
 * посилання збалансовані після всіх nyx_free. Потоки тут, у тесті, - ядро
 * nyxvm їх не створює. Ганяти під TSan і ASan (крок у ci.yml):
 *   threads_test <тека tests/nyxvm/threads> [потоків] [повторів] */
#include "nyxvm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif

static int fails, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("❌ %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---------- м'ютекс і потік ---------- */
#ifdef _WIN32
typedef CRITICAL_SECTION Mutex;
static void mx_init(Mutex *m) { InitializeCriticalSection(m); }
static void mx_lock(Mutex *m) { EnterCriticalSection(m); }
static void mx_unlock(Mutex *m) { LeaveCriticalSection(m); }
typedef HANDLE Thread;
typedef struct { void (*fn)(void *); void *arg; } ThStart;
static DWORD WINAPI th_entry(LPVOID p) { ThStart s = *(ThStart *)p; free(p); s.fn(s.arg); return 0; }
static void th_start(Thread *t, void (*fn)(void *), void *arg)
{
    ThStart *s = malloc(sizeof *s);
    s->fn = fn; s->arg = arg;
    *t = CreateThread(NULL, 8u << 20, th_entry, s, 0, NULL);
}
static void th_join(Thread t) { WaitForSingleObject(t, INFINITE); CloseHandle(t); }
#else
typedef pthread_mutex_t Mutex;
static void mx_init(Mutex *m) { pthread_mutex_init(m, NULL); }
static void mx_lock(Mutex *m) { pthread_mutex_lock(m); }
static void mx_unlock(Mutex *m) { pthread_mutex_unlock(m); }
typedef pthread_t Thread;
typedef struct { void (*fn)(void *); void *arg; } ThStart;
static void *th_entry(void *p) { ThStart s = *(ThStart *)p; free(p); s.fn(s.arg); return NULL; }
static void th_start(Thread *t, void (*fn)(void *), void *arg)
{
    ThStart *s = malloc(sizeof *s);
    s->fn = fn; s->arg = arg;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 8u << 20);
    pthread_create(t, &a, th_entry, s);
    pthread_attr_destroy(&a);
}
static void th_join(Thread t) { pthread_join(t, NULL); }
#endif

/* ---------- спільний об'єкт програми з лічильником посилань ---------- */
typedef struct { Mutex lock; int refs; int value; } Shared;
static Mutex g_refs_lock;
static int g_live;   /* скільки посилань на всі Shared ще тримають */

static void sh_retain(void *ptr, void *ud)
{
    (void)ud;
    Shared *s = ptr;
    mx_lock(&s->lock); s->refs++; mx_unlock(&s->lock);
    mx_lock(&g_refs_lock); g_live++; mx_unlock(&g_refs_lock);
}
static void sh_release(void *ptr, void *ud)
{
    (void)ud;
    Shared *s = ptr;
    mx_lock(&s->lock); s->refs--; mx_unlock(&s->lock);
    mx_lock(&g_refs_lock); g_live--; mx_unlock(&g_refs_lock);
}
static int m_value(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)argc; (void)ud;
    Shared *s = nyx_object_ptr(argv[0], nyx_class_find(vm, "Спільне"));
    if (!s) return nyx_raise(vm, "не Спільне");
    mx_lock(&s->lock);
    *ret = nyx_number(s->value++);
    mx_unlock(&s->lock);
    return NYX_OK;
}
static void setup_vm(NyxVM *vm)
{
    NyxClass *c = nyx_class_new(vm, "Спільне", sh_release, NULL);
    nyx_class_method(c, "value", 0, m_value, NULL);
    nyx_class_shareable(c, sh_retain);
}

/* ---------- робота потоку ---------- */
static const char *g_dir;
static unsigned char *g_nxb; static size_t g_nxb_len;
static NyxPack *g_data;      /* дані з головної VM: лише читання з усіх потоків */
static char *g_expected;     /* результат work в одному потоці */
static int g_rounds = 3;

typedef struct {
    int id;
    NyxPack *result;     /* останній результат (пакет) */
    NyxPack *obj_back;   /* спільний об'єкт, запакований у VM потоку */
    char err[512];
} Job;

static void job_run(void *arg)
{
    Job *j = arg;
    for (int round = 0; round < g_rounds && !j->err[0]; round++) {
        NyxVM *vm = nyx_new();
        setup_vm(vm);
        int rc;
        if ((j->id + round) % 2 == 0) {
            char p[1024];
            snprintf(p, sizeof p, "%s/потоки.nx", g_dir);
            rc = nyx_load_source_file(vm, p);
        } else rc = nyx_load_bytes(vm, g_nxb, g_nxb_len);
        if (rc == NYX_OK) rc = nyx_ready(vm);   /* верхній рівень не потрібен */
        nyx_gc_set_stress(vm, 1);
        NyxVal args[2];
        args[0] = nyx_number(3);
        if (rc == NYX_OK) rc = nyx_unpack(vm, g_data, 1, &args[1]);
        int pin = rc == NYX_OK ? nyx_pin(vm, args[1]) : -1;
        NyxVal r;
        if (rc == NYX_OK) rc = nyx_call(vm, "work", 2, args, &r);
        if (rc != NYX_OK) {
            snprintf(j->err, sizeof j->err, "потік %d: %s", j->id, nyx_error(vm));
        } else {
            nyx_pack_free(j->result);
            j->result = nyx_pack(vm, r);
            /* спільний об'єкт: data[4] - його поклала головна VM */
            NyxVal obj = nyx_array_get(nyx_pinned(vm, pin), 4);
            nyx_pack_free(j->obj_back);
            j->obj_back = nyx_pack(vm, obj);
            if (!j->result || !j->obj_back) snprintf(j->err, sizeof j->err, "потік %d: pack: %s", j->id, nyx_error(vm));
        }
        nyx_free(vm);
    }
}

static char *call_str(NyxVM *vm, const char *fn, int argc, const NyxVal *argv)
{
    NyxVal r;
    int rc = nyx_call(vm, fn, argc, argv, &r);
    CHECK(rc == NYX_OK, "%s: %s", fn, nyx_error(vm));
    if (rc != NYX_OK) return calloc(1, 1);
    const char *s = nyx_to_string(vm, r);
    char *c = malloc(strlen(s) + 1);
    strcpy(c, s);
    return c;
}

int main(int argc, char **argv)
{
    if (argc < 2) { puts("threads_test <тека tests/nyxvm/threads> [потоків] [повторів]"); return 2; }
    g_dir = argv[1];
    int nthreads = argc > 2 ? atoi(argv[2]) : 8;
    if (argc > 3) g_rounds = atoi(argv[3]);
    mx_init(&g_refs_lock);

    /* головна VM: байткод, дані, очікуваний результат */
    NyxVM *main_vm = nyx_new();
    setup_vm(main_vm);
    char p[1024];
    snprintf(p, sizeof p, "%s/потоки.nx", g_dir);
    CHECK(nyx_compile_file(main_vm, p, &g_nxb, &g_nxb_len) == NYX_OK, "compile: %s", nyx_error(main_vm));
    CHECK(nyx_load_bytes(main_vm, g_nxb, g_nxb_len) == NYX_OK, "load: %s", nyx_error(main_vm));
    CHECK(nyx_ready(main_vm) == NYX_OK, "ready");
    size_t plen;
    unsigned char *prog = nyx_program_bytes(main_vm, &plen);
    CHECK(prog && plen == g_nxb_len && !memcmp(prog, g_nxb, plen), "nyx_program_bytes - та сама програма");
    nyx_bytes_free(prog);

    NyxVal data;
    CHECK(nyx_call(main_vm, "makeData", 0, NULL, &data) == NYX_OK, "makeData: %s", nyx_error(main_vm));
    Shared *sh = calloc(1, sizeof *sh);
    mx_init(&sh->lock);
    sh_retain(sh, NULL);   /* посилання самого тесту */
    sh_retain(sh, NULL);   /* і об'єкта головної VM (звільнить finalize) */
    nyx_array_push(main_vm, data, nyx_object(main_vm, nyx_class_find(main_vm, "Спільне"), sh));
    g_data = nyx_pack(main_vm, data);
    CHECK(g_data != NULL, "pack: %s", nyx_error(main_vm));

    /* очікуване - та сама робота в головній VM з розпакованою копією */
    NyxVal args[2] = { nyx_number(3), 0 };
    CHECK(nyx_unpack(main_vm, g_data, 0, &args[1]) == NYX_OK, "unpack");
    g_expected = call_str(main_vm, "work", 2, args);
    CHECK(strstr(g_expected, "|12|True|<struct Точка>|True|1.5") != NULL, "очікуване: %s", g_expected);

    /* корутина не переноситься - зрозуміла помилка, а не спільний об'єкт */
    {
        NyxVal co_args[1] = { nyx_number(2) }, co;
        CHECK(nyx_coroutine(main_vm, "gen", 1, co_args, &co) == NYX_OK, "coroutine");
        NyxPack *bad = nyx_pack(main_vm, co);
        CHECK(!bad && strstr(nyx_error(main_vm), "корутин"), "pack корутини: %s", nyx_error(main_vm));
    }

    Job *jobs = calloc((size_t)nthreads, sizeof(Job));
    Thread *th = calloc((size_t)nthreads, sizeof(Thread));
    for (int i = 0; i < nthreads; i++) { jobs[i].id = i; th_start(&th[i], job_run, &jobs[i]); }
    for (int i = 0; i < nthreads; i++) th_join(th[i]);

    for (int i = 0; i < nthreads; i++) {
        CHECK(!jobs[i].err[0], "%s", jobs[i].err);
        if (jobs[i].err[0]) continue;
        NyxVal r, o;
        CHECK(nyx_unpack(main_vm, jobs[i].result, 0, &r) == NYX_OK, "unpack результату");
        const char *s = nyx_to_string(main_vm, r);
        CHECK(!strcmp(s, g_expected), "потік %d: '%s' != '%s'", i, s, g_expected);
        /* спільний об'єкт повернувся з VM потоку - той самий Shared */
        CHECK(nyx_unpack(main_vm, jobs[i].obj_back, 0, &o) == NYX_OK, "unpack об'єкта");
        CHECK(nyx_object_ptr(o, nyx_class_find(main_vm, "Спільне")) == sh, "потік %d: об'єкт не той", i);
        nyx_pack_free(jobs[i].result);
        nyx_pack_free(jobs[i].obj_back);
    }
    nyx_pack_free(g_data);
    nyx_free(main_vm);
    CHECK(g_live == 1 && sh->refs == 1, "посилання на спільний об'єкт: лишилось %d (refs %d), очікувалось 1", g_live, sh->refs);
    free(sh);
    free(jobs);
    free(th);
    free(g_expected);
    nyx_bytes_free(g_nxb);
    printf("потоки: %d перевірок, %d помилок (%d потоків x %d повторів)\n", checks, fails, nthreads, g_rounds);
    return fails ? 1 : 0;
}
