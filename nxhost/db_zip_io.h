/* nxhost/db_zip_io.h - файли для db.c і zip.c так, як їх відкриває
 * FileStream у .NET: режими (Open/OpenOrCreate/Create/CreateNew), спільний
 * доступ FileShare (Windows - справжні режими спільного доступу; Linux -
 * flock, як емулює .NET: FileShare.None - виключне блокування, інакше -
 * спільне лише для відкриття без запису) і тексти помилок .NET з повним
 * шляхом. Шляхи - UTF-8 (на Windows - через широкі API). */
#ifndef NXHOST_DB_ZIP_IO_H
#define NXHOST_DB_ZIP_IO_H

#include <stddef.h>
#include <stdint.h>
#include "../nyxvm/include/nyxvm.h"

typedef struct NxhFile NxhFile;

enum { NXH_FA_READ = 1, NXH_FA_WRITE = 2, NXH_FA_RW = 3 };          /* FileAccess */
enum { NXH_FM_OPEN, NXH_FM_OPEN_OR_CREATE, NXH_FM_CREATE, NXH_FM_CREATE_NEW };  /* FileMode */
enum { NXH_FS_NONE, NXH_FS_READ, NXH_FS_RW };                       /* FileShare */

/* NULL - помилка, *err - текст .NET (free). unix_mode - права нового файлу
 * (0 - типові 0666, як у .NET), до них ще застосовується umask. */
NxhFile *nxh_fopen(const char *path, int access, int mode, int share, unsigned unix_mode, char **err);
/* Прочитати до n байтів (повторює короткі читання): кількість, -1 - помилка. */
long nxh_fread(NxhFile *f, void *buf, size_t n);
/* 0 - гаразд; помилка - -1 і *err (free), якщо err не NULL */
int nxh_fwrite(NxhFile *f, const void *buf, size_t n, char **err);
int64_t nxh_fsize(NxhFile *f);
int nxh_fseek(NxhFile *f, int64_t pos);
int nxh_ftruncate(NxhFile *f, int64_t len);
int nxh_fsync(NxhFile *f);
void nxh_fclose(NxhFile *f);
/* Права й тип файлу (st_mode; на Windows 0) і час зміни (секунди Unix). */
int nxh_fstat(NxhFile *f, unsigned *mode, int64_t *mtime);
/* Шлях, з яким відкрито (повний). */
const char *nxh_fpath(const NxhFile *f);

/* Що за шляхом (з переходом за посиланнями): 0 - нема, 1 - файл, 2 - тека. */
int nxh_path_kind(const char *p);
/* Directory.CreateDirectory: NULL - гаразд, інакше текст помилки (free). */
char *nxh_mkdirs(const char *p);
/* Path.Combine(a, b) (free). */
char *nxh_path_combine(const char *a, const char *b);
/* Абсолютний шлях (Path.IsPathRooted). */
int nxh_path_rooted(const char *p);
/* File.Move(from, to, overwrite: true); NULL - гаразд, інакше текст (free). */
char *nxh_move_replace(const char *from, const char *to);
/* File.Delete; NULL - гаразд (і коли файлу нема). */
char *nxh_delete_file(const char *p);
/* File.SetLastWriteTime місцевим часом. */
void nxh_set_mtime_local(const char *p, int year, int mon, int day, int hour, int min, int sec);
/* Місцевий час із секунд Unix: рік, місяць, ... секунда (масив з 6). */
void nxh_local_time(int64_t t, int out[6]);

/* Вміст теки в порядку ОС (як .NET: readdir / FindFirstFile), без "." і "..".
 * NULL - помилка, *err (free). */
typedef struct NxhDir NxhDir;
NxhDir *nxh_dir_open(const char *path, char **err);
/* Наступне ім'я (живе до наступного виклику); NULL - кінець. *is_dir -
 * тека (з переходом за посиланням), *is_link - символьне посилання. */
const char *nxh_dir_next(NxhDir *d, int *is_dir, int *is_link);
void nxh_dir_close(NxhDir *d);

/* Текст помилки останньої операції ОС для шляху (як .NET), free.
 * dir_error - помилку «нема» віднести до теки (DirectoryNotFound). */
char *nxh_io_error(const char *path, int dir_error);
/* Текст помилки зі скопійованим кодом errno (POSIX) / GetLastError (Windows). */
char *nxh_io_error_code(const char *path, int code, int dir_error);

/* ---------- рядки мови (через C API: nyx_string_n, nyx_string_chars) ---------- */
/* Байти UTF-8 -> рядок мови, як Encoding.UTF8.GetString: кожна хибна
 * послідовність - U+FFFD; нульові байти зберігаються. */
NyxVal nxh_bytes_to_string(NyxVM *vm, const unsigned char *p, size_t n);
/* args[i]?.ToString() ?? "" у UTF-8 (як Encoding.UTF8.GetBytes: самотні
 * сурогати - U+FFFD), з нульовими байтами; *len - довжина; free. */
char *nxh_arg_bytes(NyxVM *vm, NyxVal v, size_t *len);
/* Виправити UTF-8, як декодер .NET (free); *out_len - довжина. */
char *nxh_utf8_fix(const unsigned char *p, size_t n, size_t *out_len);
/* Рядок мови в UTF-16 (копія, free); для не-рядків - ToString. */
uint16_t *nxh_arg_utf16(NyxVM *vm, NyxVal v, size_t *len);

#endif
