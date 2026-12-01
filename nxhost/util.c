/* nxhost/util.c - перетворення значень, шляхи, помилки ОС. */
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <errno.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <limits.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>   /* _NSGetExecutablePath */
#include <stdint.h>
#endif
#endif

char *nxh_str(NyxVM *vm, NyxVal v)
{
    const char *s = nyx_type(v) == NYX_T_NULL ? "" : nyx_to_string(vm, v);
    size_t n = strlen(s);
    char *r = malloc(n + 1);
    memcpy(r, s, n + 1);
    return r;
}

void nxh_flush(NyxVM *vm)
{
    fflush(stdout);
    nyx_flush(vm);
}

int nxh_raisef(NyxVM *vm, const char *fmt, ...)
{
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    return nyx_raise(vm, buf);
}

/* double.Parse(рядок, InvariantCulture): пробіли довкола, знак, крапка */
static int parse_double(const char *s, double *out)
{
    const char *p = s;
    while (*p == ' ' || (*p >= 9 && *p <= 13)) p++;
    if (!*p) return 0;
    char *end;
    double d = strtod(p, &end);
    if (end == p) return 0;
    /* strtod приймає "inf"/"nan"/шістнадцяткові - .NET ні */
    for (const char *q = p; q < end; q++)
        if (!((*q >= '0' && *q <= '9') || *q == '.' || *q == 'e' || *q == 'E' || *q == '+' || *q == '-')) return 0;
    while (*end == ' ' || (*end >= 9 && *end <= 13)) end++;
    if (*end) return 0;
    *out = d;
    return 1;
}

int nxh_num(NyxVM *vm, NyxVal v, double *out)
{
    switch (nyx_type(v)) {
    case NYX_T_NUMBER: *out = nyx_to_number(v); return NYX_OK;
    case NYX_T_NULL: *out = 0; return NYX_OK;
    case NYX_T_BOOL: *out = nyx_to_bool(v) ? 1 : 0; return NYX_OK;
    case NYX_T_STRING: {
        const char *s = nyx_to_string(vm, v);
        if (parse_double(s, out)) return NYX_OK;
        return nxh_raisef(vm, "The input string '%s' was not in a correct format.", s);
    }
    case NYX_T_ARRAY:
        return nyx_raise(vm, "Unable to cast object of type 'System.Collections.Generic.List`1[System.Object]' to type 'System.IConvertible'.");
    case NYX_T_MAP:
        return nyx_raise(vm, "Unable to cast object of type 'NyxilumLang.Runtime.NxMap' to type 'System.IConvertible'.");
    default:
        return nyx_raise(vm, "Unable to cast object to type 'System.IConvertible'.");
    }
}

int nxh_trunc(NyxVM *vm, NyxVal v, int *out)
{
    double d = 0;
    int rc = nxh_num(vm, v, &d);
    if (rc != NYX_OK) return rc;
    /* (int)double у .NET: поза межами - int.MinValue (x64), NaN - теж */
    if (!(d > -2147483649.0 && d < 2147483648.0)) *out = (-2147483647 - 1);
    else *out = (int)d;
    return NYX_OK;
}

int nxh_int32(NyxVM *vm, NyxVal v, int *out)
{
    double d = 0;
    int rc = nxh_num(vm, v, &d);
    if (rc != NYX_OK) return rc;
    double r = nearbyint(d);   /* банківське заокруглення (типовий режим FE_TONEAREST) */
    if (!(r >= -2147483648.0 && r <= 2147483647.0))
        return nyx_raise(vm, "Value was either too large or too small for an Int32.");
    *out = (int)r;
    return NYX_OK;
}

double nxh_round(double x, int digits)
{
    double p = pow(10.0, digits);
    double r = nearbyint(x * p) / p;
    return isfinite(r) ? r : x;
}

#ifdef _WIN32
wchar_t *nxh_wide(const char *utf8)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    wchar_t *w = malloc((size_t)(n > 0 ? n : 1) * sizeof(wchar_t));
    if (n <= 0) { w[0] = 0; return w; }
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, n);
    return w;
}

char *nxh_utf8(const wchar_t *w)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s = malloc((size_t)(n > 0 ? n : 1));
    if (n <= 0) { s[0] = 0; return s; }
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    return s;
}

char *nxh_getcwd(void)
{
    DWORD n = GetCurrentDirectoryW(0, NULL);
    wchar_t *w = malloc((size_t)(n + 1) * sizeof(wchar_t));
    GetCurrentDirectoryW(n + 1, w);
    char *r = nxh_utf8(w);
    free(w);
    return r;
}

char *nxh_full_path(const char *p)
{
    wchar_t *w = nxh_wide(p);
    DWORD n = GetFullPathNameW(w, 0, NULL, NULL);
    if (n == 0) { free(w); return _strdup(p); }
    wchar_t *o = malloc((size_t)(n + 1) * sizeof(wchar_t));
    GetFullPathNameW(w, n + 1, o, NULL);
    char *r = nxh_utf8(o);
    free(w);
    free(o);
    return r;
}

char *nxh_exe_path(void)
{
    wchar_t buf[32768];
    DWORD n = GetModuleFileNameW(NULL, buf, 32767);
    buf[n] = 0;
    return nxh_utf8(buf);
}

char *nxh_getenv(const char *name)
{
    wchar_t *w = nxh_wide(name);
    DWORD n = GetEnvironmentVariableW(w, NULL, 0);
    if (n == 0) { free(w); return NULL; }
    wchar_t *v = malloc((size_t)(n + 1) * sizeof(wchar_t));
    DWORD got = GetEnvironmentVariableW(w, v, n + 1);
    v[got] = 0;
    char *r = nxh_utf8(v);
    free(w);
    free(v);
    return r;
}

const char *nxh_os_error(void)
{
    /* свій буфер у кожного потоку (воркери spawn, H3.2) */
#if defined(_MSC_VER) && !defined(__clang__)
    static __declspec(thread) char buf[1024];
#else
    static _Thread_local char buf[1024];
#endif
    wchar_t wbuf[512];
    DWORD e = GetLastError();
    DWORD n = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, e, 0, wbuf, 511, NULL);
    while (n > 0 && (wbuf[n - 1] == L'\r' || wbuf[n - 1] == L'\n' || wbuf[n - 1] == L' ')) n--;
    wbuf[n] = 0;
    char *u = nxh_utf8(wbuf);
    snprintf(buf, sizeof buf, "%s", u);
    free(u);
    return buf;
}
#else
char *nxh_getcwd(void)
{
    size_t cap = 256;
    for (;;) {
        char *b = malloc(cap);
        if (getcwd(b, cap)) return b;
        free(b);
        if (errno != ERANGE) return NULL;
        cap *= 2;
    }
}

/* Path.GetFullPath на POSIX: від поточної теки, без "." і "..", без
 * подвійних '/'; кінцевий '/' лишається (як у .NET). */
char *nxh_full_path(const char *p)
{
    char *base = NULL;
    size_t pl = strlen(p);
    if (p[0] != '/') {
        base = nxh_getcwd();
        if (!base) base = strdup("/");
    }
    size_t bl = base ? strlen(base) : 0;
    char *all = malloc(bl + pl + 2);
    size_t k = 0;
    if (base) { memcpy(all, base, bl); k = bl; all[k++] = '/'; }
    memcpy(all + k, p, pl + 1);
    free(base);
    char *out = malloc(strlen(all) + 2);
    size_t o = 0;
    const char *s = all;
    while (*s) {
        while (*s == '/') s++;
        if (!*s) break;
        const char *e = strchr(s, '/');
        size_t n = e ? (size_t)(e - s) : strlen(s);
        if (n == 1 && s[0] == '.') { /* пропустити */ }
        else if (n == 2 && s[0] == '.' && s[1] == '.') {
            while (o > 0 && out[o - 1] != '/') o--;
            if (o > 0) o--;
        } else {
            out[o++] = '/';
            memcpy(out + o, s, n);
            o += n;
        }
        s += n;
    }
    if (o == 0) out[o++] = '/';
    else if (pl > 0 && p[pl - 1] == '/') out[o++] = '/';
    out[o] = 0;
    free(all);
    return out;
}

char *nxh_exe_path(void)
{
    char buf[PATH_MAX + 1];
#ifdef __APPLE__
    /* macOS: /proc нема - шлях від dyld, далі realpath (символьні посилання, як readlink на Linux) */
    char raw[PATH_MAX + 1];
    uint32_t size = sizeof raw;
    if (_NSGetExecutablePath(raw, &size) != 0 || !realpath(raw, buf)) return strdup("nx-next");
    return strdup(buf);
#endif
    ssize_t n = readlink("/proc/self/exe", buf, PATH_MAX);
    if (n <= 0) return strdup("nx-next");
    buf[n] = 0;
    return strdup(buf);
}

char *nxh_getenv(const char *name)
{
    const char *v = getenv(name);
    return v ? strdup(v) : NULL;
}

const char *nxh_os_error(void)
{
    return strerror(errno);
}
#endif

char *nxh_dirname(const char *p)
{
    size_t n = strlen(p), i = n;
    while (i > 0 && p[i - 1] != '/'
#ifdef _WIN32
           && p[i - 1] != '\\'
#endif
           ) i--;
    if (i == 0) {
        char *r = malloc(1);
        r[0] = 0;
        return r;
    }
    size_t keep = i - 1;
    if (keep == 0) keep = 1;   /* "/a" -> "/" */
#ifdef _WIN32
    if (keep == 2 && p[1] == ':') keep = 3;   /* "C:\\a" -> "C:\\" */
#endif
    char *r = malloc(keep + 1);
    memcpy(r, p, keep);
    r[keep] = 0;
    return r;
}
