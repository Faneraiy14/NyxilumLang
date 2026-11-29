/* Запуск з тексту .nx (Фаза E8): вшитий компілятор, import з теки мода й
 * зі вшитої стандартної бібліотеки, extern, помилка компіляції, спроба
 * вийти з теки мода, гаряче перезавантаження з тексту; файл у тексті
 * помилки й профайлер (Фаза E9).
 * Запуск: source_test <тека tests/nyxvm/source> <тимчасова тека>  (крок у ci.yml) */
#include "nyxvm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("❌ %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int f_host(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)vm; (void)argc; (void)ud;
    *ret = nyx_number(nyx_to_number(argv[0]) * 10);
    return NYX_OK;
}

static const char *call_str(NyxVM *vm, const char *fn)
{
    NyxVal r;
    int rc = nyx_call(vm, fn, 0, NULL, &r);
    CHECK(rc == NYX_OK, "%s: %s", fn, nyx_error(vm));
    return rc == NYX_OK ? nyx_to_string(vm, r) : "";
}

static void write_file(const char *p, const char *text)
{
    FILE *f = fopen(p, "wb");
    if (!f) { printf("не вдалося записати %s\n", p); exit(2); }
    fputs(text, f);
    fclose(f);
}

int main(int argc, char **argv)
{
    if (argc < 3) { puts("source_test <тека source> <тимчасова тека>"); return 2; }
    char p[1024];   /* write_file - звичайний fopen, тож тимчасовий файл латиницею */

    /* 1. Файл: import з теки мода + stdlib + extern + var state */
    NyxVM *vm = nyx_new();
    nyx_register(vm, "господар", 1, f_host, NULL);
    snprintf(p, sizeof p, "%s/мод/головний.nx", argv[1]);
    int rc = nyx_load_source_file(vm, p);
    CHECK(rc == NYX_OK, "load_source_file: %s", nyx_error(vm));
    CHECK(nyx_run(vm) == NYX_OK, "run: %s", nyx_error(vm));
    const char *s = call_str(vm, "підсумок");
    CHECK(!strcmp(s, "сума 5, довжина 5, господар 70, запусків 1"), "підсумок: %s", s);
    /* reload з тексту: var state зберігається */
    CHECK(nyx_reload_source_file(vm, p) == NYX_OK, "reload: %s", nyx_error(vm));
    s = call_str(vm, "підсумок");
    CHECK(!strcmp(s, "сума 5, довжина 5, господар 70, запусків 2"), "після reload: %s", s);
    nyx_free(vm);

    /* 2. Вийти з теки мода не можна */
    vm = nyx_new();
    snprintf(p, sizeof p, "%s/мод/втеча.nx", argv[1]);
    rc = nyx_load_source_file(vm, p);
    CHECK(rc == NYX_ERR_LOAD, "втеча мала не зібратися (rc %d)", rc);
    CHECK(strstr(nyx_error(vm), "Файл модуля не знайдено: /reload/v1.nx") != NULL, "втеча: %s", nyx_error(vm));
    nyx_free(vm);

    /* 3. З пам'яті: stdlib є, тека - ні */
    vm = nyx_new();
    const char *src = "import \"strings\"\nfunc f() { return padLeft(\"7\", 3, \"0\") }\n";
    rc = nyx_load_source(vm, "з_памяті.nx", src, strlen(src));
    CHECK(rc == NYX_OK, "load_source: %s", nyx_error(vm));
    if (rc == NYX_OK) {
        CHECK(nyx_run(vm) == NYX_OK, "run: %s", nyx_error(vm));
        s = call_str(vm, "f");
        CHECK(!strcmp(s, "007"), "padLeft: %s", s);
    }
    nyx_free(vm);
    vm = nyx_new();
    src = "import \"інший.nx\"\n";
    rc = nyx_load_source(vm, "з_памяті.nx", src, strlen(src));
    CHECK(rc == NYX_ERR_LOAD && strstr(nyx_error(vm), "/mod/інший.nx"), "з пам'яті без теки: %d %s", rc, nyx_error(vm));
    nyx_free(vm);

    /* 4. Помилки: розбір, компіляція, extern без реєстрації */
    vm = nyx_new();
    src = "func f( {\n";
    rc = nyx_load_source(vm, "погано.nx", src, strlen(src));
    CHECK(rc == NYX_ERR_LOAD && strlen(nyx_error(vm)) > 0, "розбір: %d %s", rc, nyx_error(vm));
    nyx_free(vm);
    vm = nyx_new();
    src = "print(нема)\n";
    rc = nyx_load_source(vm, "погано.nx", src, strlen(src));
    CHECK(rc == NYX_ERR_LOAD && strstr(nyx_error(vm), "нема"), "компіляція: %d %s", rc, nyx_error(vm));
    nyx_free(vm);
    vm = nyx_new();
    src = "extern func чужа(x)\n";
    rc = nyx_load_source(vm, "e.nx", src, strlen(src));
    CHECK(rc == NYX_ERR_LOAD && strstr(nyx_error(vm), "чужа"), "extern: %d %s", rc, nyx_error(vm));
    nyx_free(vm);

    /* 5. Reload зі зламаним текстом: стара версія лишається */
    snprintf(p, sizeof p, "%s/zhyvyi.nx", argv[2]);
    write_file(p, "func f() { return \"v1\" }\n");
    vm = nyx_new();
    CHECK(nyx_load_source_file(vm, p) == NYX_OK && nyx_run(vm) == NYX_OK, "живий v1: %s", nyx_error(vm));
    write_file(p, "func f() { return \"v2\" \n");
    CHECK(nyx_reload_source_file(vm, p) == NYX_ERR_LOAD, "зламаний reload мав не пройти");
    s = call_str(vm, "f");
    CHECK(!strcmp(s, "v1"), "після зламаного reload: %s", s);
    write_file(p, "func f() { return \"v2\" }\n");
    CHECK(nyx_reload_source_file(vm, p) == NYX_OK, "reload v2: %s", nyx_error(vm));
    s = call_str(vm, "f");
    CHECK(!strcmp(s, "v2"), "v2: %s", s);
    nyx_free(vm);
    remove(p);

    /* 6. Компіляція в байти й нема файлу */
    vm = nyx_new();
    unsigned char *b = NULL;
    size_t n = 0;
    snprintf(p, sizeof p, "%s/мод/частини/рахунок.nx", argv[1]);
    CHECK(nyx_compile_file(vm, p, &b, &n) == NYX_OK && n > 16 && !memcmp(b, "NXB", 3), "compile_file: %s", nyx_error(vm));
    nyx_bytes_free(b);
    CHECK(nyx_compile_file(vm, "/нема/такого.nx", &b, &n) == NYX_ERR_LOAD, "нема файлу");
    nyx_free(vm);

    /* 7. Фаза E9: файл у тексті помилки з модуля stdlib, профайлер */
    vm = nyx_new();
    src = "import \"vec\"\nfunc f() { return vec2(1, 2).normalize(5) }\n"
          "func fib(n) {\n  if n < 2 { return n }\n  return fib(n - 1) + fib(n - 2)\n}\n";
    rc = nyx_load_source(vm, "e9.nx", src, strlen(src));
    CHECK(rc == NYX_OK && nyx_run(vm) == NYX_OK, "e9: %s", nyx_error(vm));
    NyxVal r;
    rc = nyx_call(vm, "f", 0, NULL, &r);
    CHECK(rc == NYX_ERR_RUNTIME && strstr(nyx_error(vm), "vec.nx: рядок "), "файл у помилці: %s", nyx_error(vm));
    nyx_profile(vm, 1);
    NyxVal a = nyx_number(10);
    CHECK(nyx_call(vm, "fib", 1, &a, &r) == NYX_OK && nyx_to_number(r) == 55, "fib: %s", nyx_error(vm));
    nyx_profile(vm, 0);
    const char *rep = nyx_profile_report(vm);
    CHECK(strstr(rep, " 177  fib\n") != NULL, "профіль:\n%s", rep);
    nyx_free(vm);

    printf("source_test: перевірок %d, провалено %d\n", checks, fails);
    return fails ? 1 : 0;
}
