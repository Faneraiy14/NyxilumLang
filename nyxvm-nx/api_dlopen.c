// libnyxvm-nx.so через dlopen/dlsym (H6 крок 4): господар НЕ лінкується з бібліотекою - так її
// вантажать інші мови (Python ctypes, рушії з плагінами). Дві VM у двох потоках одночасно:
// скрипт компілюється з тексту (вшитий компілятор), викликає C-колбек, C викликає функцію скрипта.
// Контракт: nyx_free усіх VM до dlclose (build_lib.sh).
// Запуск: api_dlopen ШЛЯХ/libnyxvm-nx.so
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include "nyxvm.h"

#define FN(name) static __typeof__(name) *p_##name
FN(nyx_new); FN(nyx_free); FN(nyx_load_source); FN(nyx_run); FN(nyx_call); FN(nyx_error);
FN(nyx_register); FN(nyx_number); FN(nyx_to_number); FN(nyx_to_string); FN(nyx_string);

static const char *SRC =
    "extern func fromC(i)\n"
    "func fib(n) { if n < 2 { return n } return fib(n - 1) + fib(n - 2) }\n"
    "func run(k) {\n"
    "    var s = \"\"\n"
    "    for i in 0..k { s = s + toString(fromC(i)) }\n"
    "    return toString(fib(20)) + \":\" + s\n"
    "}\n";

// колбек господаря: fromC(i) = i * множник цієї VM
static int from_c(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud) {
    (void)vm; (void)argc;
    *ret = p_nyx_number(p_nyx_to_number(argv[0]) * *(double *)ud);
    return NYX_OK;
}

typedef struct { double mul; char out[256]; int rc; } Job;

static void *work(void *arg) {
    Job *j = arg;
    for (int round = 0; round < 20; round++) {   // багато кіл new..free - і глобальний стан бібліотеки
        NyxVM *vm = p_nyx_new();
        if (!vm) { j->rc = 1; snprintf(j->out, sizeof j->out, "nyx_new = NULL"); return NULL; }
        NyxVal k = p_nyx_number(5), r;
        if (p_nyx_register(vm, "fromC", 1, from_c, &j->mul) != NYX_OK ||
            p_nyx_load_source(vm, "dl.nx", SRC, strlen(SRC)) != NYX_OK ||
            p_nyx_run(vm) != NYX_OK || p_nyx_call(vm, "run", 1, &k, &r) != NYX_OK) {
            j->rc = 1; snprintf(j->out, sizeof j->out, "помилка: %s", p_nyx_error(vm));
            p_nyx_free(vm); return NULL;
        }
        snprintf(j->out, sizeof j->out, "%s", p_nyx_to_string(vm, r));
        p_nyx_free(vm);
    }
    return NULL;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "api_dlopen ШЛЯХ/libnyxvm-nx.so\n"); return 2; }
    void *h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!h) { printf("❌ dlopen: %s\n", dlerror()); return 1; }
#define LOAD(name) if (!(p_##name = (__typeof__(p_##name))dlsym(h, #name))) { printf("❌ dlsym %s\n", #name); return 1; }
    LOAD(nyx_new); LOAD(nyx_free); LOAD(nyx_load_source); LOAD(nyx_run); LOAD(nyx_call); LOAD(nyx_error);
    LOAD(nyx_register); LOAD(nyx_number); LOAD(nyx_to_number); LOAD(nyx_to_string); LOAD(nyx_string);
    // внутрішні символи (прелюдія, модулі VM) назовні не видно
    if (dlsym(h, "__nx_alloc") || dlsym(h, "exit") || dlsym(h, "vmNew")) { printf("❌ внутрішній символ видно через dlsym\n"); return 1; }

    Job a = { .mul = 2 }, b = { .mul = 3 };
    pthread_t ta, tb;
    if (pthread_create(&ta, NULL, work, &a) != 0) { printf("❌ pthread_create\n"); return 1; }
    if (pthread_create(&tb, NULL, work, &b) != 0) { printf("❌ pthread_create\n"); return 1; }
    pthread_join(ta, NULL);
    pthread_join(tb, NULL);
    const char *wa = "6765:02468", *wb = "6765:036912";
    if (a.rc || b.rc || strcmp(a.out, wa) || strcmp(b.out, wb)) {
        printf("❌ dlopen: потік 1 «%s» (треба %s), потік 2 «%s» (треба %s)\n", a.out, wa, b.out, wb);
        return 1;
    }
    if (dlclose(h) != 0) { printf("❌ dlclose: %s\n", dlerror()); return 1; }
    printf("✅ dlopen/dlsym libnyxvm-nx.so: 2 потоки x 20 VM (компіляція з тексту, C-колбек), dlclose\n");
    return 0;
}
