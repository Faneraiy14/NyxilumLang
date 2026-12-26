/*
 * nyxvm - вбудовувана віртуальна машина NyxilumLang (чистий C11).
 *
 * Виконує файли байткоду .nxb (формат - BYTECODE.md у корені репо), які
 * створює `nx build --bytecode`. План розвитку - EMBED_ROADMAP.md.
 *
 * Фаза E2: ядро мови і "чисті" вбудовані функції (рядки, масиви, мапи,
 * математика, JSON, файли через stdio). Фаза E3: інкрементальний збирач
 * сміття з бюджетом часу на крок. Фаза E4: C API для вбудовування -
 * C-функції для скрипта, виклик функцій скрипта, об'єкти програми.
 *
 * Звичайний порядок:
 *   NyxVM *vm = nyx_new();
 *   nyx_register(vm, "малюватиКуб", 2, my_draw, NULL);   // ДО завантаження
 *   if (nyx_load_file(vm, "мод.nxb") != NYX_OK) puts(nyx_error(vm));
 *   nyx_run(vm);                        // верхній рівень скрипта (і main)
 *   nyx_call(vm, "кадр", 1, &dt, NULL); // щокадру
 *   nyx_free(vm);
 *
 * Помилка скрипта ніколи не валить програму: функція повертає код, а
 * текст (з traceback) - nyx_error(vm). Одна VM - один потік за раз; різні
 * VM - у різних потоках одночасно (розділ «Потоки» нижче).
 */
#ifndef NYXVM_H
#define NYXVM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct NyxVM NyxVM;

/* Коди результату. */
enum {
    NYX_OK = 0,
    NYX_ERR_LOAD = 1,     /* файл не прочитався або це не .nxb */
    NYX_ERR_RUNTIME = 2,  /* помилка під час виконання (необроблений throw тощо) */
    NYX_ERR_LIMIT = 3     /* мод зупинено: перевищив ліміт програми (nyx_set_limits) */
};

NyxVM *nyx_new(void);
void nyx_free(NyxVM *vm);   /* libnyxvm-nx.so: усі nyx_free (і потоки VM завершені) - до dlclose */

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

/* ---------- Значення (Фаза E4) ----------
 * NyxVal - значення мови (64 біти, вміст непрозорий). Значення, отримані
 * в C-функції як аргументи чи створені в ній, живі до її повернення;
 * результат nyx_call - до наступного входу в VM. Щоб тримати довше -
 * nyx_pin (тоді збирач його не чіпає) і nyx_unpin. */
typedef uint64_t NyxVal;

enum {
    NYX_T_NULL, NYX_T_BOOL, NYX_T_NUMBER, NYX_T_STRING, NYX_T_ARRAY,
    NYX_T_MAP, NYX_T_STRUCT, NYX_T_FUNCTION, NYX_T_OBJECT, NYX_T_COROUTINE
};

NyxVal nyx_null(void);
NyxVal nyx_bool(int b);
int nyx_stdin_ended(NyxVM *vm);   /* 1 - readLine/readInt дійшов до кінця вводу (stdinEnded()) */
NyxVal nyx_number(double d);
NyxVal nyx_string(NyxVM *vm, const char *utf8);
NyxVal nyx_array_new(NyxVM *vm);
void nyx_array_push(NyxVM *vm, NyxVal arr, NyxVal v);
int nyx_array_len(NyxVal arr);                        /* -1 - не масив */
NyxVal nyx_array_get(NyxVal arr, int i);              /* null поза межами */
/* Нова структура без типу (як результат gc_stats: typeOf - "struct",
 * поля через r.поле) і нова мапа (як newMap()); заповнювати nyx_field_set.
 * nyx_map_keys - масив ключів мапи чи полів структури (null - не вони). */
NyxVal nyx_struct_new(NyxVM *vm);
NyxVal nyx_map_new(NyxVM *vm);
NyxVal nyx_map_keys(NyxVM *vm, NyxVal obj);
/* Поле структури або значення мапи за рядковим ключем: 1 - є, 0 - нема. */
int nyx_field_get(NyxVM *vm, NyxVal obj, const char *key, NyxVal *out);
int nyx_field_set(NyxVM *vm, NyxVal obj, const char *key, NyxVal v);

int nyx_type(NyxVal v);                               /* NYX_T_... */
int nyx_is_number(NyxVal v);
double nyx_to_number(NyxVal v);                       /* 0 - не число */
int nyx_to_bool(NyxVal v);                            /* істинність як в if */
/* Текст значення, як його надрукував би print (UTF-8). Буфер належить VM
 * і живе до наступного виклику nyx_to_string. */
const char *nyx_to_string(NyxVM *vm, NyxVal v);
/* Рядки мови - UTF-16 (як string у .NET). nyx_string_n - з UTF-8 заданої
 * довжини (нульові байти - звичайні символи U+0000; зіпсовані послідовності -
 * U+FFFD), nyx_string_utf16 - з одиниць UTF-16 як є (поодинокі сурогати
 * лишаються). nyx_string_chars - одиниці UTF-16 рядка без копіювання (лише
 * читати), *len - їх кількість; живуть, доки живе значення (див. вище);
 * NULL і *len = 0 - не рядок. */
NyxVal nyx_string_n(NyxVM *vm, const char *utf8, size_t len);
NyxVal nyx_string_utf16(NyxVM *vm, const uint16_t *chars, size_t len);
const uint16_t *nyx_string_chars(NyxVal v, size_t *len);

/* Вивід print буферизується у VM; nyx_flush дописує буфер у stdout. Для
 * господаря, що сам пише в stdout (printf тощо), чекає, віддає керування
 * іншому потоку чи завершує процес: спершу fflush(stdout) свого буфера, тоді
 * nyx_flush(vm) - порядок рядків той, у якому їх надруковано. Кликати в
 * потоці, де зараз працює VM. */
void nyx_flush(NyxVM *vm);

int nyx_pin(NyxVM *vm, NyxVal v);                     /* номер закріплення */
NyxVal nyx_pinned(const NyxVM *vm, int pin);
void nyx_unpin(NyxVM *vm, int pin);

/* ---------- C-функції для скрипта ----------
 * У скрипті - `extern func ім'я(параметри)` (зазвичай у модулі програми,
 * який мод імпортує). Реєструвати ДО nyx_load_*: завантаження звіряє
 * кожну extern-функцію файлу з зареєстрованими (ім'я і кількість
 * аргументів) і без збігу не запускає скрипт - NYX_ERR_LOAD з поясненням.
 * arity -1 - будь-яка кількість.
 * C-функція повертає NYX_OK (результат - у *ret, типово null) або
 * nyx_raise(vm, "текст") - це помилка скрипта, яку ловить try/catch. */
typedef int (*NyxCFunction)(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud);

int nyx_register(NyxVM *vm, const char *name, int arity, NyxCFunction fn, void *ud);
int nyx_raise(NyxVM *vm, const char *message);        /* завжди NYX_ERR_RUNTIME */

/* ---------- Виклик скрипта з C ----------
 * Після nyx_run (глобальні змінні вже ініціалізовані). ret може бути NULL.
 * Помилка не ламає VM: наступні виклики працюють. */
int nyx_has_function(const NyxVM *vm, const char *name);
int nyx_call(NyxVM *vm, const char *name, int argc, const NyxVal *argv, NyxVal *ret);
int nyx_call_value(NyxVM *vm, NyxVal fn, int argc, const NyxVal *argv, NyxVal *ret);
int nyx_get_global(NyxVM *vm, const char *name, NyxVal *out);   /* 1 - є */
void nyx_set_global(NyxVM *vm, const char *name, NyxVal v);

/* ---------- Пісочниця для модів (Фаза E6) ----------
 * За замовчуванням мод нічого не має з ОС: файли, stdin, exit() дають
 * помилку «програма не дала дозволу» (print лишається). Програма дає
 * дозволи сама: */
enum {
    NYX_ALLOW_FILES = 1,  /* readFile, writeFile, appendFile, readLines, fileExists, deleteFile */
    NYX_ALLOW_STDIN = 2,  /* readLine, readInt, readDouble */
    NYX_ALLOW_EXIT = 4,   /* exit(n) завершує виконання скрипта */
    NYX_ALLOW_ALL = 7     /* libnyxvm-nx: лише тоді гарячі цикли - машинним кодом (чужому скрипту - ні) */
};
void nyx_allow(NyxVM *vm, unsigned flags);
/* Ліміти (0 - без ліміту, так за замовчуванням). Інструкції - на кожен
 * вхід з C (nyx_run, nyx_call, nyx_call_value, nyx_resume) разом з
 * колбеками й корутинами всередині: нескінченний цикл мода зупиняється.
 * Пам'ять - купа VM у байтах. Перевищення: виклик повертає NYX_ERR_LIMIT
 * з поясненням у nyx_error; try/catch мода цю помилку не ловить; VM
 * лишається придатною (наступні виклики працюють, якщо мод не тримає
 * пам'ять у глобальних). */
void nyx_set_limits(NyxVM *vm, unsigned long long max_instructions, size_t max_memory_bytes);

/* ---------- Гаряче перезавантаження (Фаза E7) ----------
 * Новий байткод у тій самій VM, між викликами (не з C-функції, яку
 * викликав скрипт). Верхній рівень нової версії виконується знову:
 * звичайні глобальні отримують нові значення, а оголошені як
 *     var state рахунок = 0
 * зберігають значення з попередньої версії. Новий файл не завантажився
 * (зіпсований, не та extern-функція) - NYX_ERR_LOAD, працює стара
 * версія. Функції-значення, які тримає програма чи стан, знаходяться
 * за іменем у новій версії; лямбди й корутини, призупинені в старому
 * коді, дають зрозумілу помилку - їх треба створити заново. */
int nyx_reload_bytes(NyxVM *vm, const unsigned char *data, size_t size);
int nyx_reload_file(NyxVM *vm, const char *path);

/* ---------- Запуск з тексту .nx (Фаза E8) ----------
 * Компілятор мови вшитий у nyxvm (написаний самою мовою) - .NET не
 * потрібен. Байткод той самий, що дає `nx build --bytecode`.
 * import: файли з теки вхідного файлу (вийти з неї не можна, "../" і
 * абсолютні шляхи не працюють) і вшита стандартна бібліотека
 * (bytes, collections, crypto, datetime, strings, testing, url, vec). nyx_load_source
 * (текст з пам'яті, name - лише ім'я для повідомлень) бачить тільки
 * стандартну бібліотеку. Помилка розбору чи компіляції - NYX_ERR_LOAD,
 * текст у nyx_error. Reload - як nyx_reload_file (стара версія лишається). */
int nyx_load_source(NyxVM *vm, const char *name, const char *src, size_t len);
int nyx_load_source_file(NyxVM *vm, const char *path);
int nyx_reload_source_file(NyxVM *vm, const char *path);
/* Лише компіляція: *out - байти .nxb, звільняти nyx_bytes_free. */
int nyx_compile_file(NyxVM *vm, const char *path, unsigned char **out, size_t *out_len);
/* Компіляція для господаря-інструмента (як `nx файл.nx`), без пісочниці
 * теки мода: import бачить усю файлову систему - відносні шляхи ("../"),
 * абсолютні, nx_modules/ з підйомом до кореня, NX_PATH (nx_path, розділювач
 * ':' або ';' на Windows; NULL - нема). cwd - поточна тека (абсолютна) для
 * відносних шляхів; ядро ОС не питає, тож її дає господар. stdlib_dir -
 * тека стандартної бібліотеки (як lib/ поруч з nx), NULL - вшита. Для модів не
 * годиться: їм - nyx_load_source_file. */
int nyx_compile_file_fs(NyxVM *vm, const char *path, const char *cwd, const char *nx_path,
                        const char *stdlib_dir, unsigned char **out, size_t *out_len);
void nyx_bytes_free(unsigned char *bytes);

/* ---------- Профайлер (Фаза E9) ----------
 * nyx_profile(vm, 1) - почати заново, 0 - зупинити. Звіт - текстова
 * таблиця функцій скрипта за власним часом (без викликаних функцій
 * скрипта): власний, загальний (мс), кількість викликів. Буфер належить
 * VM і живе до наступного nyx_profile_report чи nyx_profile(vm, 1).
 * Вимкнений профайлер на швидкість не впливає. */
void nyx_profile(NyxVM *vm, int on);
const char *nyx_profile_report(NyxVM *vm);

/* ---------- Корутини (Фаза E5) ----------
 * Сцена в скрипті - звичайний послідовний код з wait(сек)/yield(v);
 * програма щокадру прокручує її:
 *   NyxVal co;
 *   nyx_coroutine(vm, "сцена", 0, NULL, &co);
 *   int pin = nyx_pin(vm, co);                 // C тримає між кадрами
 *   ... щокадру:
 *   if (!nyx_coroutine_done(nyx_pinned(vm, pin)))
 *       nyx_resume(vm, nyx_pinned(vm, pin), nyx_number(dt), NULL);
 * resume віддає код корутині до наступного yield/wait чи кінця; поки
 * триває wait, лише відлічує dt. out - значення yield(v) або результат
 * функції наприкінці. Помилка в корутині (NYX_ERR_RUNTIME, текст -
 * nyx_error) робить її завершеною, VM живе далі. */
int nyx_coroutine(NyxVM *vm, const char *name, int argc, const NyxVal *argv, NyxVal *co);
int nyx_coroutine_value(NyxVM *vm, NyxVal fn, int argc, const NyxVal *argv, NyxVal *co);
int nyx_resume(NyxVM *vm, NyxVal co, NyxVal in, NyxVal *out);
int nyx_coroutine_done(NyxVal co);                    /* 1 - завершилась (або не корутина) */

/* ---------- Об'єкти програми ----------
 * Непрозорий handle на C-дані з методами: у скрипті `вікно.малювати(кут)`.
 * Метод отримує argv[0] = сам об'єкт, далі аргументи; arity - без self.
 * finalize (може бути NULL) викликається, коли збирач звільняє об'єкт
 * або при nyx_free. */
typedef struct NyxClass NyxClass;

NyxClass *nyx_class_new(NyxVM *vm, const char *name, void (*finalize)(void *ptr, void *ud), void *ud);
int nyx_class_method(NyxClass *cls, const char *name, int arity, NyxCFunction fn, void *ud);
NyxVal nyx_object(NyxVM *vm, NyxClass *cls, void *ptr);
void *nyx_object_ptr(NyxVal v, const NyxClass *cls);  /* NULL - не об'єкт цього класу */

/* Ліміт кількості виділень масивів/структур/мап (як gc_limit у скрипті);
 * 0 - без ліміту. */
void nyx_set_alloc_limit(NyxVM *vm, long long max_objects);

/* Для довгої функції господаря, що викликає скрипт багато разів (напр.
 * сервер з обробниками): викликана з неї, дозволяє збирачу працювати у
 * вкладених викликах скрипта до її повернення. Умова - функція не тримає
 * незакріплених значень VM між викликами (свої - через nyx_pin, аргументи
 * argv після цього не читати). Без неї збирач у вкладених викликах стоїть,
 * і пам'ять росте до повернення функції. Діє, лише якщо нижчі C-кадри теж
 * безпечні. */
void nyx_native_gc_safe(NyxVM *vm);

/* ---------- Потоки (H3.2) ----------
 * Різні VM можуть працювати в різних потоках одночасно (кожна VM - лише в
 * одному потоці за раз; передати VM іншому потоку можна, якщо господар
 * синхронізує передачу). Спільного змінного стану між VM немає. Потоки
 * створює господар - ядро nyxvm лишається чистим C11 без ОС.
 *
 * NyxPack - глибока копія значення поза будь-якою купою: масиви, мапи,
 * структури, функції з захопленими значеннями (цикли й спільні частини
 * зберігаються). Пакувати - у потоці VM-джерела, розпаковувати - у потоці
 * VM-одержувача; сам пакет ні до VM, ні до потоку не прив'язаний.
 * Об'єкти програми переносяться лише класів, позначених
 * nyx_class_shareable: пакет і кожна копія тримають посилання (retain),
 * звільняє finalize класу; у VM-одержувачі шукається клас з тим самим
 * ім'ям. Корутини й інші об'єкти - NULL і текст у nyx_error. */
typedef struct NyxPack NyxPack;
NyxPack *nyx_pack(NyxVM *vm, NyxVal v);
NyxPack *nyx_pack_globals(NyxVM *vm);                 /* усі задані глобальні змінні */
/* count_allocs - зарахувати масиви/мапи/структури копії до
 * gc_stats().allocated (як DeepCopy у C#-nx). NYX_OK або помилка з nyx_error. */
int nyx_unpack(NyxVM *vm, const NyxPack *p, int count_allocs, NyxVal *out);
int nyx_unpack_globals(NyxVM *vm, const NyxPack *p, int count_allocs);
void nyx_pack_free(NyxPack *p);
int nyx_class_shareable(NyxClass *cls, void (*retain)(void *ptr, void *ud));
NyxClass *nyx_class_find(NyxVM *vm, const char *name);   /* клас цієї VM за іменем, NULL - нема */
/* Копія завантаженого .nxb (звільняти nyx_bytes_free), NULL - програми нема.
 * VM воркера: nyx_new, ті самі nyx_register, nyx_load_bytes(копія),
 * nyx_ready (верхній рівень НЕ виконується - глобальні дає господар через
 * nyx_unpack_globals), далі nyx_call_value. */
unsigned char *nyx_program_bytes(const NyxVM *vm, size_t *len);
int nyx_ready(NyxVM *vm);
/* Лічильник gc_stats().allocated: господар додає до нього лічильник
 * воркера, коли той завершився (у C#-nx лічильник один на процес). */
long long nyx_alloc_count(const NyxVM *vm);
void nyx_alloc_count_add(NyxVM *vm, long long n);

#ifdef __cplusplus
}
#endif

#endif
