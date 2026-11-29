/* Гаряче перезавантаження nyxvm (Фаза E7): v1 -> зіпсований файл -> v2 ->
 * v1, стан (var state) зберігається, функції-значення знаходяться за
 * іменем у новій версії, лямбди й призупинені корутини - зрозуміла
 * помилка, а не стрибок у чужий код.
 * Запуск: reload_test v1.nxb v2.nxb v3.nxb [stress]  (крок у ci.yml) */
#include "nyxvm.h"
#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("❌ %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char *v1, *v2;

/* скрипт викликає програму, а та пробує перезавантажити - не можна */
static int f_reload_inside(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)argc; (void)argv; (void)ud;
    int rc = nyx_reload_file(vm, v2);
    *ret = nyx_number(rc);
    return NYX_OK;
}

static double num_call(NyxVM *vm, const char *fn)
{
    NyxVal r;
    int rc = nyx_call(vm, fn, 0, NULL, &r);
    CHECK(rc == NYX_OK, "%s: %s", fn, nyx_error(vm));
    return rc == NYX_OK ? nyx_to_number(r) : -1;
}

static const char *str_call_value(NyxVM *vm, NyxVal fn, int *rc)
{
    NyxVal r;
    *rc = nyx_call_value(vm, fn, 0, NULL, &r);
    return *rc == NYX_OK ? nyx_to_string(vm, r) : nyx_error(vm);
}

int main(int argc, char **argv)
{
    if (argc < 4) { fprintf(stderr, "використання: reload_test v1.nxb v2.nxb v3.nxb [stress]\n"); return 2; }
    v1 = argv[1]; v2 = argv[2];
    const char *v3 = argv[3];
    NyxVM *vm = nyx_new();
    if (argc > 4 && strcmp(argv[4], "stress") == 0) nyx_gc_set_stress(vm, 2);
    nyx_register(vm, "спробуватиПерезавантажити", 0, f_reload_inside, NULL);
    CHECK(nyx_load_file(vm, v1) == NYX_OK, "load v1: %s", nyx_error(vm));
    CHECK(nyx_run(vm) == NYX_OK, "run v1: %s", nyx_error(vm));

    /* 1. v1 працює: кадри 1..3 */
    double r = 0;
    for (int i = 0; i < 3; i++) r = num_call(vm, "крок");
    CHECK(r == 103, "v1 крок -> %g", r);

    /* програма тримає значення зі старої версії */
    NyxVal cb, lam, co_susp, co_new, out;
    CHECK(nyx_call(vm, "даймКолбек", 0, NULL, &cb) == NYX_OK, "даймКолбек");
    int p_cb = nyx_pin(vm, cb);
    CHECK(nyx_call(vm, "даймЛямбду", 0, NULL, &lam) == NYX_OK, "даймЛямбду");
    int p_lam = nyx_pin(vm, lam);
    CHECK(nyx_coroutine(vm, "сцена", 0, NULL, &co_susp) == NYX_OK, "coroutine");
    int p_cs = nyx_pin(vm, co_susp);
    CHECK(nyx_resume(vm, co_susp, nyx_null(), &out) == NYX_OK && nyx_to_number(out) == 1, "resume v1");
    CHECK(nyx_coroutine(vm, "сцена", 0, NULL, &co_new) == NYX_OK, "coroutine 2");
    int p_cn = nyx_pin(vm, co_new);

    /* 2. зсередини виклику скрипта перезавантажувати не можна */
    CHECK(num_call(vm, "зсередини") == NYX_ERR_LOAD, "reload з C-функції під час виконання скрипта дозволено");

    /* 3. зіпсований файл і файл з незареєстрованою extern - стара версія живе */
    static const unsigned char junk[] = "NXB\0це не байткод";
    CHECK(nyx_reload_bytes(vm, junk, sizeof junk) == NYX_ERR_LOAD, "зіпсований файл прийнято");
    CHECK(num_call(vm, "крок") == 104, "після зіпсованого файлу v1 не працює");
    int rc = nyx_reload_file(vm, v3);
    CHECK(rc == NYX_ERR_LOAD && strstr(nyx_error(vm), "незареєстрована"), "v3: %d %s", rc, nyx_error(vm));
    CHECK(num_call(vm, "крок") == 105, "після відмови v3 v1 не працює");
    CHECK(nyx_reload_file(vm, "нема-такого.nxb") == NYX_ERR_LOAD, "неіснуючий файл прийнято");
    CHECK(num_call(vm, "крок") == 106, "після неіснуючого файлу v1 не працює");
    printf("✅ відмови перезавантаження: стара версія працює (крок = 106)\n");

    /* 4. v2: стан зберігся (кадри 6, історія з 6 записів), решта - нове */
    CHECK(nyx_reload_file(vm, v2) == NYX_OK, "reload v2: %s", nyx_error(vm));
    r = num_call(vm, "крок");
    CHECK(r == 216, "v2 крок -> %g (чекали 200 + 6 + 10)", r);
    CHECK(num_call(vm, "довжинаІсторії") == 7, "історія не збереглась");
    NyxVal g;
    CHECK(nyx_get_global(vm, "версія", &g) && nyx_to_number(g) == 2, "звичайна глобальна не оновилась");
    CHECK(nyx_get_global(vm, "новий", &g) && strcmp(nyx_to_string(vm, g), "з'явився у v2") == 0, "новий стан не ініціалізовано");
    printf("✅ v2: стан зберігся, код новий (крок = %g)\n", r);

    /* 5. значення зі старої версії */
    const char *s = str_call_value(vm, nyx_pinned(vm, p_cb), &rc);
    CHECK(rc == NYX_OK && strcmp(s, "колбек v2") == 0, "іменована функція з v1: %s", s);
    s = str_call_value(vm, nyx_pinned(vm, p_lam), &rc);
    CHECK(rc == NYX_ERR_RUNTIME && strstr(s, "попередній версії"), "лямбда з v1: %d %s", rc, s);
    rc = nyx_resume(vm, nyx_pinned(vm, p_cs), nyx_null(), &out);
    CHECK(rc == NYX_ERR_RUNTIME && strstr(nyx_error(vm), "призупинена"), "призупинена корутина з v1: %d %s", rc, nyx_error(vm));
    CHECK(nyx_coroutine_done(nyx_pinned(vm, p_cs)), "призупинена корутина з v1 не мертва");
    rc = nyx_resume(vm, nyx_pinned(vm, p_cn), nyx_null(), &out);
    CHECK(rc == NYX_OK && nyx_to_number(out) == 10, "незапущена корутина з v1 має стартувати з v2: %d %s", rc, nyx_error(vm));
    printf("✅ значення з v1: іменована -> v2, лямбда і призупинена корутина -> зрозуміла помилка\n");

    /* 6. назад на v1: стан той самий (кадри 16) */
    CHECK(nyx_reload_file(vm, v1) == NYX_OK, "reload v1: %s", nyx_error(vm));
    r = num_call(vm, "крок");
    CHECK(r == 117, "знову v1 крок -> %g", r);
    /* багато перезавантажень поспіль - VM жива, стан росте лише від кроків */
    for (int i = 0; i < 50; i++) {
        CHECK(nyx_reload_file(vm, i % 2 ? v1 : v2) == NYX_OK, "reload #%d: %s", i, nyx_error(vm));
        num_call(vm, "крок");
    }
    nyx_gc_collect(vm);
    r = num_call(vm, "крок");
    CHECK(r == 100 + 17 + 25 * 1 + 25 * 10 + 1, "після 50 перезавантажень крок -> %g", r);
    printf("✅ v1 <-> v2 50 разів: стан цілий (крок = %g)\n", r);

    nyx_unpin(vm, p_cb); nyx_unpin(vm, p_lam); nyx_unpin(vm, p_cs); nyx_unpin(vm, p_cn);
    nyx_free(vm);
    printf("%s перезавантаження: %d перевірок, провалено %d\n", fails ? "❌" : "✅", checks, fails);
    return fails ? 1 : 0;
}
