/* nyxvm - запуск програми: nyxvm програма.nxb або nyxvm програма.nx
 * (.nx компілює вшитий компілятор, Фаза E8; nyxvm --build a.nx -o a.nxb -
 * лише компіляція, байти як у `nx build --bytecode`).
 * Поведінка як у `nx програма.nxb`: вивід програми в stdout, необроблена
 * помилка - "Runtime Error: ..." і код 1, exit(n) - код n.
 * NX_GC_MAX_OBJECTS - ліміт виділень (як у nx).
 * Пісочниця (Фаза E6): CLI - інструмент розробника, тож дозволено все;
 * --sandbox забирає дозволи (як у вбудованій VM за замовчуванням),
 * --max-insn N і --max-mem БАЙТИ - ліміти на виклик. Ліміт - код 3.
 * --profile - після виконання таблиця часу функцій у stderr (Фаза E9). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../include/nyxvm.h"
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#define NL "\r\n"
#else
#define NL "\n"
#endif

int nyx_exit_code(const NyxVM *vm);

static int cli_main(int argc, char **argv);
static FILE *out_fopen(int idx, const char *path);

#ifdef _MSC_VER
/* Windows: argv у main - кодова сторінка ANSI, а nyxvm чекає UTF-8 (шляхи
 * з кирилицею). wmain дає UTF-16 - перекодовуємо (без Win32 API). */
#include <wchar.h>
static char *wide_to_utf8(const wchar_t *w)
{
    size_t n = wcslen(w);
    char *o = malloc(n * 3 + 1), *p = o;
    for (size_t i = 0; i < n; i++) {
        unsigned c = (unsigned)w[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n && (unsigned)w[i + 1] >= 0xDC00 && (unsigned)w[i + 1] < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + ((unsigned)w[++i] - 0xDC00);
        if (c < 0x80) *p++ = (char)c;
        else if (c < 0x800) { *p++ = (char)(0xC0 | (c >> 6)); *p++ = (char)(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { *p++ = (char)(0xE0 | (c >> 12)); *p++ = (char)(0x80 | ((c >> 6) & 0x3F)); *p++ = (char)(0x80 | (c & 0x3F)); }
        else { *p++ = (char)(0xF0 | (c >> 18)); *p++ = (char)(0x80 | ((c >> 12) & 0x3F)); *p++ = (char)(0x80 | ((c >> 6) & 0x3F)); *p++ = (char)(0x80 | (c & 0x3F)); }
    }
    *p = 0;
    return o;
}

static wchar_t **g_wargv;

int wmain(int argc, wchar_t **wargv)
{
    g_wargv = wargv;
    char **argv = malloc((size_t)(argc + 1) * sizeof(char *));
    for (int i = 0; i < argc; i++) argv[i] = wide_to_utf8(wargv[i]);
    argv[argc] = NULL;
    return cli_main(argc, argv);
}

static FILE *out_fopen(int idx, const char *path) { (void)path; return _wfopen(g_wargv[idx], L"wb"); }
#else
int main(int argc, char **argv) { return cli_main(argc, argv); }
static FILE *out_fopen(int idx, const char *path) { (void)idx; return fopen(path, "wb"); }
#endif

static int cli_main(int argc, char **argv)
{
    unsigned allow = NYX_ALLOW_ALL;
    unsigned long long max_insn = 0, max_mem = 0;
    int profile = 0;
    int a = 1;
    if (argc == 5 && !strcmp(argv[1], "--build") && !strcmp(argv[3], "-o")) {
        NyxVM *vm = nyx_new();
        unsigned char *b;
        size_t n;
        if (nyx_compile_file(vm, argv[2], &b, &n) != NYX_OK) {
            printf("Помилка збірки: %s" NL, nyx_error(vm));
            return 1;
        }
        FILE *f = out_fopen(4, argv[4]);
        int ok = f && fwrite(b, 1, n, f) == n;
        if (f) fclose(f);
        nyx_bytes_free(b);
        nyx_free(vm);
        if (!ok) { fprintf(stderr, "не вдалося записати %s\n", argv[4]); return 1; }
        return 0;
    }
    for (; a < argc && argv[a][0] == '-' && argv[a][1] == '-'; a++) {
        if (!strcmp(argv[a], "--sandbox")) allow = 0;
        else if (!strcmp(argv[a], "--profile")) profile = 1;
        else if (!strcmp(argv[a], "--max-insn") && a + 1 < argc) max_insn = strtoull(argv[++a], NULL, 10);
        else if (!strcmp(argv[a], "--max-mem") && a + 1 < argc) max_mem = strtoull(argv[++a], NULL, 10);
        else { fprintf(stderr, "Невідомий параметр: %s\n", argv[a]); return 2; }
    }
    if (a >= argc) {
        fputs("Використання: nyxvm [--sandbox] [--profile] [--max-insn N] [--max-mem БАЙТИ] програма.nxb|програма.nx\n"
              "             nyxvm --build програма.nx -o програма.nxb\n", stderr);
        return 2;
    }
#ifdef _WIN32
    /* двійковий stdout: \n усередині тексту лишається \n, як у .NET;
     * кінець рядка print VM сама пише як \r\n */
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    NyxVM *vm = nyx_new();
    nyx_allow(vm, allow);
    nyx_set_limits(vm, max_insn, (size_t)max_mem);
    const char *lim = getenv("NX_GC_MAX_OBJECTS");
    if (lim && *lim) nyx_set_alloc_limit(vm, atoll(lim));
    const char *bud = getenv("NX_GC_BUDGET_US");
    if (bud && *bud) nyx_gc_set_budget(vm, (unsigned)atoi(bud));
    const char *st = getenv("NX_GC_STRESS");
    if (st && (*st == '1' || *st == '2')) nyx_gc_set_stress(vm, *st - '0');
    size_t pl = strlen(argv[a]);
    int is_src = pl > 3 && !strcmp(argv[a] + pl - 3, ".nx");
    if ((is_src ? nyx_load_source_file(vm, argv[a]) : nyx_load_file(vm, argv[a])) != NYX_OK) {
        printf("Runtime Error: %s" NL, nyx_error(vm));
        return 1;
    }
    if (profile) nyx_profile(vm, 1);
    int rc = nyx_run(vm);
    if (profile) {
        nyx_profile(vm, 0);
        fflush(stdout);
        fputs(nyx_profile_report(vm), stderr);
    }
    const char *gs = getenv("NX_GC_STATS");
    if (gs && *gs == '1') {
        NyxGcInfo g;
        nyx_gc_info(vm, &g);
        fflush(stdout);
        fprintf(stderr, "[gc] купа %zu Б, пік %zu Б, циклів %llu, кроків %llu, звільнено %llu, без бюджету %llu, макс. пауза %.1f мкс (довших за бюджет: %llu, з них через борг: %llu), усього %.1f мс\n",
                g.bytes, g.peak_bytes, g.cycles, g.steps, g.freed_objects, g.fallbacks, g.max_pause_us, g.over_budget, g.assists, g.total_pause_ms);
    }
    int code = nyx_exit_code(vm);
    if (rc == NYX_ERR_RUNTIME || rc == NYX_ERR_LIMIT) {
        printf("Runtime Error: %s" NL, nyx_error(vm));
        fflush(stdout);
        return rc == NYX_ERR_LIMIT ? 3 : 1;
    }
    fflush(stdout);
    return code >= 0 ? code : 0;
}
