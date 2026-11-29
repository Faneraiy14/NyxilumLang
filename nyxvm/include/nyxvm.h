/*
 * nyxvm - вбудовувана віртуальна машина NyxilumLang (чистий C11).
 *
 * Виконує файли байткоду .nxb (формат - BYTECODE.md у корені репо), які
 * створює `nx build --bytecode`. План розвитку - EMBED_ROADMAP.md.
 *
 * Фаза E2: ядро мови і "чисті" вбудовані функції (рядки, масиви, мапи,
 * математика, JSON, файли через stdio). Фаза E3: інкрементальний збирач
 * сміття з бюджетом часу на крок. Повний C API для вбудовування
 * (виклик функцій скрипта, реєстрація C-функцій, об'єкти програми) - Фаза E4.
 */
#ifndef NYXVM_H
#define NYXVM_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct NyxVM NyxVM;

/* Коди результату. */
enum {
    NYX_OK = 0,
    NYX_ERR_LOAD = 1,     /* файл не прочитався або це не .nxb */
    NYX_ERR_RUNTIME = 2   /* помилка під час виконання (необроблений throw тощо) */
};

NyxVM *nyx_new(void);
void nyx_free(NyxVM *vm);

/* Завантажити байткод з пам'яті або з файлу. */
int nyx_load_bytes(NyxVM *vm, const unsigned char *data, size_t size);
int nyx_load_file(NyxVM *vm, const char *path);

/* Виконати завантажену програму від початку. */
int nyx_run(NyxVM *vm);

/* Текст останньої помилки (UTF-8), "" якщо помилки не було. */
const char *nyx_error(const NyxVM *vm);

/* ---------- Збирач сміття (Фаза E3) ----------
 * Інкрементальний: працює сам на безпечних точках, кожен крок - не довше
 * за бюджет (типово 1000 мкс). Програма-господар може ще й сама дати збирачу час у
 * паузі кадру: nyx_gc_step(vm, мкс). */
typedef struct NyxGcInfo {
    size_t bytes, peak_bytes;          /* зараз у купі / найбільше за весь час */
    unsigned long long cycles, steps, freed_objects;
    unsigned long long fallbacks;      /* скільки разів довелось доробити цикл без бюджету */
    double max_pause_us, total_pause_ms;
    unsigned long long over_budget;    /* кроків, довших за бюджет */
    unsigned long long assists;        /* з них - через борг: виділення випереджали збирач */
} NyxGcInfo;

void nyx_gc_set_budget(NyxVM *vm, unsigned budget_us);
int nyx_gc_step(NyxVM *vm, unsigned budget_us);   /* 1 - цикл завершився */
void nyx_gc_collect(NyxVM *vm);                   /* повний цикл */
void nyx_gc_info(const NyxVM *vm, NyxGcInfo *out);
void nyx_gc_set_stress(NyxVM *vm, int on);        /* повний цикл на кожній безпечній точці - для тестів */

/* Ліміт кількості виділень масивів/структур/мап (як gc_limit у скрипті);
 * 0 - без ліміту. */
void nyx_set_alloc_limit(NyxVM *vm, long long max_objects);

#ifdef __cplusplus
}
#endif

#endif
