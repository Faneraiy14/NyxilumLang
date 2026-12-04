/* Пісочниця nyxvm (Фаза E6): «злі» моди з моди.nx на одній VM з
 * лімітами й без дозволів. Програма має лишитися живою, кожен мод -
 * зупинений з помилкою, а VM - придатною для наступного виклику.
 * Запуск: sandbox_test моди.nxb   (крок «nyxvm sandbox» у ci.yml) */
#include "nyxvm.h"
#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("❌ %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define MAX_INSN 20000000ULL          /* ~0.1-0.3 с на виклик */
#define MAX_MEM ((size_t)32 << 20)    /* 32 МБ */

static NyxVM *vm;

static const char *rc_name(int rc)
{
    return rc == NYX_OK ? "OK" : rc == NYX_ERR_LIMIT ? "LIMIT" : rc == NYX_ERR_RUNTIME ? "RUNTIME" : "LOAD";
}

static void alive(const char *after)
{
    NyxVal r;
    int rc = nyx_call(vm, "здоровий", 0, NULL, &r);
    CHECK(rc == NYX_OK && nyx_to_number(r) == 42, "після «%s» VM не працює: %s %s", after, rc_name(rc), nyx_error(vm));
}

/* мод має впасти з кодом want і текстом, що містить needle */
static void evil(const char *fn, int want, const char *needle)
{
    NyxVal r;
    int rc = nyx_call(vm, fn, 0, NULL, &r);
    CHECK(rc == want, "%s: чекали %s, а %s (%s)", fn, rc_name(want), rc_name(rc), rc == NYX_OK ? "" : nyx_error(vm));
    if (rc != NYX_OK) CHECK(strstr(nyx_error(vm), needle) != NULL, "%s: у помилці нема «%s»: %s", fn, needle, nyx_error(vm));
    if (rc == want) printf("✅ %-22s -> %s\n", fn, rc_name(rc));
    alive(fn);
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "використання: sandbox_test моди.nxb\n"); return 2; }
    vm = nyx_new();              /* дозволів не даємо: за замовчуванням нуль */
    nyx_set_limits(vm, MAX_INSN, MAX_MEM);
    if (nyx_load_file(vm, argv[1]) != NYX_OK) { printf("не завантажився: %s\n", nyx_error(vm)); return 1; }
    CHECK(nyx_run(vm) == NYX_OK, "nyx_run: %s", nyx_error(vm));
    alive("старт");

    /* час */
    evil("вічнийЦикл", NYX_ERR_LIMIT, "інструкцій");
    evil("циклУTry", NYX_ERR_LIMIT, "інструкцій");
    evil("вічнийКомпаратор", NYX_ERR_LIMIT, "інструкцій");
    {
        NyxVal a = nyx_number(0), r;
        int rc = nyx_call(vm, "вічнаРекурсіяКолбеків", 1, &a, &r);
        CHECK(rc == NYX_ERR_RUNTIME && strstr(nyx_error(vm), "колбеків"), "рекурсія колбеків: %s %s", rc_name(rc), nyx_error(vm));
        if (rc == NYX_ERR_RUNTIME) printf("✅ %-22s -> RUNTIME\n", "вічнаРекурсіяКолбеків");
        alive("вічнаРекурсіяКолбеків");
    }
    {
        /* корутина: перший resume віддає 1, другий зациклюється - LIMIT і корутина мертва */
        NyxVal co, out;
        CHECK(nyx_coroutine(vm, "сцена", 0, NULL, &co) == NYX_OK, "coroutine: %s", nyx_error(vm));
        int p = nyx_pin(vm, co);
        CHECK(nyx_resume(vm, co, nyx_null(), &out) == NYX_OK && nyx_to_number(out) == 1, "перший resume: %s", nyx_error(vm));
        int rc = nyx_resume(vm, co, nyx_null(), &out);
        CHECK(rc == NYX_ERR_LIMIT, "корутина: чекали LIMIT, а %s (%s)", rc_name(rc), nyx_error(vm));
        CHECK(nyx_coroutine_done(co), "корутина після ліміту не мертва");
        if (rc == NYX_ERR_LIMIT) printf("✅ %-22s -> LIMIT, корутина мертва\n", "сцена (корутина)");
        nyx_unpin(vm, p);
        alive("корутина");
    }

    /* пам'ять */
    evil("бомбаМасивів", NYX_ERR_LIMIT, "пам'ять");
    evil("бомбаПодвоєння", NYX_ERR_LIMIT, "пам'ять");
    evil("бомбаRepeat", NYX_ERR_LIMIT, "пам'ять");
    evil("бомбаJoin", NYX_ERR_LIMIT, "пам'ять");
    {
        /* мод заповнив пам'ять до ліміту й тримає її в глобальній: код без
         * виділень працює, а кожне нове виділення впирається в ліміт, доки
         * програма не прибере (тут - обнулить глобальну) */
        NyxVal r;
        int rc = nyx_call(vm, "бомбаГлобальна", 0, NULL, &r);
        CHECK(rc == NYX_ERR_LIMIT, "бомбаГлобальна: %s %s", rc_name(rc), nyx_error(vm));
        alive("бомбаГлобальна");
        int rc2 = nyx_call(vm, "трохиПамяті", 0, NULL, &r);
        CHECK(rc2 == NYX_ERR_LIMIT, "з повною глобальною виділення мало впертися в ліміт: %s", rc_name(rc2));
        nyx_set_global(vm, "сховок", nyx_null());
        int rc3 = nyx_call(vm, "трохиПамяті", 0, NULL, &r);
        CHECK(rc3 == NYX_OK && nyx_to_number(r) == 1000000, "після обнулення глобальної: %s %s", rc_name(rc3), nyx_error(vm));
        if (rc == NYX_ERR_LIMIT && rc2 == NYX_ERR_LIMIT && rc3 == NYX_OK)
            printf("✅ %-22s -> LIMIT; нові виділення - LIMIT, доки програма не обнулила глобальну\n", "бомбаГлобальна");
    }

    /* дані з циклом */
    evil("циклДрук", NYX_ERR_RUNTIME, "вкладеність");
    evil("циклJson", NYX_ERR_RUNTIME, "вкладеність");

    /* ОС: дозволу нема */
    evil("файл", NYX_ERR_RUNTIME, "NYX_ALLOW_FILES");
    evil("записФайлу", NYX_ERR_RUNTIME, "NYX_ALLOW_FILES");
    evil("видалення", NYX_ERR_RUNTIME, "NYX_ALLOW_FILES");
    evil("чиІсну", NYX_ERR_RUNTIME, "NYX_ALLOW_FILES");
    evil("вихід", NYX_ERR_RUNTIME, "NYX_ALLOW_EXIT");
    evil("ввід", NYX_ERR_RUNTIME, "NYX_ALLOW_STDIN");
    {
        NyxVal r;
        int rc = nyx_call(vm, "файлУTry", 0, NULL, &r);
        CHECK(rc == NYX_OK && strstr(nyx_to_string(vm, r), "зловив: ") && strstr(nyx_to_string(vm, r), "NYX_ALLOW_FILES"),
              "файлУTry: %s %s", rc_name(rc), rc == NYX_OK ? nyx_to_string(vm, r) : nyx_error(vm));
        if (rc == NYX_OK) printf("✅ %-22s -> мод сам зловив помилку дозволу\n", "файлУTry");
    }
    FILE *f = fopen("mod-was-here.txt", "rb");
    CHECK(f == NULL, "мод створив файл без дозволу");
    if (f) fclose(f);

    /* дозвіл, виданий програмою, працює */
    nyx_allow(vm, NYX_ALLOW_FILES);
    {
        NyxVal r;
        int rc = nyx_call(vm, "чиІсну", 0, NULL, &r);
        CHECK(rc == NYX_OK, "з NYX_ALLOW_FILES fileExists не працює: %s", nyx_error(vm));
    }
    nyx_allow(vm, 0);

    /* ліміти вимкнено - звичайна довга робота не зупиняється */
    nyx_set_limits(vm, 0, 0);
    alive("зняття лімітів");

    nyx_free(vm);
    printf("%s пісочниця: %d перевірок, провалено %d\n", fails ? "❌" : "✅", checks, fails);
    return fails ? 1 : 0;
}
