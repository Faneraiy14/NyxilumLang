/* nxhost/db_zip_io.c - файли як FileStream у .NET (для db.c і zip.c). */
#include "host.h"
#include "db_zip_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#endif

#ifdef _WIN32
#define IS_SEP(c) ((c) == '/' || (c) == '\\')
#define SEP_CHAR '\\'
#else
#define IS_SEP(c) ((c) == '/')
#define SEP_CHAR '/'
#endif

static char *dupstr(const char *s)
{
    size_t n = strlen(s);
    char *r = malloc(n + 1);
    if (r) memcpy(r, s, n + 1);
    return r;
}

static char *fmt_path(const char *fmt, const char *path)
{
    char *full = nxh_full_path(path);
    size_t n = strlen(fmt) + strlen(full) + 1;
    char *r = malloc(n);
    snprintf(r, n, fmt, full);
    free(full);
    return r;
}

/* ---------- тексти помилок (.NET: Interop.GetExceptionForIoErrno /
 * Win32Marshal.GetExceptionForWin32Error) ---------- */
#ifdef _WIN32
char *nxh_io_error_code(const char *path, int code, int dir_error)
{
    switch ((DWORD)code) {
    case ERROR_FILE_NOT_FOUND:
        return fmt_path(dir_error ? "Could not find a part of the path '%s'." : "Could not find file '%s'.", path);
    case ERROR_PATH_NOT_FOUND:
        return fmt_path("Could not find a part of the path '%s'.", path);
    case ERROR_ACCESS_DENIED:
        return fmt_path("Access to the path '%s' is denied.", path);
    case ERROR_ALREADY_EXISTS:
    case ERROR_FILE_EXISTS:
        return fmt_path("The file '%s' already exists.", path);
    case ERROR_FILENAME_EXCED_RANGE:
        return fmt_path("The path '%s' is too long, or a component of the specified path is too long.", path);
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION:
        return fmt_path("The process cannot access the file '%s' because it is being used by another process.", path);
    default: {
        wchar_t wbuf[512];
        DWORD n = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, (DWORD)code, 0,
                                 wbuf, 511, NULL);
        while (n > 0 && (wbuf[n - 1] == L'\r' || wbuf[n - 1] == L'\n' || wbuf[n - 1] == L' ')) n--;
        wbuf[n] = 0;
        char *m = nxh_utf8(wbuf);
        char *full = nxh_full_path(path);
        size_t len = strlen(m) + strlen(full) + 8;
        char *r = malloc(len);
        snprintf(r, len, "%s : '%s'", m, full);
        free(m);
        free(full);
        return r;
    }
    }
}

char *nxh_io_error(const char *path, int dir_error)
{
    return nxh_io_error_code(path, (int)GetLastError(), dir_error);
}
#else
char *nxh_io_error_code(const char *path, int code, int dir_error)
{
    switch (code) {
    case ENOENT:
        return fmt_path(dir_error ? "Could not find a part of the path '%s'." : "Could not find file '%s'.", path);
    case ENOTDIR:
        return fmt_path("Could not find a part of the path '%s'.", path);
    case EACCES:
    case EBADF:
    case EPERM:
    case EISDIR:
        return fmt_path("Access to the path '%s' is denied.", path);
    case ENAMETOOLONG:
        return fmt_path("The path '%s' is too long, or a component of the specified path is too long.", path);
    case EWOULDBLOCK:
        return fmt_path("The process cannot access the file '%s' because it is being used by another process.", path);
    case EEXIST:
        return fmt_path("The file '%s' already exists.", path);
    default: {
        const char *m = strerror(code);
        char *full = nxh_full_path(path);
        size_t len = strlen(m) + strlen(full) + 8;
        char *r = malloc(len);
        snprintf(r, len, "%s : '%s'", m, full);
        free(full);
        return r;
    }
    }
}

char *nxh_io_error(const char *path, int dir_error)
{
    return nxh_io_error_code(path, errno, dir_error);
}
#endif

/* ---------- файл ---------- */
struct NxhFile {
#ifdef _WIN32
    HANDLE h;
#else
    int fd;
#endif
    char *path;
};

const char *nxh_fpath(const NxhFile *f) { return f->path; }

#ifdef _WIN32
NxhFile *nxh_fopen(const char *path, int access, int mode, int share, unsigned unix_mode, char **err)
{
    (void)unix_mode;
    *err = NULL;
    if (!*path) { *err = dupstr("The value cannot be an empty string. (Parameter 'path')"); return NULL; }
    DWORD acc = ((access & NXH_FA_READ) ? GENERIC_READ : 0) | ((access & NXH_FA_WRITE) ? GENERIC_WRITE : 0);
    DWORD sh = share == NXH_FS_NONE ? 0 : share == NXH_FS_READ ? FILE_SHARE_READ : (FILE_SHARE_READ | FILE_SHARE_WRITE);
    DWORD disp = mode == NXH_FM_OPEN ? OPEN_EXISTING : mode == NXH_FM_OPEN_OR_CREATE ? OPEN_ALWAYS
               : mode == NXH_FM_CREATE ? CREATE_ALWAYS : CREATE_NEW;
    wchar_t *w = nxh_wide(path);
    HANDLE h = CreateFileW(w, acc, sh, NULL, disp, FILE_ATTRIBUTE_NORMAL, NULL);
    free(w);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        /* .NET: «нема файлу» при створенні - вина теки */
        *err = nxh_io_error_code(path, (int)e, mode != NXH_FM_OPEN);
        return NULL;
    }
    NxhFile *f = malloc(sizeof *f);
    f->h = h;
    f->path = nxh_full_path(path);
    return f;
}

long nxh_fread(NxhFile *f, void *buf, size_t n)
{
    size_t got = 0;
    while (got < n) {
        DWORD k = 0, want = (DWORD)((n - got) > 0x40000000u ? 0x40000000u : (n - got));
        if (!ReadFile(f->h, (char *)buf + got, want, &k, NULL)) return got ? (long)got : -1;
        if (k == 0) break;
        got += k;
    }
    return (long)got;
}

int nxh_fwrite(NxhFile *f, const void *buf, size_t n, char **err)
{
    size_t put = 0;
    while (put < n) {
        DWORD k = 0, want = (DWORD)((n - put) > 0x40000000u ? 0x40000000u : (n - put));
        if (!WriteFile(f->h, (const char *)buf + put, want, &k, NULL) || k == 0) {
            if (err) *err = nxh_io_error(f->path, 0);
            return -1;
        }
        put += k;
    }
    return 0;
}

int64_t nxh_fsize(NxhFile *f)
{
    LARGE_INTEGER s;
    return GetFileSizeEx(f->h, &s) ? (int64_t)s.QuadPart : -1;
}

int nxh_fseek(NxhFile *f, int64_t pos)
{
    LARGE_INTEGER p;
    p.QuadPart = pos;
    return SetFilePointerEx(f->h, p, NULL, FILE_BEGIN) ? 0 : -1;
}

int nxh_ftruncate(NxhFile *f, int64_t len)
{
    LARGE_INTEGER cur, z, p;
    z.QuadPart = 0;
    if (!SetFilePointerEx(f->h, z, &cur, FILE_CURRENT)) return -1;
    p.QuadPart = len;
    if (!SetFilePointerEx(f->h, p, NULL, FILE_BEGIN) || !SetEndOfFile(f->h)) return -1;
    if (cur.QuadPart > len) cur.QuadPart = len;
    SetFilePointerEx(f->h, cur, NULL, FILE_BEGIN);
    return 0;
}

int nxh_fsync(NxhFile *f) { return FlushFileBuffers(f->h) ? 0 : -1; }

void nxh_fclose(NxhFile *f)
{
    if (!f) return;
    CloseHandle(f->h);
    free(f->path);
    free(f);
}

int nxh_fstat(NxhFile *f, unsigned *mode, int64_t *mtime)
{
    FILETIME ft;
    *mode = 0;
    if (!GetFileTime(f->h, NULL, NULL, &ft)) return -1;
    uint64_t t = ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
    *mtime = (int64_t)(t / 10000000u) - 11644473600LL;
    return 0;
}
#else
NxhFile *nxh_fopen(const char *path, int access, int mode, int share, unsigned unix_mode, char **err)
{
    *err = NULL;
    if (!*path) { *err = dupstr("The value cannot be an empty string. (Parameter 'path')"); return NULL; }
    int fl = O_CLOEXEC | (access == NXH_FA_RW ? O_RDWR : access == NXH_FA_WRITE ? O_WRONLY : O_RDONLY);
    if (mode == NXH_FM_OPEN_OR_CREATE || mode == NXH_FM_CREATE) fl |= O_CREAT;
    if (mode == NXH_FM_CREATE_NEW) fl |= O_CREAT | O_EXCL;
    int fd = open(path, fl, unix_mode ? (mode_t)unix_mode : (mode_t)0666);
    if (fd < 0) {
        int e = errno;
        int dir_err = 0;
        if (e == ENOENT) {
            /* .NET: при створенні - вина теки; при відкритті - теки, якщо її нема */
            if (fl & O_CREAT) dir_err = 1;
            else {
                char *full = nxh_full_path(path);
                char *dir = nxh_dirname(full);
                dir_err = nxh_path_kind(dir) != 2;
                free(dir);
                free(full);
            }
        }
        *err = nxh_io_error_code(path, e, dir_err);
        return NULL;
    }
    struct stat st;
    if (fstat(fd, &st) == 0 && S_ISDIR(st.st_mode)) {
        close(fd);
        *err = nxh_io_error_code(path, EACCES, 0);
        return NULL;
    }
    /* блокування, як емулює .NET на Unix */
    int op = share == NXH_FS_NONE ? LOCK_EX : LOCK_SH;
    if (op == LOCK_EX || !(access & NXH_FA_WRITE)) {
        if (flock(fd, op | LOCK_NB) != 0 && errno == EWOULDBLOCK) {
            close(fd);
            *err = nxh_io_error_code(path, EWOULDBLOCK, 0);
            return NULL;
        }
    }
    if (mode == NXH_FM_CREATE && ftruncate(fd, 0) != 0) {
        int e = errno;
        close(fd);
        *err = nxh_io_error_code(path, e, 0);
        return NULL;
    }
    NxhFile *f = malloc(sizeof *f);
    f->fd = fd;
    f->path = nxh_full_path(path);
    return f;
}

long nxh_fread(NxhFile *f, void *buf, size_t n)
{
    size_t got = 0;
    while (got < n) {
        ssize_t k = read(f->fd, (char *)buf + got, n - got);
        if (k < 0) {
            if (errno == EINTR) continue;
            return got ? (long)got : -1;
        }
        if (k == 0) break;
        got += (size_t)k;
    }
    return (long)got;
}

int nxh_fwrite(NxhFile *f, const void *buf, size_t n, char **err)
{
    size_t put = 0;
    while (put < n) {
        ssize_t k = write(f->fd, (const char *)buf + put, n - put);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) {
            if (err) *err = nxh_io_error_code(f->path, k < 0 ? errno : ENOSPC, 0);
            return -1;
        }
        put += (size_t)k;
    }
    return 0;
}

int64_t nxh_fsize(NxhFile *f)
{
    struct stat st;
    return fstat(f->fd, &st) == 0 ? (int64_t)st.st_size : -1;
}

int nxh_fseek(NxhFile *f, int64_t pos) { return lseek(f->fd, (off_t)pos, SEEK_SET) < 0 ? -1 : 0; }

int nxh_ftruncate(NxhFile *f, int64_t len) { return ftruncate(f->fd, (off_t)len); }

int nxh_fsync(NxhFile *f) { return fsync(f->fd); }

void nxh_fclose(NxhFile *f)
{
    if (!f) return;
    close(f->fd);
    free(f->path);
    free(f);
}

int nxh_fstat(NxhFile *f, unsigned *mode, int64_t *mtime)
{
    struct stat st;
    if (fstat(f->fd, &st) != 0) return -1;
    *mode = (unsigned)st.st_mode;
    *mtime = (int64_t)st.st_mtime;
    return 0;
}
#endif

/* ---------- шляхи ---------- */
#ifdef _WIN32
int nxh_path_kind(const char *p)
{
    if (!*p) return 0;
    wchar_t *w = nxh_wide(p);
    DWORD a = GetFileAttributesW(w);
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT)) {
        /* посилання - дивимось на ціль */
        HANDLE h = CreateFileW(w, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (h == INVALID_HANDLE_VALUE) a = INVALID_FILE_ATTRIBUTES;
        else {
            BY_HANDLE_FILE_INFORMATION bi;
            if (GetFileInformationByHandle(h, &bi)) a = bi.dwFileAttributes;
            CloseHandle(h);
        }
    }
    free(w);
    if (a == INVALID_FILE_ATTRIBUTES) return 0;
    return (a & FILE_ATTRIBUTE_DIRECTORY) ? 2 : 1;
}

static int mkdir_one(const char *p, int *code)
{
    wchar_t *w = nxh_wide(p);
    BOOL ok = CreateDirectoryW(w, NULL);
    DWORD e = ok ? 0 : GetLastError();
    free(w);
    if (!ok && e == ERROR_ALREADY_EXISTS) ok = TRUE;
    *code = (int)e;
    return ok;
}
#else
int nxh_path_kind(const char *p)
{
    struct stat st;
    if (!*p || stat(p, &st) != 0) return 0;
    return S_ISDIR(st.st_mode) ? 2 : 1;
}

static int mkdir_one(const char *p, int *code)
{
    if (mkdir(p, 0777) == 0) return 1;
    *code = errno;
    return errno == EEXIST;
}
#endif

char *nxh_mkdirs(const char *p)
{
    if (!*p) return dupstr("The value cannot be an empty string. (Parameter 'path')");
    int k = nxh_path_kind(p);
    if (k == 2) return NULL;
    if (k == 1) return fmt_path("The file '%s' already exists.", p);
    char *f = nxh_full_path(p);
    size_t n = strlen(f);
    char *err = NULL;
    for (size_t i = 1; i <= n && !err; i++) {
        if (i == n || IS_SEP(f[i])) {
            char c = f[i];
            f[i] = 0;
#ifdef _WIN32
            int root = (i == 2 && f[1] == ':') || (i < 2);
#else
            int root = 0;
#endif
            if (!root && nxh_path_kind(f) != 2) {
                int code = 0;
                if (nxh_path_kind(f) == 1 || !mkdir_one(f, &code) || nxh_path_kind(f) != 2) {
#ifdef _WIN32
                    int denied = code == ERROR_ACCESS_DENIED;
#else
                    int denied = code == EACCES || code == EPERM || code == EROFS;
#endif
                    err = denied ? nxh_io_error_code(f, code, 1) : fmt_path("Could not find a part of the path '%s'.", p);
                }
            }
            f[i] = c;
        }
    }
    free(f);
    return err;
}

int nxh_path_rooted(const char *p)
{
#ifdef _WIN32
    return IS_SEP(p[0]) || (p[0] && p[1] == ':');
#else
    return p[0] == '/';
#endif
}

char *nxh_path_combine(const char *a, const char *b)
{
    if (nxh_path_rooted(b) || !*a) return dupstr(b);
    if (!*b) return dupstr(a);
    size_t la = strlen(a), lb = strlen(b);
    char last = a[la - 1];
#ifdef _WIN32
    int need = !(IS_SEP(last) || last == ':');
#else
    int need = !IS_SEP(last);
#endif
    char *r = malloc(la + lb + 2);
    memcpy(r, a, la);
    size_t k = la;
    if (need) r[k++] = SEP_CHAR;
    memcpy(r + k, b, lb + 1);
    return r;
}

#ifdef _WIN32
char *nxh_move_replace(const char *from, const char *to)
{
    wchar_t *a = nxh_wide(from), *b = nxh_wide(to);
    BOOL ok = MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED);
    free(a);
    free(b);
    return ok ? NULL : nxh_io_error(from, 0);
}

char *nxh_delete_file(const char *p)
{
    wchar_t *w = nxh_wide(p);
    BOOL ok = DeleteFileW(w);
    DWORD e = ok ? 0 : GetLastError();
    free(w);
    if (ok || e == ERROR_FILE_NOT_FOUND) return NULL;
    return nxh_io_error_code(p, (int)e, 0);
}

void nxh_local_time(int64_t t, int out[6])
{
    time_t tt = (time_t)t;
    struct tm tm;
    if (localtime_s(&tm, &tt) != 0) memset(&tm, 0, sizeof tm);
    out[0] = tm.tm_year + 1900; out[1] = tm.tm_mon + 1; out[2] = tm.tm_mday;
    out[3] = tm.tm_hour; out[4] = tm.tm_min; out[5] = tm.tm_sec;
}

void nxh_set_mtime_local(const char *p, int year, int mon, int day, int hour, int min, int sec)
{
    struct tm tm;
    memset(&tm, 0, sizeof tm);
    tm.tm_year = year - 1900; tm.tm_mon = mon - 1; tm.tm_mday = day;
    tm.tm_hour = hour; tm.tm_min = min; tm.tm_sec = sec; tm.tm_isdst = -1;
    time_t t = mktime(&tm);
    if (t == (time_t)-1) return;
    uint64_t v = ((uint64_t)t + 11644473600ull) * 10000000ull;
    FILETIME ft;
    ft.dwLowDateTime = (DWORD)v;
    ft.dwHighDateTime = (DWORD)(v >> 32);
    wchar_t *w = nxh_wide(p);
    HANDLE h = CreateFileW(w, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    free(w);
    if (h == INVALID_HANDLE_VALUE) return;
    SetFileTime(h, NULL, NULL, &ft);
    CloseHandle(h);
}

struct NxhDir {
    HANDLE h;
    WIN32_FIND_DATAW fd;
    int first;
    char *dir;
    char *name;
};

NxhDir *nxh_dir_open(const char *path, char **err)
{
    *err = NULL;
    size_t n = strlen(path);
    char *pat = malloc(n + 3);
    memcpy(pat, path, n);
    size_t k = n;
    if (k > 0 && !IS_SEP(pat[k - 1])) pat[k++] = '\\';
    pat[k++] = '*';
    pat[k] = 0;
    wchar_t *w = nxh_wide(pat);
    free(pat);
    NxhDir *d = calloc(1, sizeof *d);
    d->h = FindFirstFileExW(w, FindExInfoBasic, &d->fd, FindExSearchNameMatch, NULL, 0);
    free(w);
    if (d->h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        free(d);
        if (e == ERROR_FILE_NOT_FOUND) e = ERROR_PATH_NOT_FOUND;
        if (e == ERROR_DIRECTORY) e = ERROR_PATH_NOT_FOUND;
        *err = nxh_io_error_code(path, (int)e, 1);
        return NULL;
    }
    d->first = 1;
    d->dir = dupstr(path);
    return d;
}

const char *nxh_dir_next(NxhDir *d, int *is_dir, int *is_link)
{
    for (;;) {
        if (!d->first && !FindNextFileW(d->h, &d->fd)) return NULL;
        d->first = 0;
        if (!wcscmp(d->fd.cFileName, L".") || !wcscmp(d->fd.cFileName, L"..")) continue;
        free(d->name);
        d->name = nxh_utf8(d->fd.cFileName);
        *is_link = (d->fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        *is_dir = (d->fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        return d->name;
    }
}

void nxh_dir_close(NxhDir *d)
{
    if (!d) return;
    FindClose(d->h);
    free(d->dir);
    free(d->name);
    free(d);
}
#else
char *nxh_move_replace(const char *from, const char *to)
{
    if (rename(from, to) == 0) return NULL;
    return nxh_io_error(errno == EXDEV ? to : from, 0);
}

char *nxh_delete_file(const char *p)
{
    if (unlink(p) == 0 || errno == ENOENT) return NULL;
    return nxh_io_error(p, 0);
}

void nxh_local_time(int64_t t, int out[6])
{
    time_t tt = (time_t)t;
    struct tm tm;
    if (!localtime_r(&tt, &tm)) memset(&tm, 0, sizeof tm);
    out[0] = tm.tm_year + 1900; out[1] = tm.tm_mon + 1; out[2] = tm.tm_mday;
    out[3] = tm.tm_hour; out[4] = tm.tm_min; out[5] = tm.tm_sec;
}

void nxh_set_mtime_local(const char *p, int year, int mon, int day, int hour, int min, int sec)
{
    struct tm tm;
    memset(&tm, 0, sizeof tm);
    tm.tm_year = year - 1900; tm.tm_mon = mon - 1; tm.tm_mday = day;
    tm.tm_hour = hour; tm.tm_min = min; tm.tm_sec = sec; tm.tm_isdst = -1;
    time_t t = mktime(&tm);
    if (t == (time_t)-1) return;
    struct timespec ts[2];
    ts[0].tv_sec = 0;
    ts[0].tv_nsec = UTIME_OMIT;
    ts[1].tv_sec = t;
    ts[1].tv_nsec = 0;
    utimensat(AT_FDCWD, p, ts, 0);
}

struct NxhDir {
    DIR *d;
    char *dir;
    char *buf;
    size_t cap;
};

NxhDir *nxh_dir_open(const char *path, char **err)
{
    *err = NULL;
    DIR *dd = opendir(path);
    if (!dd) {
        *err = nxh_io_error(path, 1);
        return NULL;
    }
    NxhDir *d = calloc(1, sizeof *d);
    d->d = dd;
    d->dir = dupstr(path);
    return d;
}

const char *nxh_dir_next(NxhDir *d, int *is_dir, int *is_link)
{
    struct dirent *e;
    while ((e = readdir(d->d)) != NULL) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char *full = nxh_path_combine(d->dir, e->d_name);
        struct stat st;
        *is_link = 0;
        *is_dir = 0;
        if (lstat(full, &st) == 0) {
            *is_link = S_ISLNK(st.st_mode);
            if (*is_link) *is_dir = stat(full, &st) == 0 && S_ISDIR(st.st_mode);
            else *is_dir = S_ISDIR(st.st_mode);
        }
        free(full);
        size_t n = strlen(e->d_name);
        if (n + 1 > d->cap) {
            d->cap = n + 64;
            d->buf = realloc(d->buf, d->cap);
        }
        memcpy(d->buf, e->d_name, n + 1);
        return d->buf;
    }
    return NULL;
}

void nxh_dir_close(NxhDir *d)
{
    if (!d) return;
    closedir(d->d);
    free(d->dir);
    free(d->buf);
    free(d);
}
#endif

/* ---------- рядки мови (C API: nyx_string_n, nyx_string_chars) ---------- */

/* довжина коректної послідовності UTF-8 з p (до n байтів); 0 - хибна, а
 * *bad - скільки байтів замінити одним U+FFFD (найдовший коректний префікс) */
static size_t utf8_seq(const unsigned char *p, size_t n, size_t *bad)
{
    unsigned c = p[0];
    size_t need;
    unsigned lo = 0x80, hi = 0xBF;
    *bad = 1;
    if (c < 0x80) return 1;
    if (c >= 0xC2 && c <= 0xDF) need = 1;
    else if (c >= 0xE0 && c <= 0xEF) { need = 2; if (c == 0xE0) lo = 0xA0; else if (c == 0xED) hi = 0x9F; }
    else if (c >= 0xF0 && c <= 0xF4) { need = 3; if (c == 0xF0) lo = 0x90; else if (c == 0xF4) hi = 0x8F; }
    else return 0;
    size_t i = 1;
    for (; i <= need; i++) {
        if (i >= n) { *bad = i; return 0; }
        unsigned b = p[i];
        unsigned l = i == 1 ? lo : 0x80, h = i == 1 ? hi : 0xBF;
        if (b < l || b > h) { *bad = i; return 0; }
    }
    return need + 1;
}

char *nxh_utf8_fix(const unsigned char *p, size_t n, size_t *out_len)
{
    char *o = malloc(n * 3 + 1);
    size_t k = 0, i = 0;
    while (i < n) {
        size_t bad, l = utf8_seq(p + i, n - i, &bad);
        if (l) { memcpy(o + k, p + i, l); k += l; i += l; }
        else { o[k++] = (char)0xEF; o[k++] = (char)0xBF; o[k++] = (char)0xBD; i += bad; }
    }
    o[k] = 0;
    *out_len = k;
    return o;
}

NyxVal nxh_bytes_to_string(NyxVM *vm, const unsigned char *p, size_t n)
{
    size_t m;
    char *f = nxh_utf8_fix(p, n, &m);
    NyxVal r = nyx_string_n(vm, f, m);
    free(f);
    return r;
}

/* UTF-16 -> UTF-8 (malloc, з нулем у кінці); поодинокий сурогат - U+FFFD,
 * як UTF8Encoding у .NET */
static char *utf16_to_utf8(const uint16_t *s, size_t n, size_t *out_len)
{
    char *o = malloc(n * 3 + 1);
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        uint32_t c = s[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < n && s[i + 1] >= 0xDC00 && s[i + 1] <= 0xDFFF) {
            c = 0x10000 + ((c - 0xD800) << 10) + (s[i + 1] - 0xDC00u);
            i++;
        } else if (c >= 0xD800 && c <= 0xDFFF) {
            c = 0xFFFD;
        }
        if (c < 0x80) o[k++] = (char)c;
        else if (c < 0x800) { o[k++] = (char)(0xC0 | (c >> 6)); o[k++] = (char)(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { o[k++] = (char)(0xE0 | (c >> 12)); o[k++] = (char)(0x80 | ((c >> 6) & 0x3F)); o[k++] = (char)(0x80 | (c & 0x3F)); }
        else { o[k++] = (char)(0xF0 | (c >> 18)); o[k++] = (char)(0x80 | ((c >> 12) & 0x3F)); o[k++] = (char)(0x80 | ((c >> 6) & 0x3F)); o[k++] = (char)(0x80 | (c & 0x3F)); }
    }
    o[k] = 0;
    *out_len = k;
    return o;
}

char *nxh_arg_bytes(NyxVM *vm, NyxVal v, size_t *len)
{
    size_t n;
    const uint16_t *c = nyx_string_chars(v, &n);
    if (c) return utf16_to_utf8(c, n, len);
    char *s = nxh_str(vm, v);
    *len = strlen(s);
    return s;
}

uint16_t *nxh_arg_utf16(NyxVM *vm, NyxVal v, size_t *len)
{
    const uint16_t *c = nyx_string_chars(v, len);
    if (!c) {   /* тимчасовий рядок забере збирач */
        char *u = nxh_str(vm, v);
        c = nyx_string_chars(nyx_string_n(vm, u, strlen(u)), len);
        free(u);
    }
    uint16_t *r = malloc((*len ? *len : 1) * sizeof(uint16_t));
    memcpy(r, c, *len * sizeof(uint16_t));
    return r;
}
