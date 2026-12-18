/* Точка входу nyxvm для браузерної пісочниці (playground/).
 *
 * Збирається clang --target=wasm32-wasi з wasi-libc (playground/build.sh). Сторінка викликає
 * nxp_run з текстом програми; print іде у stdout (fd_write), readLine читає stdin (fd_read) -
 * обидва обслуговує невеликий WASI-шар у wasi.js. Файлів, мережі й процесів у пісочниці немає:
 * nyx_allow дозволяє лише stdin і exit, а обмеження інструкцій і пам'яті не дають програмі
 * зависнути чи з'їсти вкладку. import "..." бачить вшиту стандартну бібліотеку (lib/). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nyxvm.h"

int nyx_exit_code(const NyxVM *vm);   /* як у tools/nyxvm_main.c: -1 - exit() не викликали */

#ifdef __wasm__
#define EXPORT(name) __attribute__((export_name(name)))
#else
#define EXPORT(name)   /* звичайна збірка для test/native_main.c */
#endif

EXPORT("nxp_alloc") void *nxp_alloc(size_t n) { return malloc(n ? n : 1); }
EXPORT("nxp_free") void nxp_free(void *p) { free(p); }

/* 0 - виконано; 1 - помилка компіляції чи виконання; 3 - перевищено обмеження;
 * інше - код exit(n). Текст помилки вже надруковано в stdout, як у nyxvm. */
EXPORT("nxp_run") int nxp_run(const char *src, size_t len, double max_insn, double max_mem)
{
    NyxVM *vm = nyx_new();
    if (!vm) { puts("Runtime Error: не вистачило пам'яті"); fflush(stdout); return 1; }
    nyx_allow(vm, NYX_ALLOW_STDIN | NYX_ALLOW_EXIT);
    nyx_set_limits(vm, (unsigned long long)max_insn, (size_t)max_mem);
    int rc = nyx_load_source(vm, "/mod/main.nx", src, len);
    if (rc != NYX_OK) {
        printf("Runtime Error: %s\n", nyx_error(vm));
        fflush(stdout);
        nyx_free(vm);
        return 1;
    }
    rc = nyx_run(vm);
    int code = nyx_exit_code(vm);
    if (rc == NYX_ERR_RUNTIME || rc == NYX_ERR_LIMIT) printf("Runtime Error: %s\n", nyx_error(vm));
    nyx_flush(vm);
    fflush(stdout);
    nyx_free(vm);
    if (rc == NYX_ERR_LIMIT) return 3;
    if (rc == NYX_ERR_RUNTIME) return 1;
    return code >= 0 ? code : 0;
}
