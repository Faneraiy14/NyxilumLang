/* Тестовий драйвер regex для nx-next: nyxvm + nxhost/regex.c.
 *   regex_driver файл.nx|файл.nxb
 * Поведінка як у `nx файл`: вивід програми в stdout, необроблена помилка -
 * "Runtime Error: ..." і код 1. Збірка - tests/nxhost/run_regex.sh. */
#include <stdio.h>
#include <string.h>
#include "../../nyxvm/include/nyxvm.h"
#include "../../nxhost/regex.h"

#ifdef _WIN32
#define NL "\r\n"
#else
#define NL "\n"
#endif

int main(int argc, char **argv)
{
    if (argc != 2) {
        fputs("Використання: regex_driver файл.nx|файл.nxb\n", stderr);
        return 2;
    }
    NyxVM *vm = nyx_new();
    nyx_allow(vm, NYX_ALLOW_ALL);
    nxh_register_regex(vm);
    size_t pl = strlen(argv[1]);
    int is_src = pl > 3 && !strcmp(argv[1] + pl - 3, ".nx");
    if ((is_src ? nyx_load_source_file(vm, argv[1]) : nyx_load_file(vm, argv[1])) != NYX_OK) {
        printf("Runtime Error: %s" NL, nyx_error(vm));
        nyx_free(vm);
        return 1;
    }
    int rc = nyx_run(vm);
    if (rc != NYX_OK) printf("Runtime Error: %s" NL, nyx_error(vm));
    fflush(stdout);
    nyx_free(vm);
    return rc != NYX_OK ? 1 : 0;
}
