/* nxhost/concurrency.c - паралельність (Runtime/Modules/ConcurrencyModule.cs):
 * spawn, workerJoin, newChannel, channelSend, channelReceive.
 *
 * spawn(f, ...аргументи) - f виконується на НОВІЙ VM в окремому потоці ОС:
 * та сама програма (копія .nxb), свої стек, кадри, купа і глобальні. Як у
 * C#, усе, що перетинає межу потоку (функція з захопленими значеннями,
 * аргументи, глобальні, значення каналу, результат), - глибока копія
 * (nyx_pack у потоці джерела, nyx_unpack у потоці одержувача): спільних
 * об'єктів мови між VM немає. Спільні лише самі хендли воркера й каналу
 * (nyx_class_shareable) - C-структури з м'ютексом і лічильником посилань.
 *
 * Верхній рівень у VM воркера не виконується (як new VirtualMachine(parent,
 * globals) у C#) - глобальні приходять копією з батьківської VM на момент
 * spawn. Потоки воркерів - фонові (detached): забутий воркер не тримає
 * процес. Помилка воркера - текстом через workerJoin.
 *
 * Вивід print nyxvm буферизує окремо в кожному потоці; перед кожною
 * передачею керування іншому потоку (spawn, channelSend, кінець воркера) і
 * перед очікуванням (workerJoin, channelReceive) буфер скидається - рядки
 * йдуть у stdout у причинно правильному порядку, як у C# без буфера.
 *
 * Відмінність від C#: корутину й об'єкти інших класів (процес тощо)
 * передати в інший потік не можна - помилка; C# віддав би той самий об'єкт
 * (спільний між потоками без синхронізації). */
#include "host.h"
#include "concurrency.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#include <time.h>
#include <errno.h>
#endif

int nyx_exit_code(const NyxVM *vm);   /* nyxvm: код з exit(n), -1 - не викликали */

#define WORKER_STACK ((size_t)8 << 20)   /* як головний потік Linux */

/* ---------- м'ютекс, умова, потік ---------- */
#ifdef _WIN32
typedef struct { CRITICAL_SECTION cs; CONDITION_VARIABLE cv; } Sync;
static void sync_init(Sync *s) { InitializeCriticalSection(&s->cs); InitializeConditionVariable(&s->cv); }
static void sync_destroy(Sync *s) { DeleteCriticalSection(&s->cs); }
static void sync_lock(Sync *s) { EnterCriticalSection(&s->cs); }
static void sync_unlock(Sync *s) { LeaveCriticalSection(&s->cs); }
static void sync_broadcast(Sync *s) { WakeAllConditionVariable(&s->cv); }
typedef ULONGLONG Deadline;
static Deadline deadline_after(int ms) { return GetTickCount64() + (ULONGLONG)ms; }
/* 0 - час вийшов */
static int sync_wait(Sync *s, int ms, Deadline dl)
{
    if (ms < 0) { SleepConditionVariableCS(&s->cv, &s->cs, INFINITE); return 1; }
    ULONGLONG now = GetTickCount64();
    if (now >= dl) return 0;
    SleepConditionVariableCS(&s->cv, &s->cs, (DWORD)(dl - now));
    return 1;
}
typedef struct { void (*fn)(void *); void *arg; } ThStart;
static DWORD WINAPI th_entry(LPVOID p)
{
    ThStart s = *(ThStart *)p;
    free(p);
    s.fn(s.arg);
    return 0;
}
static int thread_start_detached(void (*fn)(void *), void *arg)
{
    ThStart *s = malloc(sizeof *s);
    s->fn = fn;
    s->arg = arg;
    HANDLE h = CreateThread(NULL, WORKER_STACK, th_entry, s, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!h) { free(s); return 0; }
    CloseHandle(h);
    return 1;
}
#else
typedef struct { pthread_mutex_t mx; pthread_cond_t cv; } Sync;
static void sync_init(Sync *s)
{
    pthread_mutex_init(&s->mx, NULL);
    pthread_condattr_t a;
    pthread_condattr_init(&a);
#ifndef __APPLE__
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);   /* тайм-аут не залежить від зміни годинника */
#endif
    pthread_cond_init(&s->cv, &a);
    pthread_condattr_destroy(&a);
}
static void sync_destroy(Sync *s) { pthread_mutex_destroy(&s->mx); pthread_cond_destroy(&s->cv); }
static void sync_lock(Sync *s) { pthread_mutex_lock(&s->mx); }
static void sync_unlock(Sync *s) { pthread_mutex_unlock(&s->mx); }
static void sync_broadcast(Sync *s) { pthread_cond_broadcast(&s->cv); }
#ifdef __APPLE__
#define WAIT_CLOCK CLOCK_REALTIME   /* у macOS умова чекає лише за цим годинником */
#else
#define WAIT_CLOCK CLOCK_MONOTONIC
#endif
typedef struct timespec Deadline;
static Deadline deadline_after(int ms)
{
    struct timespec t;
    clock_gettime(WAIT_CLOCK, &t);
    if (ms < 0) return t;
    t.tv_sec += ms / 1000;
    t.tv_nsec += (long)(ms % 1000) * 1000000L;
    if (t.tv_nsec >= 1000000000L) { t.tv_sec++; t.tv_nsec -= 1000000000L; }
    return t;
}
static int sync_wait(Sync *s, int ms, Deadline dl)
{
    if (ms < 0) { pthread_cond_wait(&s->cv, &s->mx); return 1; }
    return pthread_cond_timedwait(&s->cv, &s->mx, &dl) != ETIMEDOUT;
}
typedef struct { void (*fn)(void *); void *arg; } ThStart;
static void *th_entry(void *p)
{
    ThStart s = *(ThStart *)p;
    free(p);
    s.fn(s.arg);
    return NULL;
}
static int thread_start_detached(void (*fn)(void *), void *arg)
{
    ThStart *s = malloc(sizeof *s);
    s->fn = fn;
    s->arg = arg;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&a, WORKER_STACK);
    pthread_t t;
    int rc = pthread_create(&t, &a, th_entry, s);
    pthread_attr_destroy(&a);
    if (rc != 0) { free(s); return 0; }
    return 1;
}
#endif

static void (*g_worker_init)(NyxVM *vm);   /* задається один раз до першого spawn */

void nxh_concurrency_set_worker_init(void (*init)(NyxVM *vm)) { g_worker_init = init; }

/* InvalidCastException з C#: тип значення так, як його назвав би .NET */
static const char *net_type(NyxVal v)
{
    switch (nyx_type(v)) {
    case NYX_T_BOOL: return "System.Boolean";
    case NYX_T_NUMBER: return "System.Double";
    case NYX_T_STRING: return "System.String";
    case NYX_T_ARRAY: return "System.Collections.Generic.List`1[System.Object]";
    case NYX_T_MAP: return "NyxilumLang.Runtime.NxMap";
    case NYX_T_STRUCT: return "System.Collections.Generic.Dictionary`2[System.String,System.Object]";
    case NYX_T_FUNCTION: return "NyxilumLang.Runtime.NxFunctionRef";
    case NYX_T_COROUTINE: return "NyxilumLang.VM.NxCoroutine";
    default: return "System.Object";
    }
}

static int cast_error(NyxVM *vm, NyxVal v, const char *target)
{
    if (nyx_type(v) == NYX_T_NULL) return nyx_raise(vm, "Object reference not set to an instance of an object.");
    return nxh_raisef(vm, "Unable to cast object of type '%s' to type '%s'.", net_type(v), target);
}

static char *dup_str(const char *s)
{
    size_t n = strlen(s) + 1;
    char *r = malloc(n);
    memcpy(r, s, n);
    return r;
}

/* тайм-аут з другого аргументу: -1 - без обмеження */
static int timeout_arg(NyxVM *vm, int argc, const NyxVal *argv, int *ms)
{
    *ms = -1;
    if (argc < 2) return NYX_OK;
    int rc = nxh_int32(vm, argv[1], ms);
    if (rc != NYX_OK) return rc;
    if (*ms < -1)
        return nxh_raisef(vm, "Number must be either non-negative and less than or equal to Int32.MaxValue or -1. (Parameter 'timeout')");
    return NYX_OK;
}

/* ---------- воркер ---------- */
typedef struct Worker {
    Sync sync;
    int refs;                 /* потік + хендли в усіх VM + пакети */
    int done;
    /* вхід: заповнює батько до старту потоку, далі - лише потік воркера */
    unsigned char *prog; size_t prog_len;
    NyxPack *globals, *fn, **args; int nargs;
    /* вихід: пише потік воркера до done, далі - лише читання (під sync) */
    NyxPack *result;
    char *error;
    long long allocs;         /* виділення VM воркера - до лічильника того, хто приєднав */
    int allocs_taken;
} Worker;

static void worker_free(Worker *w)
{
    nyx_bytes_free(w->prog);
    nyx_pack_free(w->globals);
    nyx_pack_free(w->fn);
    for (int i = 0; i < w->nargs; i++) nyx_pack_free(w->args[i]);
    free(w->args);
    nyx_pack_free(w->result);
    free(w->error);
    sync_destroy(&w->sync);
    free(w);
}

static void worker_retain(void *ptr, void *ud)
{
    (void)ud;
    Worker *w = ptr;
    sync_lock(&w->sync);
    w->refs++;
    sync_unlock(&w->sync);
}

static void worker_release(void *ptr, void *ud)
{
    (void)ud;
    Worker *w = ptr;
    sync_lock(&w->sync);
    int last = --w->refs == 0;
    sync_unlock(&w->sync);
    if (last) worker_free(w);
}

static void worker_main(void *arg)
{
    Worker *w = arg;
    NyxVM *vm = nyx_new();
    nyx_allow(vm, NYX_ALLOW_ALL);   /* nx-next - інструмент, не пісочниця */
    if (g_worker_init) g_worker_init(vm);
    else nxh_register_concurrency(vm);
    NyxVal fn = nyx_null(), r = nyx_null();
    int nargs = w->nargs;
    NyxVal *args = calloc((size_t)(nargs ? nargs : 1), sizeof(NyxVal));
    int rc = nyx_load_bytes(vm, w->prog, w->prog_len);
    nyx_bytes_free(w->prog);
    w->prog = NULL;
    if (rc == NYX_OK) rc = nyx_ready(vm);
    /* DeepCopy у C# рахує скопійовані масиви/мапи/структури - тут їх рахує
     * VM воркера, а батько додає лічильник воркера при workerJoin */
    if (rc == NYX_OK) rc = nyx_unpack_globals(vm, w->globals, 1);
    if (rc == NYX_OK) rc = nyx_unpack(vm, w->fn, 1, &fn);
    if (rc == NYX_OK) nyx_pin(vm, fn);
    for (int i = 0; i < nargs && rc == NYX_OK; i++) {
        rc = nyx_unpack(vm, w->args[i], 1, &args[i]);
        if (rc == NYX_OK) nyx_pin(vm, args[i]);
    }
    nyx_pack_free(w->globals);
    nyx_pack_free(w->fn);
    for (int i = 0; i < nargs; i++) nyx_pack_free(w->args[i]);
    w->globals = w->fn = NULL;
    w->nargs = 0;
    if (rc == NYX_OK) rc = nyx_call_value(vm, fn, nargs, args, &r);
    free(args);
    NyxPack *result = NULL;
    char *error = NULL;
    if (rc == NYX_OK) {
        result = nyx_pack(vm, r);
        if (!result) error = dup_str(nyx_error(vm));
    } else error = dup_str(nyx_error(vm));
    nxh_flush(vm);
    int code = nyx_exit_code(vm);
    if (code >= 0) {   /* exit(n) у воркері завершує процес, як Environment.Exit */
        fflush(stdout);
        exit(code);
    }
    long long allocs = nyx_alloc_count(vm);
    nyx_free(vm);
    sync_lock(&w->sync);
    w->result = result;
    w->error = error;
    w->allocs = allocs;
    w->done = 1;
    sync_broadcast(&w->sync);
    sync_unlock(&w->sync);
    worker_release(w, NULL);
}

NXH_FN(n_spawn)
{
    NyxClass *cls = ud;
    NXH_NEED(1);
    if (nyx_type(argv[0]) != NYX_T_FUNCTION) return cast_error(vm, argv[0], "NyxilumLang.Runtime.NxFunctionRef");
    Worker *w = calloc(1, sizeof *w);
    sync_init(&w->sync);
    w->refs = 1;   /* потік */
    w->fn = nyx_pack(vm, argv[0]);
    int ok = w->fn != NULL;
    w->args = calloc((size_t)(argc > 1 ? argc - 1 : 1), sizeof(NyxPack *));
    for (int i = 1; i < argc && ok; i++) {
        w->args[w->nargs] = nyx_pack(vm, argv[i]);
        ok = w->args[w->nargs] != NULL;
        if (ok) w->nargs++;
    }
    if (ok) ok = (w->globals = nyx_pack_globals(vm)) != NULL;
    if (!ok) {
        char *m = dup_str(nyx_error(vm));
        worker_free(w);
        int rc = nyx_raise(vm, m);
        free(m);
        return rc;
    }
    w->prog = nyx_program_bytes(vm, &w->prog_len);
    NyxVal h = nyx_object(vm, cls, w);
    worker_retain(w, NULL);   /* посилання хендла - звільнить finalize */
    nxh_flush(vm);
    if (!thread_start_detached(worker_main, w)) {
        w->done = 1;
        w->error = dup_str("не вдалося запустити потік воркера");
        worker_release(w, NULL);
    }
    nyx_alloc_count_add(vm, 1);   /* RecordAllocation у C# */
    *ret = h;
    return NYX_OK;
}

NXH_FN(n_workerJoin)
{
    NyxClass *cls = ud;
    NXH_NEED(1);
    Worker *w = nyx_object_ptr(argv[0], cls);
    if (!w) return cast_error(vm, argv[0], "NyxilumLang.Runtime.Modules.NxWorker");
    int ms, rc = timeout_arg(vm, argc, argv, &ms);
    if (rc != NYX_OK) return rc;
    nxh_flush(vm);
    Deadline dl = deadline_after(ms);
    sync_lock(&w->sync);
    while (!w->done && sync_wait(&w->sync, ms, dl)) {}
    int done = w->done;
    long long allocs = 0;
    if (done && !w->allocs_taken) { allocs = w->allocs; w->allocs_taken = 1; }
    sync_unlock(&w->sync);
    if (!done)
        return nxh_raisef(vm, "workerJoin: тайм-аут %dмс — воркер ще не завершився (сам не зупинений, працює далі у фоні)", ms);
    nyx_alloc_count_add(vm, allocs);
    /* після done результат і помилка не змінюються - читати можна без м'ютекса */
    if (w->error) return nyx_raise(vm, w->error);
    rc = nyx_unpack(vm, w->result, 0, ret);
    return rc == NYX_OK ? NYX_OK : nyx_raise(vm, nyx_error(vm));
}

/* ---------- канал ---------- */
typedef struct Chan {
    Sync sync;
    int refs;
    NyxPack **q;
    size_t head, n, cap;      /* кільцева черга */
} Chan;

static void chan_retain(void *ptr, void *ud)
{
    (void)ud;
    Chan *c = ptr;
    sync_lock(&c->sync);
    c->refs++;
    sync_unlock(&c->sync);
}

static void chan_release(void *ptr, void *ud)
{
    (void)ud;
    Chan *c = ptr;
    sync_lock(&c->sync);
    int last = --c->refs == 0;
    sync_unlock(&c->sync);
    if (!last) return;
    for (size_t i = 0; i < c->n; i++) nyx_pack_free(c->q[(c->head + i) % c->cap]);
    free(c->q);
    sync_destroy(&c->sync);
    free(c);
}

NXH_FN(n_newChannel)
{
    (void)argc; (void)argv;
    Chan *c = calloc(1, sizeof *c);
    sync_init(&c->sync);
    c->refs = 1;   /* хендл - звільнить finalize */
    nyx_alloc_count_add(vm, 1);
    *ret = nyx_object(vm, (NyxClass *)ud, c);
    return NYX_OK;
}

NXH_FN(n_channelSend)
{
    NXH_NEED(2);
    Chan *c = nyx_object_ptr(argv[0], (NyxClass *)ud);
    if (!c) return cast_error(vm, argv[0], "NyxilumLang.Runtime.Modules.NxChannel");
    NyxPack *p = nyx_pack(vm, argv[1]);
    if (!p) return nyx_raise(vm, nyx_error(vm));
    nxh_flush(vm);
    sync_lock(&c->sync);
    if (c->n == c->cap) {
        size_t ncap = c->cap ? c->cap * 2 : 8;
        NyxPack **q = malloc(ncap * sizeof *q);
        for (size_t i = 0; i < c->n; i++) q[i] = c->q[(c->head + i) % c->cap];
        free(c->q);
        c->q = q;
        c->head = 0;
        c->cap = ncap;
    }
    c->q[(c->head + c->n) % c->cap] = p;
    c->n++;
    sync_broadcast(&c->sync);
    sync_unlock(&c->sync);
    *ret = nyx_null();
    return NYX_OK;
}

NXH_FN(n_channelReceive)
{
    NXH_NEED(1);
    Chan *c = nyx_object_ptr(argv[0], (NyxClass *)ud);
    if (!c) return cast_error(vm, argv[0], "NyxilumLang.Runtime.Modules.NxChannel");
    int ms, rc = timeout_arg(vm, argc, argv, &ms);
    if (rc != NYX_OK) return rc;
    nxh_flush(vm);
    Deadline dl = deadline_after(ms);
    sync_lock(&c->sync);
    while (c->n == 0 && sync_wait(&c->sync, ms, dl)) {}
    NyxPack *p = NULL;
    int got = c->n > 0;
    if (got) {
        p = c->q[c->head];
        c->head = (c->head + 1) % c->cap;
        c->n--;
    }
    sync_unlock(&c->sync);
    *ret = nyx_null();
    if (!got) return NYX_OK;   /* тайм-аут - null, як TryTake */
    rc = nyx_unpack(vm, p, 1, ret);
    nyx_pack_free(p);
    return rc == NYX_OK ? NYX_OK : nyx_raise(vm, nyx_error(vm));
}

void nxh_register_concurrency(NyxVM *vm)
{
    /* класи - свої в кожній VM (ud функцій), спільні лише C-структури */
    NyxClass *wc = nyx_class_new(vm, "NxWorker", worker_release, NULL);
    nyx_class_shareable(wc, worker_retain);
    NyxClass *cc = nyx_class_new(vm, "NxChannel", chan_release, NULL);
    nyx_class_shareable(cc, chan_retain);
    nyx_register(vm, "spawn", -1, n_spawn, wc);
    nyx_register(vm, "workerJoin", -1, n_workerJoin, wc);
    nyx_register(vm, "newChannel", -1, n_newChannel, cc);
    nyx_register(vm, "channelSend", -1, n_channelSend, cc);
    nyx_register(vm, "channelReceive", -1, n_channelReceive, cc);
}
