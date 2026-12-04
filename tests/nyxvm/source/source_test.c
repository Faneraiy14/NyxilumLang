/* Запуск з тексту .nx (Фаза E8): вшитий компілятор, import з теки мода й
 * зі вшитої стандартної бібліотеки, extern, помилка компіляції, спроба
 * вийти з теки мода, гаряче перезавантаження з тексту; файл у тексті
 * помилки й профайлер (Фаза E9). Режим господаря-інструмента
 * nyx_compile_file_fs (H3, nx-next): "../", NX_PATH, вшита бібліотека;
 * структури й мапи з C (nyx_struct_new, nyx_map_new, nyx_map_keys).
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

/* Довга функція господаря, що викликає скрипт багато разів (як httpServer):
 * ud != NULL - з nyx_native_gc_safe. Об'єкти класу "смітник" рахують
 * фіналізацію - чи працював збирач до повернення функції. */
static int finalized_during, finalized_total;
static void trash_fin(void *ptr, void *ud) { (void)ptr; (void)ud; finalized_total++; }
static int f_trash(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)argc; (void)argv; (void)ud;
    *ret = nyx_object(vm, nyx_class_find(vm, "смітник"), NULL);
    return NYX_OK;
}
static int f_serve(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)argc;
    int pin = nyx_pin(vm, argv[0]);
    if (ud) nyx_native_gc_safe(vm);
    int start = finalized_total;
    double sum = 0;
    for (int i = 0; i < 3000; i++) {
        NyxVal a = nyx_number(i), r;
        if (nyx_call_value(vm, nyx_pinned(vm, pin), 1, &a, &r) != NYX_OK) { nyx_unpin(vm, pin); return NYX_ERR_RUNTIME; }
        sum += nyx_to_number(r);
    }
    finalized_during = finalized_total - start;
    nyx_unpin(vm, pin);
    *ret = nyx_number(sum);
    return NYX_OK;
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

    /* 8. nyx_compile_file_fs: без теки мода - "../" працює, NX_PATH, вшита
     * бібліотека (stdlib_dir NULL); для модів (nyx_load_source_file) - ні,
     * див. 2. Потрібен абсолютний шлях тимчасової теки (поточну теку ядро
     * не питає, а C11 її не дає) - з відносним перевірку пропускаємо. */
    const char *tmp = argv[2];
    int abs_tmp = tmp[0] == '/' || tmp[0] == '\\' || (tmp[0] && tmp[1] == ':');
    if (abs_tmp) {
        char pk[1024], mn[1024], sub[1024];
        snprintf(pk, sizeof pk, "%s/nxfs_pkg.nx", tmp);
        write_file(pk, "func zPakunka() { return \"z NX_PATH\" }\n");
        snprintf(mn, sizeof mn, "%s/nxfs_main.nx", tmp);
        write_file(mn, "import \"nxfs_pkg\"\nimport \"strings\"\nfunc go() { return padLeft(zPakunka(), 12, \"*\") }\n");
        snprintf(sub, sizeof sub, "%s/nxfs_up.nx", tmp);
        write_file(sub, "import \"nxfs_nema/../nxfs_pkg.nx\"\nfunc go() { return zPakunka() }\n");
        vm = nyx_new();
        b = NULL;
        rc = nyx_compile_file_fs(vm, mn, tmp, tmp, NULL, &b, &n);
        CHECK(rc == NYX_OK, "fs NX_PATH: %s", nyx_error(vm));
        if (rc == NYX_OK) {
            CHECK(nyx_load_bytes(vm, b, n) == NYX_OK && nyx_run(vm) == NYX_OK, "fs run: %s", nyx_error(vm));
            s = call_str(vm, "go");
            CHECK(!strcmp(s, "***z NX_PATH"), "fs go: %s", s);
            nyx_bytes_free(b);
        }
        nyx_free(vm);
        vm = nyx_new();
        rc = nyx_compile_file_fs(vm, mn, tmp, NULL, NULL, &b, &n);   /* без NX_PATH - пакета нема */
        CHECK(rc == NYX_ERR_LOAD && strstr(nyx_error(vm), "Пакет 'nxfs_pkg' не знайдено"), "fs без NX_PATH: %s", nyx_error(vm));
        nyx_free(vm);
        vm = nyx_new();
        b = NULL;
        rc = nyx_compile_file_fs(vm, sub, tmp, NULL, NULL, &b, &n);  /* ".." у шляху import */
        CHECK(rc == NYX_OK, "fs \"../\": %s", nyx_error(vm));
        if (rc == NYX_OK) {
            CHECK(nyx_load_bytes(vm, b, n) == NYX_OK && nyx_run(vm) == NYX_OK, "fs run 2: %s", nyx_error(vm));
            s = call_str(vm, "go");
            CHECK(!strcmp(s, "z NX_PATH"), "fs go 2: %s", s);
            nyx_bytes_free(b);
        }
        nyx_free(vm);
        /* абсолютний шлях import: у fs - так, у мода - ні */
        char ab[1024], text[1200];
        snprintf(ab, sizeof ab, "%s/nxfs_abs.nx", tmp);
        snprintf(text, sizeof text, "import \"%s\"\nfunc go() { return zPakunka() }\n", pk);
        for (char *c = text; *c; c++) if (*c == '\\') *c = '/';
        write_file(ab, text);
        vm = nyx_new();
        b = NULL;
        rc = nyx_compile_file_fs(vm, ab, tmp, NULL, NULL, &b, &n);
        CHECK(rc == NYX_OK, "fs абсолютний import: %s", nyx_error(vm));
        nyx_bytes_free(b);
        nyx_free(vm);
        vm = nyx_new();
        CHECK(nyx_load_source_file(vm, ab) == NYX_ERR_LOAD, "мод не мав вийти з теки");
        nyx_free(vm);
        remove(pk);
        remove(mn);
        remove(sub);
        remove(ab);
    } else {
        printf("source_test: тимчасова тека відносна - nyx_compile_file_fs пропущено\n");
    }

    /* 9. Структура й мапа з C */
    vm = nyx_new();
    src = "func opys(s, m) { return typeOf(s) + \" \" + typeOf(m) + \" \" + s.pole + \" \" + mapGet(m, \"k\") }\n"
          "func mapa() { var m = newMap()\n mapSet(m, \"a\", 1)\n mapSet(m, \"b\", 2)\n return m }\n";
    rc = nyx_load_source(vm, "c.nx", src, strlen(src));
    CHECK(rc == NYX_OK && nyx_run(vm) == NYX_OK, "c.nx: %s", nyx_error(vm));
    NyxVal sm[2];
    sm[0] = nyx_struct_new(vm);
    int p0 = nyx_pin(vm, sm[0]);
    sm[1] = nyx_map_new(vm);
    int p1 = nyx_pin(vm, sm[1]);
    CHECK(nyx_type(sm[0]) == NYX_T_STRUCT && nyx_type(sm[1]) == NYX_T_MAP, "типи %d %d", nyx_type(sm[0]), nyx_type(sm[1]));
    nyx_field_set(vm, sm[0], "pole", nyx_number(7));
    nyx_field_set(vm, sm[1], "k", nyx_string(vm, "v"));
    CHECK(nyx_call(vm, "opys", 2, sm, &r) == NYX_OK && !strcmp(nyx_to_string(vm, r), "struct map 7 v"), "opys: %s %s", nyx_error(vm), nyx_to_string(vm, r));
    nyx_unpin(vm, p0);
    nyx_unpin(vm, p1);
    CHECK(nyx_call(vm, "mapa", 0, NULL, &r) == NYX_OK, "mapa: %s", nyx_error(vm));
    NyxVal keys = nyx_map_keys(vm, r);
    CHECK(nyx_array_len(keys) == 2 && !strcmp(nyx_to_string(vm, nyx_array_get(keys, 1)), "b"), "ключі: %s", nyx_to_string(vm, keys));
    CHECK(nyx_type(nyx_map_keys(vm, nyx_number(1))) == NYX_T_NULL, "ключі не мапи");
    nyx_free(vm);

    /* обробник з функції господаря, викликаної з верхнього рівня (до кінця
     * nyx_run), і збирач у вкладених викликах (nyx_native_gc_safe) */
    for (int safe = 0; safe < 2; safe++) {
        static const char srv[] =
            "extern func смітник()\nextern func сервер(f)\n"
            "func обробник(i) {\n    var a = [смітник(), смітник(), \"x\" + i]\n    return len(a)\n}\n"
            "var разом = сервер(обробник)\n";
        vm = nyx_new();
        nyx_class_new(vm, "смітник", trash_fin, NULL);
        nyx_register(vm, "смітник", 0, f_trash, NULL);
        nyx_register(vm, "сервер", 1, f_serve, safe ? (void *)1 : NULL);
        nyx_gc_set_stress(vm, 1);
        finalized_total = finalized_during = 0;
        CHECK(nyx_load_source(vm, "srv.nx", srv, sizeof srv - 1) == NYX_OK, "srv: %s", nyx_error(vm));
        CHECK(nyx_run(vm) == NYX_OK, "сервер з верхнього рівня: %s", nyx_error(vm));
        CHECK(nyx_get_global(vm, "разом", &r) && nyx_to_number(r) == 9000, "разом %g", nyx_to_number(r));
        if (safe) CHECK(finalized_during > 5000, "nyx_native_gc_safe: збирач не працював (%d)", finalized_during);
        else CHECK(finalized_during == 0, "без nyx_native_gc_safe збирач працював у вкладених (%d)", finalized_during);
        nyx_free(vm);
        CHECK(finalized_total == 6000, "фіналізовано %d з 6000", finalized_total);
    }

    printf("source_test: перевірок %d, провалено %d\n", checks, fails);
    return fails ? 1 : 0;
}
