/* Перевірка витоків nyxvm-nx (H6 крок 3b): кожен виклик C API багато разів - nyx_new, реєстрація,
 * класи й об'єкти, завантаження .nxb і тексту .nx (вшитий компілятор), виклики, помилки,
 * корутини, закріплення, пакети між VM, перезавантаження - і nyx_free. Купа nyxvm-nx (mmap,
 * не malloc) після кожного кола має повертатися до того самого числа байтів
 * (nyx_nx_heap_in_use - діагностика nyxvm-nx, не з nyxvm.h).
 * Запуск: api_leak api_test.nxb (той самий, що для tests/nyxvm/api/api_test.c) */
#include "nyxvm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

long long nyx_nx_heap_in_use(void);

static int fin;
static void obj_free(void *p, void *ud) { (void)p; (void)ud; fin++; }
static void obj_retain(void *p, void *ud) { (void)p; (void)ud; }
static NyxClass *cls;

static int f_add(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)vm; (void)argc; (void)ud;
    *ret = nyx_number(nyx_to_number(argv[0]) + nyx_to_number(argv[1]));
    return NYX_OK;
}
static int f_cnt(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)vm; (void)argc; (void)argv; (void)ud;
    *ret = nyx_number(1);
    return NYX_OK;
}
static int f_fail(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)argc; (void)argv; (void)ret; (void)ud;
    return nyx_raise(vm, "з C");
}
static int f_point(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)argc; (void)argv; (void)ud;
    *ret = nyx_object(vm, cls, NULL);
    return NYX_OK;
}
static int f_collect(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)argc; (void)argv; (void)ud; (void)ret;
    nyx_gc_collect(vm);
    return NYX_OK;
}
static int f_rev(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)argc; (void)ud;
    size_t n;
    const uint16_t *c = nyx_string_chars(argv[0], &n);
    *ret = c ? nyx_string_utf16(vm, c, n) : nyx_string_n(vm, "x\0y", 3);
    return NYX_OK;
}
static int f_flush(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)argc; (void)argv; (void)ud; (void)ret;
    nyx_flush(vm);
    return NYX_OK;
}
static int m_any(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)vm; (void)argc; (void)argv; (void)ud;
    *ret = nyx_number(1);
    return NYX_OK;
}

static void round_trip(const char *nxb)
{
    NyxVM *vm = nyx_new();
    nyx_register(vm, "додати", 2, f_add, NULL);
    nyx_register(vm, "лічильник", 0, f_cnt, NULL);
    nyx_register(vm, "впасти", 1, f_fail, NULL);
    nyx_register(vm, "новаТочка", 2, f_point, NULL);
    nyx_register(vm, "зібрати", 1, f_collect, NULL);
    nyx_register(vm, "навпаки16", 1, f_rev, NULL);
    nyx_register(vm, "скинутиВивід", 0, f_flush, NULL);
    cls = nyx_class_new(vm, "Точка", obj_free, NULL);
    nyx_class_method(cls, "зсунути", 2, m_any, NULL);
    nyx_class_method(cls, "довжина", 0, m_any, NULL);
    nyx_class_shareable(cls, obj_retain);
    if (nyx_load_file(vm, nxb) != NYX_OK || nyx_run(vm) != NYX_OK) { printf("api_leak: %s\n", nyx_error(vm)); exit(2); }
    NyxVal r, a[2];
    a[0] = nyx_number(2); a[1] = nyx_number(3);
    nyx_call(vm, "сума", 2, a, &r);
    a[0] = nyx_string(vm, "світе");
    nyx_call(vm, "привітати", 1, a, &r);
    nyx_to_string(vm, r);
    nyx_call(vm, "перехопити", 0, NULL, &r);
    a[0] = nyx_string_n(vm, "рядок\0з нулем", 24);
    nyx_call(vm, "навпакиЗC", 1, a, &r);
    nyx_call(vm, "помилка", 0, NULL, &r);
    nyx_call(vm, "немаТакої", 0, NULL, &r);
    a[0] = nyx_number(7);
    nyx_call(vm, "замикання", 1, a, &r);
    int pin = nyx_pin(vm, r);
    NyxPack *pk = nyx_pack(vm, nyx_pinned(vm, pin));
    nyx_unpin(vm, pin);
    a[0] = nyx_number(300);
    nyx_call(vm, "сміття", 1, a, &r);
    NyxVal co, out;
    a[0] = nyx_string(vm, "Ая");
    nyx_coroutine(vm, "сцена", 1, a, &co);
    int cp = nyx_pin(vm, co);
    nyx_resume(vm, nyx_pinned(vm, cp), nyx_number(0.25), &out);   /* лишається призупиненою */
    nyx_gc_collect(vm);
    NyxPack *gp = nyx_pack_globals(vm);
    nyx_profile(vm, 1);
    a[0] = nyx_number(1); a[1] = nyx_number(2);
    nyx_call(vm, "сума", 2, a, &r);
    nyx_profile(vm, 0);
    nyx_profile_report(vm);
    size_t n;
    unsigned char *img = nyx_program_bytes(vm, &n);
    nyx_reload_bytes(vm, img, n);          /* ту саму програму - знову */
    nyx_reload_bytes(vm, img, 5);          /* зіпсована - стара лишається */

    NyxVM *w = nyx_new();
    nyx_register(w, "додати", 2, f_add, NULL);
    nyx_register(w, "лічильник", 0, f_cnt, NULL);
    nyx_register(w, "впасти", 1, f_fail, NULL);
    nyx_register(w, "новаТочка", 2, f_point, NULL);
    nyx_register(w, "зібрати", 1, f_collect, NULL);
    nyx_register(w, "навпаки16", 1, f_rev, NULL);
    nyx_register(w, "скинутиВивід", 0, f_flush, NULL);
    nyx_class_new(w, "Точка", obj_free, NULL);
    nyx_load_bytes(w, img, n);
    nyx_ready(w);
    nyx_unpack_globals(w, gp, 1);
    nyx_unpack(w, pk, 0, &r);
    a[0] = nyx_number(6);
    nyx_call_value(w, r, 1, a, &r);
    nyx_free(w);
    nyx_pack_free(pk);
    nyx_pack_free(gp);
    nyx_bytes_free(img);
    nyx_free(vm);

    /* текст .nx: вшитий компілятор у своїй VM */
    vm = nyx_new();
    const char *src = "import \"strings\"\nfunc f() { return padLeft(\"7\", 3, \"0\") }\nvar x = [1, {\"a\": 2}]\n";
    nyx_load_source(vm, "a.nx", src, strlen(src));
    nyx_run(vm);
    nyx_call(vm, "f", 0, NULL, &r);
    nyx_free(vm);
    /* довга константа (окремий mmap) і довгі рядки програми: блоки, відкладені для повторного вжитку, теж звільняються */
    vm = nyx_new();
    static char big[90000];
    memcpy(big, "var s = \"", 9);
    memset(big + 9, 'a', 70000);
    strcpy(big + 70009, "\"\nvar t = \"\"\nfor i in 0..200 { t = s + \"x\" }\n");
    if (nyx_load_source(vm, "c.nx", big, strlen(big)) != NYX_OK || nyx_run(vm) != NYX_OK) { printf("api_leak: %s\n", nyx_error(vm)); exit(2); }
    nyx_free(vm);

    /* текст циклічного значення не має обрізати текст наступного */
    vm = nyx_new();
    src = "func c() { var a = [1]\nappend(a, a)\nappend(a, a)\nreturn a }\nfunc d() { return [2, 3] }\n";
    if (nyx_load_source(vm, "e.nx", src, strlen(src)) != NYX_OK || nyx_run(vm) != NYX_OK) { printf("api_leak: %s\n", nyx_error(vm)); exit(2); }
    NyxVal cyc, plain;
    nyx_call(vm, "c", 0, NULL, &cyc);
    nyx_to_string(vm, cyc);
    nyx_call(vm, "d", 0, NULL, &plain);
    nyx_call(vm, "c", 0, NULL, &cyc);
    nyx_call(vm, "d", 0, NULL, &plain);
    int keep = nyx_pin(vm, plain);
    nyx_to_string(vm, cyc);
    if (strcmp(nyx_to_string(vm, plain), "[2, 3]")) { printf("❌ nyx_to_string після циклічного: %s\n", nyx_to_string(vm, plain)); exit(1); }
    nyx_unpin(vm, keep);
    nyx_free(vm);
    vm = nyx_new();
    src = "func f( {\n";
    nyx_load_source(vm, "b.nx", src, strlen(src));
    nyx_free(vm);
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "api_leak файл.nxb [кіл]\n"); return 2; }
    int rounds = argc > 2 ? atoi(argv[2]) : 12;
    long long base = 0, cur = 0, worst = 0;
    for (int i = 0; i < rounds; i++) {
        round_trip(argv[1]);
        cur = nyx_nx_heap_in_use();
        if (i == 1) base = cur;              /* перше коло - одноразове (таблиці, вшиті файли) */
        if (i > 1 && cur - base > worst) worst = cur - base;
    }
    if (worst > 0) { printf("❌ api_leak: купа росте на %lld байт за %d кіл\n", worst, rounds - 2); return 1; }
    printf("✅ api_leak: %d кіл, купа повертається до %lld байт\n", rounds, base);
    return 0;
}
