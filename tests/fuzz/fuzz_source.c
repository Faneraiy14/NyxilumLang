/* Фазинг вшитого компілятора (SELFHOST_ROADMAP Q3): будь-який текст як
 * .nx - лише помилка розбору/компіляції чи виконання, без падіння
 * процесу. Скомпільоване виконується в пісочниці з лімітами.
 * Збірка й запуск - tests/fuzz/run_fuzz.sh. */
#include "nyxvm.h"
#include <stdint.h>
#include <stddef.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    NyxVM *vm = nyx_new();
    nyx_allow(vm, 0);
    nyx_set_limits(vm, 200000, 64u << 20);
    if (nyx_load_source(vm, "фаз.nx", (const char *)data, size) == NYX_OK) nyx_run(vm);
    nyx_free(vm);
    return 0;
}
