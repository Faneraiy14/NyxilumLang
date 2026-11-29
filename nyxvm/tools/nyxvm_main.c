/* nyxvm - запуск файлу байткоду: nyxvm програма.nxb
 * Поведінка як у `nx програма.nxb`: вивід програми в stdout, необроблена
 * помилка - "Runtime Error: ..." і код 1, exit(n) - код n.
 * NX_GC_MAX_OBJECTS - ліміт виділень (як у nx). */
#include <stdio.h>
#include <stdlib.h>
#include "../include/nyxvm.h"

int nyx_exit_code(const NyxVM *vm);

int main(int argc, char **argv)
{
    if (argc < 2) {
        fputs("Використання: nyxvm програма.nxb\n", stderr);
        return 2;
    }
    NyxVM *vm = nyx_new();
    const char *lim = getenv("NX_GC_MAX_OBJECTS");
    if (lim && *lim) nyx_set_alloc_limit(vm, atoll(lim));
    if (nyx_load_file(vm, argv[1]) != NYX_OK) {
        printf("Runtime Error: %s\n", nyx_error(vm));
        return 1;
    }
    int rc = nyx_run(vm);
    int code = nyx_exit_code(vm);
    if (rc == NYX_ERR_RUNTIME) {
        printf("Runtime Error: %s\n", nyx_error(vm));
        fflush(stdout);
        return 1;
    }
    fflush(stdout);
    return code >= 0 ? code : 0;
}
