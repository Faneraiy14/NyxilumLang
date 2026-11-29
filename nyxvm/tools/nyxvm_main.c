/* nyxvm - запуск файлу байткоду: nyxvm програма.nxb
 * Поведінка як у `nx програма.nxb`: вивід програми в stdout, необроблена
 * помилка - "Runtime Error: ..." і код 1, exit(n) - код n.
 * NX_GC_MAX_OBJECTS - ліміт виділень (як у nx). */
#include <stdio.h>
#include <stdlib.h>
#include "../include/nyxvm.h"
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#define NL "\r\n"
#else
#define NL "\n"
#endif

int nyx_exit_code(const NyxVM *vm);

int main(int argc, char **argv)
{
    if (argc < 2) {
        fputs("Використання: nyxvm програма.nxb\n", stderr);
        return 2;
    }
#ifdef _WIN32
    /* двійковий stdout: \n усередині тексту лишається \n, як у .NET;
     * кінець рядка print VM сама пише як \r\n */
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    NyxVM *vm = nyx_new();
    const char *lim = getenv("NX_GC_MAX_OBJECTS");
    if (lim && *lim) nyx_set_alloc_limit(vm, atoll(lim));
    const char *bud = getenv("NX_GC_BUDGET_US");
    if (bud && *bud) nyx_gc_set_budget(vm, (unsigned)atoi(bud));
    const char *st = getenv("NX_GC_STRESS");
    if (st && (*st == '1' || *st == '2')) nyx_gc_set_stress(vm, *st - '0');
    if (nyx_load_file(vm, argv[1]) != NYX_OK) {
        printf("Runtime Error: %s" NL, nyx_error(vm));
        return 1;
    }
    int rc = nyx_run(vm);
    const char *gs = getenv("NX_GC_STATS");
    if (gs && *gs == '1') {
        NyxGcInfo g;
        nyx_gc_info(vm, &g);
        fflush(stdout);
        fprintf(stderr, "[gc] купа %zu Б, пік %zu Б, циклів %llu, кроків %llu, звільнено %llu, без бюджету %llu, макс. пауза %.1f мкс (довших за бюджет: %llu, з них через борг: %llu), усього %.1f мс\n",
                g.bytes, g.peak_bytes, g.cycles, g.steps, g.freed_objects, g.fallbacks, g.max_pause_us, g.over_budget, g.assists, g.total_pause_ms);
    }
    int code = nyx_exit_code(vm);
    if (rc == NYX_ERR_RUNTIME) {
        printf("Runtime Error: %s" NL, nyx_error(vm));
        fflush(stdout);
        return 1;
    }
    fflush(stdout);
    return code >= 0 ? code : 0;
}
