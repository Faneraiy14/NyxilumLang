/* Фазинг nyxvm (SELFHOST_ROADMAP Q3): будь-які байти як .nxb не мають
 * валити процес - лише NYX_ERR_LOAD/RUNTIME/LIMIT. Пісочниця без дозволів,
 * ліміти інструкцій і пам'яті (нескінченний цикл - не баг).
 * Збірка й запуск - tests/fuzz/run_fuzz.sh. */
#include "nyxvm.h"
#include <stdint.h>
#include <stddef.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    NyxVM *vm = nyx_new();
    nyx_allow(vm, 0);
    nyx_set_limits(vm, 200000, 64u << 20);
    if (nyx_load_bytes(vm, data, size) == NYX_OK) nyx_run(vm);
    nyx_free(vm);
    return 0;
}
