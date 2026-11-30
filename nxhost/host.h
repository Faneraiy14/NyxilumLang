/* nxhost - спільне для модулів nx-next (SELFHOST_ROADMAP.md, H3).
 *
 * nx-next - програма-господар для nyxvm: запускає скрипти .nx/.nxb, як
 * `nx файл.nx`, і дає їм через C API (nyx_register) вбудовані функції, яких
 * немає в ядрі nyxvm (файли й теки, ОС, час, процеси, криптовипадковість).
 * Ядро nyxvm - чистий C11 без ОС; системні виклики (POSIX/Win32) - лише тут.
 * Імена й поведінка функцій - як у C# (VirtualMachine.cs, Runtime/Modules). */
#ifndef NXHOST_HOST_H
#define NXHOST_HOST_H

#ifndef _WIN32
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include <stddef.h>
#include "../nyxvm/include/nyxvm.h"

/* Пісочниця NX_SANDBOX=1 (sandbox.c): модулі реєструють функції через nyx_register, а тут
 * воно стає nxh_register - той обгортає функції з таблиці sandbox.c перевіркою шляху/мережі/процесу. */
int nxh_register(NyxVM *vm, const char *name, int arity, NyxCFunction fn, void *ud);
int nxh_sandbox_on(void);
int nxh_sandbox_path(NyxVM *vm, const char *path);   /* 0 - можна, інакше помилку піднято */
void nxh_register_sandbox(NyxVM *vm);                /* readFile... ядра - у пісочниці */
#ifndef NXH_NO_REGISTER_MACRO
#define nyx_register(vm, name, arity, fn, ud) nxh_register(vm, name, arity, fn, ud)
#endif

#ifdef _WIN32
#include <wchar.h>
#endif

/* Текст "Index was outside the bounds of the array." - як у C#, коли
 * вбудованій функції передали замало аргументів. */
#define NXH_IDX_MSG "Index was outside the bounds of the array."
#define NXH_NEED(n) do { if (argc < (n)) return nyx_raise(vm, NXH_IDX_MSG); } while (0)
#define NXH_FN(name) static int name(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)

/* Стан запуску (main.c). */
extern char **nxh_script_args;     /* аргументи після імені файлу */
extern int nxh_script_argc;
extern char *nxh_script_dir;       /* тека головного файлу (повний шлях) */

/* args[i]?.ToString() ?? "" - копія UTF-8, звільняти free. */
char *nxh_str(NyxVM *vm, NyxVal v);
/* Convert.ToDouble / (int)Convert.ToDouble / Convert.ToInt32; помилка -
 * nyx_raise (повертає не NYX_OK). */
int nxh_num(NyxVM *vm, NyxVal v, double *out);
int nxh_trunc(NyxVM *vm, NyxVal v, int *out);
int nxh_int32(NyxVM *vm, NyxVal v, int *out);
/* nyx_raise з форматуванням */
int nxh_raisef(NyxVM *vm, const char *fmt, ...);
/* Math.Round(x, digits) - заокруглення до парного, як у .NET */
double nxh_round(double x, int digits);

/* Повний шлях (Path.GetFullPath), копія - free. */
char *nxh_full_path(const char *p);
/* Поточна тека (UTF-8), копія - free; NULL - не вдалося. */
char *nxh_getcwd(void);
/* Тека шляху (Path.GetDirectoryName), копія - free. */
char *nxh_dirname(const char *p);
/* Шлях до виконуваного файлу nx-next, копія - free. */
char *nxh_exe_path(void);
/* Змінна середовища (UTF-8), копія - free; NULL - нема. */
char *nxh_getenv(const char *name);
/* Текст останньої помилки ОС (як Message винятку .NET), статичний буфер. */
const char *nxh_os_error(void);

#ifdef _WIN32
wchar_t *nxh_wide(const char *utf8);      /* free */
char *nxh_utf8(const wchar_t *w);         /* free */
#endif

/* print VM буферизує сама; скинути перед власним виводом, паузою, виходом,
 * передачею керування іншому потоку: fflush(stdout), тоді nyx_flush(vm). */
void nxh_flush(NyxVM *vm);

/* Реєстрація груп функцій. */
void nxh_register_fs(NyxVM *vm);
void nxh_register_os(NyxVM *vm);
void nxh_register_time(NyxVM *vm);
void nxh_register_proc(NyxVM *vm);
void nxh_register_crypto(NyxVM *vm);
void nxh_time_init(void);

#endif
