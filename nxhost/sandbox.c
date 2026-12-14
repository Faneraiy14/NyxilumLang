/* Пісочниця NX_SANDBOX=1 (H8 крок 11; як Runtime/Sandbox.cs у C#-nx).
 *
 * Для ненадійного коду (напр. NyxilumMcp запускає код від ШІ). Вимкнена, доки
 * в середовищі нема NX_SANDBOX=1. Коли ввімкнена:
 *   - файли й теки - лише всередині поточної робочої теки (абсолютні шляхи,
 *     "../.." і символічні посилання назовні - помилка);
 *   - мережа (tcp/ws/http) і запуск процесів - заборонені повністю.
 * Тексти помилок - дослівно як у C#.
 *
 * Як: усі модулі nxhost реєструють функції через nyx_register, а host.h у
 * режимі NXH_SANDBOX_WRAP підміняє його на nxh_register (нижче) - та для
 * функцій з таблиці реєструє обгортку, що спершу перевіряє, потім кличе
 * справжню. Шість файлових функцій ядра nyxvm (readFile...) господар не
 * реєструє, тож у пісочниці вони реєструються тут заново (функція господаря
 * затуляє вбудовану з тим самим ім'ям). Лише публічний C API nyxvm.h -
 * однаково працює з C nyxvm і з nyxvm-nx.
 *
 * Windows: перевіряється лише текстовий шлях (GetFullPathName); символічні
 * посилання й junction не розкриваються - на відміну від C#. */
#define NXH_NO_REGISTER_MACRO
#include "host.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#include <limits.h>
#endif

#ifdef _WIN32
#define SEP '\\'
#else
#define SEP '/'
#endif

int nxh_sandbox_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("NX_SANDBOX");
        on = e && !strcmp(e, "1");
    }
    return on;
}

/* ---------- перевірка шляху (Sandbox.CheckPath) ---------- */

static int inside(const char *p, const char *root)
{
    size_t n = strlen(root);
    if (!strcmp(p, root)) return 1;
    if (n > 0 && root[n - 1] == SEP) return !strncmp(p, root, n);   /* корінь диска / "/" */
    return !strncmp(p, root, n) && p[n] == SEP;
}

#ifndef _WIN32
/* Фізичне розкриття шляху (аудит 2.4b, 02.12.2026): raw - абсолютний, НЕ нормалізований.
 * По компонентах від кореня: ".." - батько ВЖЕ розкритого префікса (лексичне прибирання ".."
 * пропускало "lnk/../x" назовні), кожне посилання - і висяче (lstat, не stat) - підставляється
 * в решту шляху. NULL - понад 40 посилань. (C# ResolveRealPath має ті самі дві діри.) */
static char *resolve_real(const char *raw)
{
    char *cur = strdup("/");
    char *rest = strdup(raw);
    size_t s = 0;
    int links = 0;
    for (;;) {
        while (rest[s] == '/') s++;
        if (!rest[s]) break;
        size_t e = s;
        while (rest[e] && rest[e] != '/') e++;
        size_t n = e - s;
        if (n == 1 && rest[s] == '.') { s = e; continue; }
        if (n == 2 && rest[s] == '.' && rest[s + 1] == '.') {
            char *q = strrchr(cur, '/');
            if (q == cur) cur[1] = 0; else *q = 0;
            s = e;
            continue;
        }
        size_t cl = strlen(cur);
        char *next = malloc(cl + n + 2);
        memcpy(next, cur, cl);
        size_t k = cl;
        if (k == 0 || next[k - 1] != '/') next[k++] = '/';
        memcpy(next + k, rest + s, n);
        next[k + n] = 0;
        struct stat lst;
        if (lstat(next, &lst) == 0 && S_ISLNK(lst.st_mode)) {
            char buf[PATH_MAX + 1];
            ssize_t m = readlink(next, buf, PATH_MAX);
            free(next);
            if (m <= 0 || ++links > 40) { free(cur); free(rest); return NULL; }
            buf[m] = 0;
            size_t rl = strlen(rest + e);
            char *nr = malloc((size_t)m + rl + 2);
            memcpy(nr, buf, (size_t)m);
            nr[m] = '/';
            memcpy(nr + m + 1, rest + e, rl + 1);
            if (buf[0] == '/') cur[1] = 0;
            free(rest);
            rest = nr;
            s = 0;
            continue;
        }
        free(cur);
        cur = next;
        s = e;
    }
    free(rest);
    return cur;
}
#endif

/* 0 - можна; інакше помилку вже піднято (nyx_raise) */
int nxh_sandbox_path(NyxVM *vm, const char *path)
{
    if (!nxh_sandbox_on()) return 0;
    char *full = nxh_full_path(path);
    char *cwd = nxh_getcwd();
    char *root = nxh_full_path(cwd ? cwd : ".");
    free(cwd);
    int rc = 0;
    if (!inside(full, root)) {
        rc = nxh_raisef(vm, "Пісочниця: доступ до файлу поза робочою директорією заборонено ('%s')", path);
    }
#ifndef _WIN32
    else {
        char *raw;
        if (path[0] == '/') raw = strdup(path);
        else {
            size_t rl = strlen(root), pl = strlen(path);
            raw = malloc(rl + pl + 2);
            memcpy(raw, root, rl);
            raw[rl] = '/';
            memcpy(raw + rl + 1, path, pl + 1);
        }
        char *res = resolve_real(raw);
        free(raw);
        if (!res) rc = nyx_raise(vm, "Пісочниця: забагато рівнів символічних посилань у шляху.");
        else {
            if (!inside(res, root))
                rc = nxh_raisef(vm, "Пісочниця: символічне посилання веде поза робочу директорію ('%s' → '%s')", path, res);
            free(res);
        }
    }
#endif
    free(full);
    free(root);
    return rc;
}

/* ---------- обгортки функцій господаря ---------- */

enum { K_PATH = 1, K_NET = 2, K_PROC = 3 };

typedef struct {
    const char *name;
    int kind;
    int p1, p2;   /* індекси аргументів-шляхів (-1 - нема) */
} Rule;

static const Rule RULES[] = {
    { "makeDir", K_PATH, 0, -1 }, { "dirExists", K_PATH, 0, -1 }, { "deleteDir", K_PATH, 0, -1 },
    { "listDir", K_PATH, 0, -1 }, { "movePath", K_PATH, 0, 1 }, { "copyFile", K_PATH, 0, 1 },
    { "fileModified", K_PATH, 0, -1 }, { "dbOpen", K_PATH, 0, -1 }, { "osDiskFree", K_PATH, 0, -1 },
    { "zipExtract", K_PATH, 0, 1 }, { "zipEntries", K_PATH, 0, -1 }, { "zipExtractEntry", K_PATH, 0, 2 },
    { "zipCreate", K_PATH, 0, 1 }, { "readFileBytes", K_PATH, 0, -1 }, { "writeFileBytes", K_PATH, 0, -1 },
    { "appendFileBytes", K_PATH, 0, -1 }, { "tarExtract", K_PATH, 0, 1 }, { "tarEntries", K_PATH, 0, -1 },
    { "tcpConnect", K_NET, -1, -1 }, { "wsConnect", K_NET, -1, -1 }, { "httpServer", K_NET, -1, -1 },
    { "httpGet", K_NET, -1, -1 }, { "urlStatus", K_NET, -1, -1 }, { "httpPost", K_NET, -1, -1 },
    { "httpRequest", K_NET, -1, -1 },
    { "procStart", K_PROC, -1, -1 }, { "procRun", K_PROC, -1, -1 }, { "osProcessList", K_PROC, -1, -1 },
};

typedef struct {
    const Rule *rule;
    NyxCFunction fn;
    void *ud;
} Wrap;

static int check_arg(NyxVM *vm, int argc, const NyxVal *argv, int i)
{
    if (i < 0 || i >= argc) return 0;   /* замало аргументів - хай скаже сама функція */
    char *p = nxh_str(vm, argv[i]);
    int rc = nxh_sandbox_path(vm, p);
    free(p);
    return rc;
}

static int wrapped(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    Wrap *w = ud;
    if (w->rule->kind == K_NET) return nyx_raise(vm, "Пісочниця: мережевий доступ заборонено (NX_SANDBOX=1)");
    if (w->rule->kind == K_PROC) return nyx_raise(vm, "Пісочниця: запуск зовнішніх процесів заборонено (NX_SANDBOX=1)");
    int rc = check_arg(vm, argc, argv, w->rule->p1);
    if (!rc) rc = check_arg(vm, argc, argv, w->rule->p2);
    if (rc) return rc;
    return w->fn(vm, argc, argv, ret, w->ud);
}

int nxh_register(NyxVM *vm, const char *name, int arity, NyxCFunction fn, void *ud)
{
    if (nxh_sandbox_on()) {
        for (size_t i = 0; i < sizeof RULES / sizeof RULES[0]; i++) {
            if (strcmp(RULES[i].name, name)) continue;
            Wrap *w = malloc(sizeof *w);   /* живе, доки живе VM (процес) */
            w->rule = &RULES[i];
            w->fn = fn;
            w->ud = ud;
            return nyx_register(vm, name, arity, wrapped, w);
        }
    }
    return nyx_register(vm, name, arity, fn, ud);
}

/* ---------- файлові функції ядра nyxvm у пісочниці ---------- */

static FILE *sb_fopen(const char *p, const char *mode)
{
#ifdef _WIN32
    wchar_t *w = nxh_wide(p), *m = nxh_wide(mode);
    FILE *f = _wfopen(w, m);
    free(w);
    free(m);
    return f;
#else
    return fopen(p, mode);
#endif
}

/* nx_is_regular_file + nx_read_all з builtins.c */
static int read_all(const char *p, unsigned char **data, size_t *len)
{
    FILE *f = sb_fopen(p, "rb");
    if (!f) return 0;
    size_t cap = 4096, n = 0;
    unsigned char *buf = malloc(cap);
    for (;;) {
        if (n == cap) { cap *= 2; buf = realloc(buf, cap); }
        size_t r = fread(buf + n, 1, cap - n, f);
        n += r;
        if (r == 0) break;
    }
    int err = ferror(f) != 0;
    fclose(f);
    if (err) { free(buf); return 0; }
    *data = buf;
    *len = n;
    return 1;
}

/* File.ReadAllText: BOM UTF-8 / UTF-16 LE/BE, інакше UTF-8 (nx_decode_text) */
static NyxVal decode_text(NyxVM *vm, const unsigned char *u, size_t n)
{
    if (n >= 3 && u[0] == 0xEF && u[1] == 0xBB && u[2] == 0xBF) return nyx_string_n(vm, (const char *)u + 3, n - 3);
    if (n >= 2 && ((u[0] == 0xFF && u[1] == 0xFE) || (u[0] == 0xFE && u[1] == 0xFF))) {
        int le = u[0] == 0xFF;
        size_t k = (n - 2) / 2;
        uint16_t *s = malloc((k ? k : 1) * sizeof(uint16_t));
        for (size_t i = 0; i < k; i++) {
            unsigned a = u[2 + 2 * i], b = u[3 + 2 * i];
            s[i] = (uint16_t)(le ? (a | (b << 8)) : ((a << 8) | b));
        }
        NyxVal v = nyx_string_utf16(vm, s, k);
        free(s);
        return v;
    }
    return nyx_string_n(vm, (const char *)u, n);
}

static int regular_file(const char *p)
{
    FILE *f = sb_fopen(p, "rb");
    if (!f) return 0;
    fgetc(f);
    int ok = !ferror(f);
    fclose(f);
    return ok;
}

NXH_FN(sb_readFile)
{
    (void)ud;
    NXH_NEED(1);
    char *p = nxh_str(vm, argv[0]);
    if (nxh_sandbox_path(vm, p)) { free(p); return NYX_ERR_RUNTIME; }
    unsigned char *d;
    size_t n;
    if (!regular_file(p) || !read_all(p, &d, &n)) { int r = nxh_raisef(vm, "Could not find file '%s'.", p); free(p); return r; }
    *ret = decode_text(vm, d, n);
    free(d);
    free(p);
    return NYX_OK;
}

NXH_FN(sb_readLines)
{
    (void)ud;
    NXH_NEED(1);
    char *p = nxh_str(vm, argv[0]);
    if (nxh_sandbox_path(vm, p)) { free(p); return NYX_ERR_RUNTIME; }
    unsigned char *d;
    size_t n;
    if (!regular_file(p) || !read_all(p, &d, &n)) { int r = nxh_raisef(vm, "Could not find file '%s'.", p); free(p); return r; }
    free(p);
    NyxVal s = decode_text(vm, d, n);
    free(d);
    int pin = nyx_pin(vm, s);
    size_t len;
    const uint16_t *c = nyx_string_chars(s, &len);
    uint16_t *copy = malloc((len ? len : 1) * sizeof(uint16_t));
    memcpy(copy, c, len * sizeof(uint16_t));
    nyx_unpin(vm, pin);
    NyxVal a = nyx_array_new(vm);
    int apin = nyx_pin(vm, a);
    size_t i = 0, st = 0;
    while (i < len) {
        if (copy[i] == '\n' || copy[i] == '\r') {
            nyx_array_push(vm, a, nyx_string_utf16(vm, copy + st, i - st));
            if (copy[i] == '\r' && i + 1 < len && copy[i + 1] == '\n') i++;
            st = i + 1;
        }
        i++;
    }
    if (st < len) nyx_array_push(vm, a, nyx_string_utf16(vm, copy + st, len - st));
    free(copy);
    nyx_unpin(vm, apin);
    *ret = a;
    return NYX_OK;
}

static int write_text(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, const char *mode)
{
    NXH_NEED(2);
    char *p = nxh_str(vm, argv[0]);
    if (nxh_sandbox_path(vm, p)) { free(p); return NYX_ERR_RUNTIME; }
    char *u = nxh_str(vm, argv[1]);
    FILE *f = sb_fopen(p, mode);
    if (!f) { int r = nxh_raisef(vm, "Could not find a part of the path '%s'.", p); free(p); free(u); return r; }
    fwrite(u, 1, strlen(u), f);
    fclose(f);
    free(p);
    free(u);
    *ret = nyx_bool(1);
    return NYX_OK;
}
NXH_FN(sb_writeFile) { (void)ud; return write_text(vm, argc, argv, ret, "wb"); }
NXH_FN(sb_appendFile) { (void)ud; return write_text(vm, argc, argv, ret, "ab"); }

NXH_FN(sb_fileExists)
{
    (void)ud;
    NXH_NEED(1);
    char *p = nxh_str(vm, argv[0]);
    if (nxh_sandbox_path(vm, p)) { free(p); return NYX_ERR_RUNTIME; }
    *ret = nyx_bool(regular_file(p));
    free(p);
    return NYX_OK;
}

NXH_FN(sb_deleteFile)
{
    (void)ud;
    NXH_NEED(1);
    char *p = nxh_str(vm, argv[0]);
    if (nxh_sandbox_path(vm, p)) { free(p); return NYX_ERR_RUNTIME; }
    if (!regular_file(p)) { free(p); *ret = nyx_bool(0); return NYX_OK; }
#ifdef _WIN32
    wchar_t *w = nxh_wide(p);
    _wremove(w);
    free(w);
#else
    remove(p);
#endif
    free(p);
    *ret = nyx_bool(1);
    return NYX_OK;
}

void nxh_register_sandbox(NyxVM *vm)
{
    if (!nxh_sandbox_on()) return;
    nyx_register(vm, "readFile", -1, sb_readFile, NULL);
    nyx_register(vm, "readLines", -1, sb_readLines, NULL);
    nyx_register(vm, "writeFile", -1, sb_writeFile, NULL);
    nyx_register(vm, "appendFile", -1, sb_appendFile, NULL);
    nyx_register(vm, "fileExists", -1, sb_fileExists, NULL);
    nyx_register(vm, "deleteFile", -1, sb_deleteFile, NULL);
}
