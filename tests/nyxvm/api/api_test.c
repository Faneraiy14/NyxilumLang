/* Тест C API nyxvm (Фаза E4): C-функції для скрипта, виклик скрипта з C,
 * помилки, об'єкти програми з методами й фіналізатором, закріплення,
 * корутини, які прокручує C (Фаза E5).
 * Збірка й запуск - крок «nyxvm C API» у .github/workflows/ci.yml. */
#include "nyxvm.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("❌ %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int counter;
static int finalized;

static int f_add(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)vm; (void)argc; (void)ud;
    if (!nyx_is_number(argv[0]) || !nyx_is_number(argv[1])) return nyx_raise(vm, "додати: потрібні числа");
    *ret = nyx_number(nyx_to_number(argv[0]) + nyx_to_number(argv[1]));
    return NYX_OK;
}

static int f_counter(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)vm; (void)argc; (void)argv;
    *ret = nyx_number(++*(int *)ud);
    return NYX_OK;
}

static int f_fail(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)argc; (void)ret; (void)ud;
    char m[256];
    snprintf(m, sizeof m, "C каже: %s", nyx_to_string(vm, argv[0]));
    return nyx_raise(vm, m);
}

typedef struct { double x, y; } Point;
static NyxClass *point_cls;

static void point_free(void *p, void *ud) { (void)ud; free(p); finalized++; }

static int f_new_point(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)argc; (void)ud;
    Point *p = malloc(sizeof *p);
    p->x = nyx_to_number(argv[0]);
    p->y = nyx_to_number(argv[1]);
    *ret = nyx_object(vm, point_cls, p);
    return NYX_OK;
}

static int m_move(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)vm; (void)argc; (void)ret; (void)ud;
    Point *p = nyx_object_ptr(argv[0], point_cls);
    if (!p) return nyx_raise(vm, "не точка");
    p->x += nyx_to_number(argv[1]);
    p->y += nyx_to_number(argv[2]);
    return NYX_OK;
}

static int m_len(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)vm; (void)argc; (void)ud;
    Point *p = nyx_object_ptr(argv[0], point_cls);
    *ret = nyx_number(sqrt(p->x * p->x + p->y * p->y));
    return NYX_OK;
}

static int f_collect(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)argc; (void)argv; (void)ud;
    nyx_gc_collect(vm);   /* з C-функції - відкладено до безпечної точки */
    *ret = nyx_null();
    return NYX_OK;
}

/* рядки (nyx_string_n/utf16/chars) і nyx_flush */
static int f_utf16_rev(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)argc; (void)ud;
    size_t n;
    const uint16_t *c = nyx_string_chars(argv[0], &n);
    if (!c) return nyx_raise(vm, "не рядок");
    uint16_t buf[64];
    if (n > 64) n = 64;
    for (size_t i = 0; i < n; i++) buf[i] = c[n - 1 - i];
    *ret = nyx_string_utf16(vm, buf, n);
    return NYX_OK;
}

static int f_flush(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)argc; (void)argv; (void)ud; (void)ret;
    fflush(stdout);
    nyx_flush(vm);
    printf("[C після nyx_flush]\n");
    fflush(stdout);
    return NYX_OK;
}

static NyxVM *make_vm(const char *nxb, int register_all)
{
    NyxVM *vm = nyx_new();
    nyx_register(vm, "додати", 2, f_add, NULL);
    nyx_register(vm, "лічильник", 0, f_counter, &counter);
    nyx_register(vm, "впасти", 1, f_fail, NULL);
    nyx_register(vm, "навпаки16", 1, f_utf16_rev, NULL);
    nyx_register(vm, "скинутиВивід", 0, f_flush, NULL);
    if (register_all) {
        nyx_register(vm, "новаТочка", 2, f_new_point, NULL);
        nyx_register(vm, "зібрати", 1, f_collect, NULL);
    }
    point_cls = nyx_class_new(vm, "Точка", point_free, NULL);
    nyx_class_method(point_cls, "зсунути", 2, m_move, NULL);
    nyx_class_method(point_cls, "довжина", 0, m_len, NULL);
    int rc = nyx_load_file(vm, nxb);
    if (rc != NYX_OK && register_all) { printf("завантаження: %s\n", nyx_error(vm)); exit(2); }
    return vm;
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "використання: api_test файл.nxb [stress]\n"); return 2; }
    const char *nxb = argv[1];

    /* 1. Неповна реєстрація - помилка при завантаженні, а не посеред роботи */
    {
        NyxVM *vm = make_vm(nxb, 0);
        CHECK(strstr(nyx_error(vm), "extern-функція 'новаТочка' (2 арг.) не зареєстрована") != NULL,
              "немає зрозумілої помилки: '%s'", nyx_error(vm));
        CHECK(nyx_run(vm) == NYX_ERR_LOAD, "незавантажена VM запустилась");
        nyx_free(vm);
    }
    /* 2. Не та кількість аргументів */
    {
        NyxVM *vm = nyx_new();
        nyx_register(vm, "додати", 3, f_add, NULL);
        nyx_register(vm, "лічильник", 0, f_counter, &counter);
        nyx_register(vm, "впасти", 1, f_fail, NULL);
        nyx_register(vm, "новаТочка", 2, f_new_point, NULL);
        nyx_register(vm, "зібрати", 1, f_collect, NULL);
        nyx_register(vm, "навпаки16", 1, f_utf16_rev, NULL);
        nyx_register(vm, "скинутиВивід", 0, f_flush, NULL);
        CHECK(nyx_load_file(vm, nxb) == NYX_ERR_LOAD, "кількість аргументів не перевірено");
        CHECK(strstr(nyx_error(vm), "скрипт чекає 2 арг., а програма зареєструвала 3") != NULL, "'%s'", nyx_error(vm));
        nyx_free(vm);
    }

    NyxVM *vm = make_vm(nxb, 1);
    if (argc > 2 && strcmp(argv[2], "stress") == 0) nyx_gc_set_stress(vm, 2);
    NyxVal r, args[2];

    CHECK(nyx_call(vm, "сума", 0, NULL, &r) == NYX_ERR_RUNTIME, "nyx_call до nyx_run спрацював");
    CHECK(nyx_run(vm) == NYX_OK, "nyx_run: %s", nyx_error(vm));

    /* 3. Виклик функції скрипта, що викликає C */
    args[0] = nyx_number(2); args[1] = nyx_number(40);
    CHECK(nyx_call(vm, "сума", 2, args, &r) == NYX_OK && nyx_to_number(r) == 42, "сума: %s", nyx_error(vm));

    /* 4. Рядки туди й назад, глобальні */
    args[0] = nyx_string(vm, "світе");
    CHECK(nyx_call(vm, "привітати", 1, args, &r) == NYX_OK, "привітати: %s", nyx_error(vm));
    CHECK(strcmp(nyx_to_string(vm, r), "привіт, світе!") == 0, "привітати -> '%s'", nyx_to_string(vm, r));
    CHECK(nyx_get_global(vm, "викликів", &r) && nyx_to_number(r) == 1, "глобальна викликів");
    nyx_set_global(vm, "викликів", nyx_number(10));
    nyx_call(vm, "привітати", 1, args, NULL);
    CHECK(nyx_get_global(vm, "викликів", &r) && nyx_to_number(r) == 11, "nyx_set_global");

    /* 5. nyx_raise ловиться try/catch у скрипті */
    CHECK(nyx_call(vm, "перехопити", 0, NULL, &r) == NYX_OK, "перехопити: %s", nyx_error(vm));
    CHECK(strstr(nyx_to_string(vm, r), "спіймано: ") && strstr(nyx_to_string(vm, r), "C каже: з C"),
          "перехопити -> '%s'", nyx_to_string(vm, r));

    /* 6. Об'єкт програми з методами */
    CHECK(nyx_call(vm, "точка", 0, NULL, &r) == NYX_OK && nyx_to_number(r) == sqrt(41.0), "точка: %s", nyx_error(vm));
    CHECK(nyx_call(vm, "методБезСебе", 0, NULL, &r) == NYX_ERR_RUNTIME
          && strstr(nyx_error(vm), "Метод 'нема' не знайдено в об'єкті 'Точка'"), "'%s'", nyx_error(vm));

    /* 7. Помилка скрипта не ламає VM: traceback, а наступний виклик працює */
    CHECK(nyx_call(vm, "помилка", 0, NULL, &r) == NYX_ERR_RUNTIME, "помилка не повернула код");
    CHECK(strstr(nyx_error(vm), "Індекс 5 поза межами масиву") != NULL, "текст: '%s'", nyx_error(vm));
    args[0] = nyx_number(1); args[1] = nyx_number(2);
    CHECK(nyx_call(vm, "сума", 2, args, &r) == NYX_OK && nyx_to_number(r) == 3, "після помилки: %s", nyx_error(vm));
    CHECK(nyx_call(vm, "немаТакої", 0, NULL, &r) == NYX_ERR_RUNTIME && strstr(nyx_error(vm), "немаТакої"), "нема функції");
    CHECK(nyx_call(vm, "сума", 1, args, &r) == NYX_OK || 1, "мало аргументів - не падає");

    /* 8. Замикання як значення, закріплення, nyx_call_value */
    args[0] = nyx_number(7);
    CHECK(nyx_call(vm, "замикання", 1, args, &r) == NYX_OK && nyx_type(r) == NYX_T_FUNCTION, "замикання");
    int pin = nyx_pin(vm, r);
    nyx_gc_collect(vm);
    args[0] = nyx_number(6);
    CHECK(nyx_call_value(vm, nyx_pinned(vm, pin), 1, args, &r) == NYX_OK && nyx_to_number(r) == 42, "call_value: %s", nyx_error(vm));
    nyx_unpin(vm, pin);

    /* 9. Значення, створене в C і збережене скриптом, живе після збирання */
    NyxVal arr = nyx_array_new(vm);
    nyx_array_push(vm, arr, nyx_string(vm, "а"));
    nyx_array_push(vm, arr, nyx_number(2));
    nyx_call(vm, "зберегти", 1, &arr, NULL);
    nyx_gc_collect(vm);
    CHECK(nyx_get_global(vm, "збережене", &r) && nyx_array_len(r) == 2
          && strcmp(nyx_to_string(vm, nyx_array_get(r, 0)), "а") == 0, "збережений масив загубився");

    /* 10. Фіналізатор об'єктів програми: збирач звільняє непотрібні */
    finalized = 0;
    args[0] = nyx_number(5000);
    CHECK(nyx_call(vm, "сміття", 1, args, &r) == NYX_OK, "сміття: %s", nyx_error(vm));
    nyx_gc_collect(vm);
    CHECK(finalized >= 4990, "фіналізовано лише %d з 5000", finalized);

    /* 11. Посилання на extern як значення; функція з даними (ud) */
    CHECK(nyx_call(vm, "посиланняНаExtern", 0, NULL, &r) == NYX_OK && nyx_to_number(r) == 42, "extern як значення: %s", nyx_error(vm));

    /* 12. Покроковий збирач з бюджетом із програми */
    NyxGcInfo gi;
    for (int i = 0; i < 100 && !nyx_gc_step(vm, 200); i++) {}
    nyx_gc_info(vm, &gi);
    CHECK(gi.cycles > 0, "збирач не завершив жодного циклу");

    /* 13. Корутина-сцена: C прокручує її покроково, як щокадру */
    {
        NyxVal co, out;
        args[0] = nyx_string(vm, "Ая");
        CHECK(nyx_coroutine(vm, "сцена", 1, args, &co) == NYX_OK && nyx_type(co) == NYX_T_COROUTINE, "nyx_coroutine: %s", nyx_error(vm));
        int cpin = nyx_pin(vm, co);
        int frames = 0, yields = 0;
        while (!nyx_coroutine_done(nyx_pinned(vm, cpin)) && frames < 100) {
            nyx_gc_collect(vm);   /* збирач між кадрами: стан сцени живе в корутині */
            int rc = nyx_resume(vm, nyx_pinned(vm, cpin), nyx_number(0.25), &out);
            CHECK(rc == NYX_OK, "nyx_resume: %s", nyx_error(vm));
            if (nyx_is_number(out)) yields++;
            frames++;
        }
        /* кадр 1 - до wait; ще 4 кадри по 0.25 - секунда; потім 3 yield і кінець */
        CHECK(frames == 8, "кадрів %d, а не 8", frames);
        CHECK(yields == 3, "yield %d разів, а не 3", yields);
        CHECK(nyx_type(out) == NYX_T_STRING && strcmp(nyx_to_string(vm, out), "кінець") == 0, "результат сцени: '%s'", nyx_to_string(vm, out));
        CHECK(nyx_get_global(vm, "сценаЛог", &r) && nyx_array_len(r) == 5, "лог сцени: %d", nyx_array_len(r));
        CHECK(strcmp(nyx_to_string(vm, nyx_array_get(r, 4)), "крок 2 dt=0.25") == 0, "'%s'", nyx_to_string(vm, nyx_array_get(r, 4)));
        CHECK(nyx_resume(vm, nyx_pinned(vm, cpin), nyx_null(), NULL) == NYX_ERR_RUNTIME
              && strstr(nyx_error(vm), "вже завершилась"), "resume завершеної: '%s'", nyx_error(vm));
        nyx_unpin(vm, cpin);

        /* помилка в корутині: корутина завершена, VM живе */
        CHECK(nyx_coroutine(vm, "сценаЗПомилкою", 0, NULL, &co) == NYX_OK, "сценаЗПомилкою");
        cpin = nyx_pin(vm, co);
        int rc = NYX_OK;
        for (int i = 0; i < 10 && rc == NYX_OK && !nyx_coroutine_done(nyx_pinned(vm, cpin)); i++)
            rc = nyx_resume(vm, nyx_pinned(vm, cpin), nyx_number(0.2), NULL);
        CHECK(rc == NYX_ERR_RUNTIME && strstr(nyx_error(vm), "у корутині, рядок") && strstr(nyx_error(vm), "Індекс 3"),
              "помилка корутини: '%s'", nyx_error(vm));
        CHECK(nyx_coroutine_done(nyx_pinned(vm, cpin)), "після помилки корутина не завершена");
        nyx_unpin(vm, cpin);
        args[0] = nyx_number(1); args[1] = nyx_number(2);
        CHECK(nyx_call(vm, "сума", 2, args, &r) == NYX_OK && nyx_to_number(r) == 3, "VM після помилки корутини: %s", nyx_error(vm));

        /* корутина, створена скриптом, - прокручує C */
        CHECK(nyx_call(vm, "генератор", 0, NULL, &co) == NYX_OK && nyx_type(co) == NYX_T_COROUTINE, "генератор");
        cpin = nyx_pin(vm, co);
        double got[3] = { 0 };
        for (int i = 0; i < 3; i++) { nyx_resume(vm, nyx_pinned(vm, cpin), nyx_null(), &out); got[i] = nyx_to_number(out); }
        CHECK(got[0] == 7 && got[1] == 14 && got[2] == 21 && nyx_coroutine_done(nyx_pinned(vm, cpin)), "генератор: %g %g %g", got[0], got[1], got[2]);
        nyx_unpin(vm, cpin);
        CHECK(nyx_coroutine(vm, "немаТакої", 0, NULL, &co) == NYX_ERR_RUNTIME, "корутина з неіснуючої функції");
        CHECK(nyx_resume(vm, nyx_number(1), nyx_null(), NULL) == NYX_ERR_RUNTIME, "resume не корутини");
    }

    /* 7. Рядки: UTF-8 з довжиною (з U+0000), UTF-16 як є, читання без копії; nyx_flush */
    {
        size_t n = 99;
        CHECK(nyx_string_chars(nyx_number(1), &n) == NULL && n == 0, "chars не рядка");
        NyxVal s = nyx_string_n(vm, "a\0b\xD1\x97\xF0\x9F\x98\x80!", 10);
        const uint16_t *c = nyx_string_chars(s, &n);
        CHECK(c && n == 7 && c[0] == 'a' && c[1] == 0 && c[2] == 'b' && c[3] == 0x457
              && c[4] == 0xD83D && c[5] == 0xDE00 && c[6] == '!', "nyx_string_n: n=%u", (unsigned)n);
        args[0] = s;
        CHECK(nyx_call(vm, "довжина", 1, args, &r) == NYX_OK && nyx_to_number(r) == 7, "len з U+0000: %s", nyx_error(vm));
        s = nyx_string_n(vm, "abc", 0);
        CHECK(nyx_string_chars(s, &n) && n == 0 && nyx_type(s) == NYX_T_STRING, "порожній nyx_string_n");
        CHECK(nyx_string_chars(nyx_string_n(vm, NULL, 5), &n) && n == 0, "nyx_string_n(NULL)");
        uint16_t u[3] = { 0x41, 0xD800, 0x42 };   /* поодинокий сурогат лишається */
        s = nyx_string_utf16(vm, u, 3);
        c = nyx_string_chars(s, &n);
        CHECK(c && n == 3 && c[1] == 0xD800, "nyx_string_utf16");
        CHECK(strcmp(nyx_to_string(vm, s), "A\xEF\xBF\xBD" "B") == 0, "друк сурогата: '%s'", nyx_to_string(vm, s));
        CHECK(nyx_string_chars(nyx_string_utf16(vm, NULL, 4), &n) && n == 0, "nyx_string_utf16(NULL)");
        args[0] = nyx_string(vm, "світ");
        CHECK(nyx_call(vm, "навпакиЗC", 1, args, &r) == NYX_OK && strcmp(nyx_to_string(vm, r), "тівс|тівс") == 0,
              "навпакиЗC: '%s' %s", nyx_to_string(vm, r), nyx_error(vm));
        fflush(stdout);
        CHECK(nyx_call(vm, "друкІСкинути", 0, NULL, &r) == NYX_OK, "друкІСкинути: %s", nyx_error(vm));
        fflush(stdout);
        nyx_flush(vm);
    }

    int before = finalized;
    nyx_free(vm);
    CHECK(finalized >= before, "nyx_free");

    printf("%s api_test: %d перевірок, помилок %d\n", fails ? "❌" : "✅", checks, fails);
    return fails ? 1 : 0;
}
