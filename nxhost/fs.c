/* nxhost/fs.c - файли й теки: makeDir, dirExists, deleteDir, listDir,
 * movePath, copyFile, fileModified (VirtualMachine.cs, блок File I/O).
 * readFile/writeFile/appendFile/readLines/fileExists/deleteFile - уже в
 * ядрі nyxvm (через stdio). Тексти помилок - як у .NET. */
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/types.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#include <fcntl.h>
#endif

static int not_found_part(NyxVM *vm, const char *p)
{
    char *f = nxh_full_path(p);
    int rc = nxh_raisef(vm, "Could not find a part of the path '%s'.", f);
    free(f);
    return rc;
}

static int empty_path(NyxVM *vm)
{
    return nyx_raise(vm, "The value cannot be an empty string. (Parameter 'path')");
}

/* ---------- що є за шляхом ---------- */
enum { P_NONE, P_FILE, P_DIR };

#ifdef _WIN32
static int path_kind(const char *p)
{
    if (!*p) return P_NONE;
    wchar_t *w = nxh_wide(p);
    DWORD a = GetFileAttributesW(w);
    free(w);
    if (a == INVALID_FILE_ATTRIBUTES) return P_NONE;
    return (a & FILE_ATTRIBUTE_DIRECTORY) ? P_DIR : P_FILE;
}
#else
static int path_kind(const char *p)
{
    struct stat st;
    if (!*p || stat(p, &st) != 0) return P_NONE;
    return S_ISDIR(st.st_mode) ? P_DIR : P_FILE;
}
#endif

/* ---------- makeDir (mkdir -p) ---------- */
#ifdef _WIN32
static int mkdir_one(const char *p)
{
    wchar_t *w = nxh_wide(p);
    BOOL ok = CreateDirectoryW(w, NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
    free(w);
    return ok;
}
#define IS_SEP(c) ((c) == '/' || (c) == '\\')
#else
static int mkdir_one(const char *p) { return mkdir(p, 0777) == 0 || errno == EEXIST; }
#define IS_SEP(c) ((c) == '/')
#endif

NXH_FN(n_makeDir)
{
    (void)ud;
    NXH_NEED(1);
    char *p = nxh_str(vm, argv[0]);
    if (!*p) { free(p); return empty_path(vm); }
    int k = path_kind(p);
    if (k == P_FILE) {
        char *f = nxh_full_path(p);
        int rc = nxh_raisef(vm, "The file '%s' already exists.", f);
        free(f);
        free(p);
        return rc;
    }
    if (k == P_NONE) {
        char *f = nxh_full_path(p);
        size_t n = strlen(f);
        for (size_t i = 1; i <= n; i++) {
            if (i == n || IS_SEP(f[i])) {
                char c = f[i];
                f[i] = 0;
#ifdef _WIN32
                int root = (i == 2 && f[1] == ':');
#else
                int root = 0;
#endif
                if (!root && path_kind(f) != P_DIR) {
                    if (path_kind(f) == P_FILE || !mkdir_one(f)) {
                        f[i] = c;
                        int rc = not_found_part(vm, p);
                        free(f);
                        free(p);
                        return rc;
                    }
                }
                f[i] = c;
            }
        }
        free(f);
    }
    free(p);
    *ret = nyx_bool(1);
    return NYX_OK;
}

NXH_FN(n_dirExists)
{
    (void)ud;
    NXH_NEED(1);
    char *p = nxh_str(vm, argv[0]);
    *ret = nyx_bool(path_kind(p) == P_DIR);
    free(p);
    return NYX_OK;
}

/* ---------- deleteDir (рекурсивно) ---------- */
#ifdef _WIN32
static int rm_tree(const wchar_t *w)
{
    size_t n = wcslen(w);
    wchar_t *pat = malloc((n + 3) * sizeof(wchar_t));
    memcpy(pat, w, n * sizeof(wchar_t));
    wcscpy(pat + n, L"\\*");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    free(pat);
    int ok = 1;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            size_t m = wcslen(fd.cFileName);
            wchar_t *c = malloc((n + m + 2) * sizeof(wchar_t));
            memcpy(c, w, n * sizeof(wchar_t));
            c[n] = L'\\';
            memcpy(c + n + 1, fd.cFileName, (m + 1) * sizeof(wchar_t));
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                if (!rm_tree(c)) ok = 0;
            } else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!RemoveDirectoryW(c)) ok = 0;
            } else {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_READONLY)
                    SetFileAttributesW(c, fd.dwFileAttributes & ~(DWORD)FILE_ATTRIBUTE_READONLY);
                if (!DeleteFileW(c)) ok = 0;
            }
            free(c);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!RemoveDirectoryW(w)) ok = 0;
    return ok;
}

static int rm_tree_utf8(const char *p)
{
    wchar_t *w = nxh_wide(p);
    int ok = rm_tree(w);
    free(w);
    return ok;
}
#else
static int rm_tree_utf8(const char *p)
{
    DIR *d = opendir(p);
    int ok = 1;
    if (d) {
        struct dirent *e;
        size_t n = strlen(p);
        while ((e = readdir(d))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            size_t m = strlen(e->d_name);
            char *c = malloc(n + m + 2);
            memcpy(c, p, n);
            c[n] = '/';
            memcpy(c + n + 1, e->d_name, m + 1);
            struct stat st;
            if (lstat(c, &st) == 0 && S_ISDIR(st.st_mode)) {
                if (!rm_tree_utf8(c)) ok = 0;
            } else if (unlink(c) != 0) ok = 0;
            free(c);
        }
        closedir(d);
    }
    if (rmdir(p) != 0) ok = 0;
    return ok;
}
#endif

NXH_FN(n_deleteDir)
{
    (void)ud;
    NXH_NEED(1);
    char *p = nxh_str(vm, argv[0]);
    if (path_kind(p) != P_DIR) { free(p); *ret = nyx_bool(0); return NYX_OK; }
    if (!rm_tree_utf8(p)) {
        char *f = nxh_full_path(p);
        int rc = nxh_raisef(vm, "Access to the path '%s' is denied.", f);
        free(f);
        free(p);
        return rc;
    }
    free(p);
    *ret = nyx_bool(1);
    return NYX_OK;
}

/* ---------- listDir: імена в порядку, який дає ОС (як .NET) ---------- */
NXH_FN(n_listDir)
{
    (void)ud;
    NXH_NEED(1);
    char *p = nxh_str(vm, argv[0]);
    if (!*p) { free(p); return empty_path(vm); }
    if (path_kind(p) != P_DIR) { int rc = not_found_part(vm, p); free(p); return rc; }
    NyxVal arr = nyx_array_new(vm);
#ifdef _WIN32
    size_t n = strlen(p);
    char *pat = malloc(n + 3);
    memcpy(pat, p, n);
    strcpy(pat + n, (n && (p[n - 1] == '/' || p[n - 1] == '\\')) ? "*" : "\\*");
    wchar_t *w = nxh_wide(pat);
    free(pat);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(w, &fd);
    free(w);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            char *u = nxh_utf8(fd.cFileName);
            nyx_array_push(vm, arr, nyx_string(vm, u));
            free(u);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
#else
    DIR *d = opendir(p);
    if (!d) {
        char *f = nxh_full_path(p);
        int rc = nxh_raisef(vm, "Access to the path '%s' is denied.", f);
        free(f);
        free(p);
        return rc;
    }
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        nyx_array_push(vm, arr, nyx_string(vm, e->d_name));
    }
    closedir(d);
#endif
    free(p);
    *ret = arr;
    return NYX_OK;
}

/* ---------- movePath / copyFile ---------- */
NXH_FN(n_movePath)
{
    (void)ud;
    NXH_NEED(2);
    char *from = nxh_str(vm, argv[0]), *to = nxh_str(vm, argv[1]);
    int rc = NYX_OK;
    if (path_kind(to) != P_NONE) rc = nxh_raisef(vm, "movePath: '%s' вже існує", to);
    else if (path_kind(from) == P_NONE) rc = nxh_raisef(vm, "movePath: '%s' не існує", from);
    else {
#ifdef _WIN32
        wchar_t *wf = nxh_wide(from), *wt = nxh_wide(to);
        BOOL ok = MoveFileExW(wf, wt, MOVEFILE_COPY_ALLOWED);
        free(wf);
        free(wt);
        if (!ok) rc = nyx_raise(vm, nxh_os_error());
#else
        if (rename(from, to) != 0) {
            if (errno == ENOENT) rc = not_found_part(vm, to);
            else rc = nyx_raise(vm, nxh_os_error());
        }
#endif
    }
    free(from);
    free(to);
    if (rc == NYX_OK) *ret = nyx_bool(1);
    return rc;
}

NXH_FN(n_copyFile)
{
    (void)ud;
    NXH_NEED(2);
    char *from = nxh_str(vm, argv[0]), *to = nxh_str(vm, argv[1]);
    int rc = NYX_OK;
    if (!*from || !*to) {
        rc = nyx_raise(vm, !*from ? "The value cannot be an empty string. (Parameter 'sourceFileName')"
                                  : "The value cannot be an empty string. (Parameter 'destFileName')");
    } else if (path_kind(from) != P_FILE) {
        char *f = nxh_full_path(from);
        rc = nxh_raisef(vm, "Could not find file '%s'.", f);
        free(f);
    } else if (path_kind(to) == P_DIR) {
        char *f = nxh_full_path(to);
        rc = nxh_raisef(vm, "The target file '%s' is a directory, not a file.", f);
        free(f);
    } else if (path_kind(to) == P_FILE) {
        char *f = nxh_full_path(to);
        rc = nxh_raisef(vm, "The file '%s' already exists.", f);
        free(f);
    } else {
#ifdef _WIN32
        wchar_t *wf = nxh_wide(from), *wt = nxh_wide(to);
        BOOL ok = CopyFileW(wf, wt, TRUE);
        free(wf);
        free(wt);
        if (!ok) rc = nyx_raise(vm, nxh_os_error());
#else
        int in = open(from, O_RDONLY);
        struct stat st;
        int out = -1;
        if (in >= 0 && fstat(in, &st) == 0)
            out = open(to, O_WRONLY | O_CREAT | O_EXCL, st.st_mode & 0777);
        if (in < 0 || out < 0) {
            if (errno == ENOENT) rc = not_found_part(vm, to);
            else rc = nyx_raise(vm, nxh_os_error());
        } else {
            char buf[65536];
            ssize_t n;
            while ((n = read(in, buf, sizeof buf)) > 0) {
                ssize_t w = 0;
                while (w < n) {
                    ssize_t k = write(out, buf + w, (size_t)(n - w));
                    if (k <= 0) { n = -1; break; }
                    w += k;
                }
                if (n < 0) break;
            }
            if (n < 0) rc = nyx_raise(vm, nxh_os_error());
        }
        if (in >= 0) close(in);
        if (out >= 0) close(out);
#endif
    }
    free(from);
    free(to);
    if (rc == NYX_OK) *ret = nyx_bool(1);
    return rc;
}

/* ---------- fileModified: мс від 1970 (UTC), -1 - файла нема ---------- */
NXH_FN(n_fileModified)
{
    (void)ud;
    NXH_NEED(1);
    char *p = nxh_str(vm, argv[0]);
    double ms = -1;
    if (path_kind(p) == P_FILE) {
#ifdef _WIN32
        WIN32_FILE_ATTRIBUTE_DATA fa;
        wchar_t *w = nxh_wide(p);
        if (GetFileAttributesExW(w, GetFileExInfoStandard, &fa)) {
            unsigned long long t = ((unsigned long long)fa.ftLastWriteTime.dwHighDateTime << 32) | fa.ftLastWriteTime.dwLowDateTime;
            /* 100 нс від 1601 -> мс від 1970 */
            ms = (double)(long long)((t - 116444736000000000ULL) / 10000ULL);
        }
        free(w);
#else
        struct stat st;
        if (stat(p, &st) == 0) {
#if defined(__APPLE__) && defined(_POSIX_C_SOURCE) && !defined(_DARWIN_C_SOURCE)
            /* macOS у режимі POSIX (host.h): st_mtime + st_mtimensec */
            long long sec = (long long)st.st_mtime;
            long long nsec = (long long)st.st_mtimensec;
#elif defined(__APPLE__)
            long long sec = (long long)st.st_mtimespec.tv_sec;
            long long nsec = (long long)st.st_mtimespec.tv_nsec;
#else
            long long sec = (long long)st.st_mtim.tv_sec;
            long long nsec = (long long)st.st_mtim.tv_nsec;
#endif
            long long msec = sec * 1000 + nsec / 1000000;
            ms = (double)msec;
        }
#endif
    }
    free(p);
    *ret = nyx_number(ms);
    return NYX_OK;
}

/* ---------- двійкові файли (Етап 3, крок 3.8): readFileBytes, writeFileBytes, appendFileBytes ----------
 * Байти - масив чисел 0..255. Тексти помилок - свої, однакові з C# і nxhost-nx/fs.nx. */
#define BIN_MAX (256LL * 1024 * 1024)

static FILE *bin_fopen(const char *p, const char *mode)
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

NXH_FN(n_readFileBytes)
{
    (void)ud;
    char *p = argc > 0 ? nxh_str(vm, argv[0]) : strdup("");
    if (!*p || path_kind(p) != P_FILE) {
        int rc = nxh_raisef(vm, "readFileBytes: файл не знайдено ('%s')", p);
        free(p);
        return rc;
    }
    FILE *f = bin_fopen(p, "rb");
    if (!f) {
        int rc = nxh_raisef(vm, "readFileBytes: не вдалося прочитати ('%s')", p);
        free(p);
        return rc;
    }
    /* спершу сирі байти (не більше 256 МБ), масив - лише в кінці: /dev/zero не роздуває пам'ять до 2 ГБ */
    size_t cap = 65536, n = 0;
    unsigned char *buf = malloc(cap);
    int rc = NYX_OK;
    for (;;) {
        if (n == cap) {
            if (cap >= (size_t)BIN_MAX + 1) { rc = nyx_raise(vm, "readFileBytes: файл більший за 256 МБ"); break; }
            cap *= 2;
            if (cap > (size_t)BIN_MAX + 1) cap = (size_t)BIN_MAX + 1;
            buf = realloc(buf, cap);
        }
        size_t r = fread(buf + n, 1, cap - n, f);
        if (r == 0) {
            if (ferror(f)) rc = nxh_raisef(vm, "readFileBytes: не вдалося прочитати ('%s')", p);
            break;
        }
        n += r;
        if (n > (size_t)BIN_MAX) { rc = nyx_raise(vm, "readFileBytes: файл більший за 256 МБ"); break; }
    }
    fclose(f);
    free(p);
    if (rc != NYX_OK) { free(buf); return rc; }
    NyxVal a = nyx_array_new(vm);
    for (size_t i = 0; i < n; i++) nyx_array_push(vm, a, nyx_number(buf[i]));
    free(buf);
    *ret = a;
    return NYX_OK;
}

static int write_bytes(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, const char *fn, const char *mode)
{
    char *p = argc > 0 ? nxh_str(vm, argv[0]) : strdup("");
    int n = argc > 1 ? nyx_array_len(argv[1]) : -1;
    if (n < 0) {
        free(p);
        return nxh_raisef(vm, "%s: другий аргумент - масив байтів (0..255)", fn);
    }
    unsigned char *b = malloc(n > 0 ? (size_t)n : 1);
    for (int i = 0; i < n; i++) {
        NyxVal v = nyx_array_get(argv[1], i);
        double d = nyx_is_number(v) ? nyx_to_number(v) : -1;
        if (!(d >= 0 && d <= 255 && d == (double)(int)d)) {
            free(b);
            free(p);
            return nxh_raisef(vm, "%s: елемент [%d] має бути цілим числом 0..255", fn, i);
        }
        b[i] = (unsigned char)d;
    }
    FILE *f = NULL;
    if (*p && path_kind(p) != P_DIR) f = bin_fopen(p, mode);
    int rc = NYX_OK;
    if (!f || (n > 0 && fwrite(b, 1, (size_t)n, f) != (size_t)n)) rc = nxh_raisef(vm, "%s: не вдалося записати ('%s')", fn, p);
    if (f && fclose(f) != 0 && rc == NYX_OK) rc = nxh_raisef(vm, "%s: не вдалося записати ('%s')", fn, p);
    free(b);
    free(p);
    if (rc != NYX_OK) return rc;
    *ret = nyx_bool(1);
    return NYX_OK;
}
NXH_FN(n_writeFileBytes) { (void)ud; return write_bytes(vm, argc, argv, ret, "writeFileBytes", "wb"); }
NXH_FN(n_appendFileBytes) { (void)ud; return write_bytes(vm, argc, argv, ret, "appendFileBytes", "ab"); }

void nxh_register_fs(NyxVM *vm)
{
    nyx_register(vm, "makeDir", -1, n_makeDir, NULL);
    nyx_register(vm, "dirExists", -1, n_dirExists, NULL);
    nyx_register(vm, "deleteDir", -1, n_deleteDir, NULL);
    nyx_register(vm, "listDir", -1, n_listDir, NULL);
    nyx_register(vm, "movePath", -1, n_movePath, NULL);
    nyx_register(vm, "copyFile", -1, n_copyFile, NULL);
    nyx_register(vm, "fileModified", -1, n_fileModified, NULL);
    nyx_register(vm, "readFileBytes", -1, n_readFileBytes, NULL);
    nyx_register(vm, "writeFileBytes", -1, n_writeFileBytes, NULL);
    nyx_register(vm, "appendFileBytes", -1, n_appendFileBytes, NULL);
}
