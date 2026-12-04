/* nxhost/time.c - час і дати: now, today, timestamp, timeMs, sleep,
 * formatDate, parseDate (VirtualMachine.cs, блок System / Time).
 *
 * formatDate/parseDate - рядки формату .NET (стандартні "d", "G", "o"... і
 * власні "yyyy-MM-dd HH:mm") з InvariantCulture, як у C#: formatDate бере
 * місцевий час (DateTimeOffset.FromUnixTimeSeconds(ts).LocalDateTime),
 * parseDate - DateTime.TryParseExact(..., InvariantCulture, None) і зсув
 * місцевого часового поясу (у переході на літній/зимовий час - стандартний). */
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include <errno.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

static const char *DAY_FULL[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *DAY_ABBR[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
static const char *MON_FULL[] = { "January", "February", "March", "April", "May", "June", "July",
                                  "August", "September", "October", "November", "December" };
static const char *MON_ABBR[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };

#define FORMAT_ERR "Input string was not in a correct format."

/* ---------- календар ---------- */
/* дні від 1970-01-01 для дати григоріанського календаря */
static long long days_from_civil(long long y, int m, int d)
{
    y -= m <= 2;
    long long era = (y >= 0 ? y : y - 399) / 400;
    long long yoe = y - era * 400;
    long long doy = (153LL * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static void civil_from_days(long long z, int *y, int *m, int *d)
{
    z += 719468;
    long long era = (z >= 0 ? z : z - 146096) / 146097;
    long long doe = z - era * 146097;
    long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long yy = yoe + era * 400;
    long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long long mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yy + (*m <= 2));
}

static int is_leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
static int days_in_month(int y, int m)
{
    static const int dm[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    return m == 2 && is_leap(y) ? 29 : dm[m - 1];
}

typedef struct {
    int year, month, day, hour, minute, second;
    long frac;            /* частки секунди, одиниці по 100 нс (7 цифр) */
    int wday;             /* 0 - неділя */
    long offset;          /* зсув від UTC, секунди */
    int dst;
} DT;

static void dt_from_utc(long long t, long offset, DT *o)
{
    long long l = t + offset;
    long long days = l >= 0 ? l / 86400 : -((-l + 86399) / 86400);
    long long sec = l - days * 86400;
    civil_from_days(days, &o->year, &o->month, &o->day);
    o->hour = (int)(sec / 3600);
    o->minute = (int)(sec / 60 % 60);
    o->second = (int)(sec % 60);
    o->wday = (int)(((days % 7) + 11) % 7);   /* 1970-01-01 - четвер */
    o->offset = offset;
    o->frac = 0;
}

/* Зсув місцевого часу від UTC у мить t (секунди), *dst - чи літній час. */
static long local_offset(long long t, int *dst)
{
    time_t tt = (time_t)t;
    struct tm lt;
    int ok;
#ifdef _WIN32
    ok = _localtime64_s(&lt, &tt) == 0;
#else
    ok = localtime_r(&tt, &lt) != NULL;
#endif
    if (!ok) {
        /* поза межами, які знає ОС (Windows - до 1970) - зсув на 1970 рік */
        const long long edge = 32503507200LL;   /* 2999-12-30 */
        if (t < 0) return local_offset(0, dst);
        if (t > edge) return local_offset(edge, dst);
        if (dst) *dst = 0;
        return 0;
    }
    if (dst) *dst = lt.tm_isdst > 0;
    long long l = days_from_civil(lt.tm_year + 1900LL, lt.tm_mon + 1, lt.tm_mday) * 86400
                  + lt.tm_hour * 3600 + lt.tm_min * 60 + lt.tm_sec;
    return (long)(l - t);
}

static void dt_local(long long t, DT *o)
{
    int dst = 0;
    long off = local_offset(t, &dst);
    dt_from_utc(t, off, o);
    o->dst = dst;
}

/* Місцевий час (секунди як UTC) -> мить; неоднозначний чи пропущений час
 * (перехід на літній/зимовий) - зі стандартним зсувом, як у .NET. */
static long long local_to_utc(long long l)
{
    int dst_a, dst_b;
    long oa = local_offset(l - 86400, &dst_a), ob = local_offset(l + 86400, &dst_b);
    if (oa == ob) return l - oa;
    int va = local_offset(l - oa, NULL) == oa, vb = local_offset(l - ob, NULL) == ob;
    if (va && !vb) return l - oa;
    if (vb && !va) return l - ob;
    /* обидва (неоднозначний) або жоден (пропущений) - стандартний (не літній) */
    return dst_a ? l - ob : l - oa;
}

/* ---------- буфер ---------- */
typedef struct { char *s; size_t n, cap; } Buf;
static void b_putn(Buf *b, const char *s, size_t n)
{
    if (b->n + n + 1 > b->cap) {
        b->cap = (b->n + n + 1) * 2;
        b->s = realloc(b->s, b->cap);
    }
    memcpy(b->s + b->n, s, n);
    b->n += n;
    b->s[b->n] = 0;
}
static void b_puts(Buf *b, const char *s) { b_putn(b, s, strlen(s)); }
static void b_putc(Buf *b, char c) { b_putn(b, &c, 1); }
static void b_digits(Buf *b, long long v, int width)
{
    char t[24];
    if (v < 0) { b_putc(b, '-'); v = -v; }
    int n = snprintf(t, sizeof t, "%lld", v);
    for (int i = n; i < width; i++) b_putc(b, '0');
    b_puts(b, t);
}

static int repeat_count(const char *f, size_t i)
{
    int n = 1;
    while (f[i + (size_t)n] == f[i]) n++;
    return n;
}

static void put_offset(Buf *b, long off, int count)
{
    b_putc(b, off < 0 ? '-' : '+');
    long a = off < 0 ? -off : off;
    long h = a / 3600, m = a / 60 % 60;
    if (count == 1) b_digits(b, h, 1);
    else if (count == 2) b_digits(b, h, 2);
    else { b_digits(b, h, 2); b_putc(b, ':'); b_digits(b, m, 2); }
}

/* Власний формат .NET (DateTimeFormat.FormatCustomized). 0 - FormatException. */
static int format_custom(const DT *t, const char *f, Buf *b)
{
    size_t i = 0, n = strlen(f);
    while (i < n) {
        char c = f[i];
        int cnt;
        switch (c) {
        case 'g':
            cnt = repeat_count(f, i);
            b_puts(b, "A.D.");
            break;
        case 'h': case 'H': case 'm': case 's': {
            cnt = repeat_count(f, i);
            int v = c == 'h' ? (t->hour % 12 == 0 ? 12 : t->hour % 12) : c == 'H' ? t->hour : c == 'm' ? t->minute : t->second;
            b_digits(b, v, cnt == 1 ? 1 : 2);
            break;
        }
        case 'f': case 'F': {
            cnt = repeat_count(f, i);
            if (cnt > 7) return 0;
            long fr = t->frac;
            for (int k = cnt; k < 7; k++) fr /= 10;
            if (c == 'f') b_digits(b, fr, cnt);
            else {
                int eff = cnt;
                while (eff > 0 && fr % 10 == 0) { fr /= 10; eff--; }
                if (eff > 0) b_digits(b, fr, eff);
                else if (b->n > 0 && b->s[b->n - 1] == '.') b->s[--b->n] = 0;
            }
            break;
        }
        case 't':
            cnt = repeat_count(f, i);
            b_puts(b, cnt == 1 ? (t->hour < 12 ? "A" : "P") : (t->hour < 12 ? "AM" : "PM"));
            break;
        case 'd':
            cnt = repeat_count(f, i);
            if (cnt <= 2) b_digits(b, t->day, cnt);
            else b_puts(b, cnt == 3 ? DAY_ABBR[t->wday] : DAY_FULL[t->wday]);
            break;
        case 'M':
            cnt = repeat_count(f, i);
            if (cnt <= 2) b_digits(b, t->month, cnt);
            else b_puts(b, cnt == 3 ? MON_ABBR[t->month - 1] : MON_FULL[t->month - 1]);
            break;
        case 'y':
            cnt = repeat_count(f, i);
            if (cnt <= 2) b_digits(b, t->year % 100, cnt);
            else b_digits(b, t->year, cnt);
            break;
        case 'z':
            cnt = repeat_count(f, i);
            put_offset(b, t->offset, cnt > 3 ? 3 : cnt);
            break;
        case 'K':
            cnt = 1;
            put_offset(b, t->offset, 3);
            break;
        case ':': case '/':
            cnt = 1;
            b_putc(b, c);
            break;
        case '\'': case '"': {
            size_t j = i + 1;
            int closed = 0;
            while (j < n) {
                if (f[j] == c) { closed = 1; j++; break; }
                if (f[j] == '\\') {
                    if (j + 1 >= n) return 0;
                    b_putc(b, f[j + 1]);
                    j += 2;
                    continue;
                }
                b_putc(b, f[j++]);
            }
            if (!closed) return 0;
            cnt = (int)(j - i);
            break;
        }
        case '%': {
            if (i + 1 >= n || f[i + 1] == '%') return 0;
            char one[2] = { f[i + 1], 0 };
            if (!format_custom(t, one, b)) return 0;
            cnt = 2;
            break;
        }
        case '\\':
            if (i + 1 >= n) return 0;
            b_putc(b, f[i + 1]);
            cnt = 2;
            break;
        default:
            b_putc(b, c);
            cnt = 1;
        }
        i += (size_t)cnt;
    }
    return 1;
}

/* Стандартний формат (одна літера) -> власний; NULL - невідомий. */
static const char *standard_pattern(char c)
{
    switch (c) {
    case 'd': return "MM/dd/yyyy";
    case 'D': return "dddd, dd MMMM yyyy";
    case 'f': return "dddd, dd MMMM yyyy HH:mm";
    case 'F': case 'U': return "dddd, dd MMMM yyyy HH:mm:ss";
    case 'g': return "MM/dd/yyyy HH:mm";
    case 'G': return "MM/dd/yyyy HH:mm:ss";
    case 'm': case 'M': return "MMMM dd";
    case 'o': case 'O': return "yyyy'-'MM'-'dd'T'HH':'mm':'ss.fffffffK";
    case 'r': case 'R': return "ddd, dd MMM yyyy HH':'mm':'ss 'GMT'";
    case 's': return "yyyy'-'MM'-'dd'T'HH':'mm':'ss";
    case 't': return "HH:mm";
    case 'T': return "HH:mm:ss";
    case 'u': return "yyyy'-'MM'-'dd HH':'mm':'ss'Z'";
    case 'y': case 'Y': return "yyyy MMMM";
    default: return NULL;
    }
}

/* DateTime.ToString(format): рядок (malloc) або NULL - FormatException */
static char *format_dt(const DT *t0, const char *f, long long utc)
{
    DT t = *t0;
    Buf b = { NULL, 0, 0 };
    b_putn(&b, "", 0);
    if (!*f) f = "G";
    if (f[0] && !f[1]) {
        const char *p = standard_pattern(f[0]);
        if (!p) { free(b.s); return NULL; }
        if (f[0] == 'U') dt_from_utc(utc, 0, &t);
        f = p;
    }
    if (!format_custom(&t, f, &b)) { free(b.s); return NULL; }
    return b.s;
}

/* ---------- функції ---------- */
static char *now_fmt(const char *f)
{
    DT t;
    long long now = (long long)time(NULL);
    dt_local(now, &t);
    return format_dt(&t, f, now);
}

NXH_FN(n_now)
{
    (void)argc; (void)argv; (void)ud;
    char *s = now_fmt("yyyy-MM-dd HH:mm:ss");
    *ret = nyx_string(vm, s);
    free(s);
    return NYX_OK;
}

NXH_FN(n_today)
{
    (void)argc; (void)argv; (void)ud;
    char *s = now_fmt("yyyy-MM-dd");
    *ret = nyx_string(vm, s);
    free(s);
    return NYX_OK;
}

NXH_FN(n_timestamp)
{
    (void)vm; (void)argc; (void)argv; (void)ud;
    *ret = nyx_number((double)(long long)time(NULL));
    return NYX_OK;
}

/* монотонний годинник, мс від старту nx-next */
#ifdef _WIN32
static LARGE_INTEGER g_t0, g_freq;
void nxh_time_init(void) { QueryPerformanceFrequency(&g_freq); QueryPerformanceCounter(&g_t0); }
static double mono_ms(void)
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (double)((t.QuadPart - g_t0.QuadPart) * 1000 / g_freq.QuadPart);
}
#else
static struct timespec g_t0;
void nxh_time_init(void) { clock_gettime(CLOCK_MONOTONIC, &g_t0); }
static double mono_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    long long ms = (long long)(t.tv_sec - g_t0.tv_sec) * 1000 + (t.tv_nsec - g_t0.tv_nsec) / 1000000;
    return (double)ms;
}
#endif

NXH_FN(n_timeMs)
{
    (void)vm; (void)argc; (void)argv; (void)ud;
    *ret = nyx_number(mono_ms());
    return NYX_OK;
}

NXH_FN(n_sleep)
{
    (void)ud;
    int ms;
    NXH_NEED(1);
    int rc = nxh_int32(vm, argv[0], &ms);
    if (rc != NYX_OK) return rc;
    if (ms < -1)
        return nxh_raisef(vm, "millisecondsTimeout ('%d') must be greater than or equal to '-1'. (Parameter 'millisecondsTimeout')\nActual value was %d.", ms, ms);
    nxh_flush(vm);
#ifdef _WIN32
    Sleep(ms < 0 ? INFINITE : (DWORD)ms);
#else
    if (ms < 0) for (;;) pause();
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L }, rem;
    while (nanosleep(&ts, &rem) != 0 && errno == EINTR) ts = rem;
#endif
    *ret = nyx_null();
    return NYX_OK;
}

NXH_FN(n_formatDate)
{
    (void)ud;
    double d = 0;
    NXH_NEED(1);
    int rc = nxh_num(vm, argv[0], &d);
    if (rc != NYX_OK) return rc;
    /* (long)double у .NET x64: NaN і поза межами - long.MinValue */
    long long ts = (d >= -9223372036854775808.0 && d < 9223372036854775808.0) ? (long long)d : (-9223372036854775807LL - 1);
    if (ts < -62135596800LL || ts > 253402300799LL)
        return nxh_raisef(vm, "Valid values are between -62135596800 and 253402300799, inclusive. (Parameter 'seconds')\nActual value was %lld.", ts);
    char *fmt = (argc > 1 && nyx_type(argv[1]) != NYX_T_NULL) ? nxh_str(vm, argv[1]) : NULL;
    DT t;
    dt_local(ts, &t);
    char *s = format_dt(&t, fmt ? fmt : "yyyy-MM-dd HH:mm:ss", ts);
    if (!s) {
        rc = nxh_raisef(vm, "formatDate: неправильний формат \"%s\": " FORMAT_ERR, fmt ? fmt : "");
        free(fmt);
        return rc;
    }
    free(fmt);
    *ret = nyx_string(vm, s);
    free(s);
    return NYX_OK;
}

/* ---------- parseDate (DateTime.TryParseExact) ---------- */
typedef struct {
    int year, month, day, hour, minute, second, wday, ampm, two_digit_year;
    int has_offset;
    long offset;
} PR;

static int set_field(int *f, int v)
{
    if (*f != -1 && *f != v) return 0;
    *f = v;
    return 1;
}

static int digits(const char **s, int minl, int maxl, int *out)
{
    int n = 0, v = 0;
    while (n < maxl && (*s)[n] >= '0' && (*s)[n] <= '9') { v = v * 10 + ((*s)[n] - '0'); n++; }
    if (n < minl) return 0;
    *s += n;
    *out = v;
    return 1;
}

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int match_ci(const char **s, const char *w)
{
    size_t n = strlen(w);
    for (size_t i = 0; i < n; i++)
        if (lower((unsigned char)(*s)[i]) != lower((unsigned char)w[i])) return 0;
    *s += n;
    return 1;
}

/* найдовша назва з таблиці; індекс або -1 */
static int match_name(const char **s, const char **names, int count)
{
    int best = -1;
    size_t bl = 0;
    for (int i = 0; i < count; i++) {
        const char *p = *s;
        size_t l = strlen(names[i]);
        if (l > bl && match_ci(&p, names[i])) { best = i; bl = l; }
    }
    if (best >= 0) *s += bl;
    return best;
}

static int parse_offset(const char **s, int count, long *off)
{
    char sign = **s;
    if (sign != '+' && sign != '-') return 0;
    (*s)++;
    int h, m = 0;
    if (count == 1) { if (!digits(s, 1, 2, &h)) return 0; }
    else {
        if (!digits(s, 2, 2, &h)) return 0;
        if (count >= 3) {
            if (**s != ':') return 0;
            (*s)++;
            if (!digits(s, 2, 2, &m)) return 0;
        }
    }
    if (h > 14 || m > 59) return 0;
    *off = (h * 3600L + m * 60L) * (sign == '-' ? -1 : 1);
    return 1;
}

static int parse_custom(const char *f, const char **sp, PR *r)
{
    size_t i = 0, n = strlen(f);
    const char *s = *sp;
    while (i < n) {
        char c = f[i];
        int cnt = 1, v;
        switch (c) {
        case 'y':
            cnt = repeat_count(f, i);
            if (!(cnt == 1 ? digits(&s, 1, 2, &v) : digits(&s, cnt, cnt, &v))) return 0;
            if (cnt <= 2) r->two_digit_year = 1;
            if (!set_field(&r->year, v)) return 0;
            break;
        case 'M':
            cnt = repeat_count(f, i);
            if (cnt <= 2) { if (!digits(&s, cnt == 1 ? 1 : 2, 2, &v)) return 0; }
            else {
                v = match_name(&s, cnt == 3 ? MON_ABBR : MON_FULL, 12);
                if (v < 0) return 0;
                v++;
            }
            if (v < 1 || v > 12 || !set_field(&r->month, v)) return 0;
            break;
        case 'd':
            cnt = repeat_count(f, i);
            if (cnt <= 2) {
                if (!digits(&s, cnt == 1 ? 1 : 2, 2, &v) || v < 1 || v > 31 || !set_field(&r->day, v)) return 0;
            } else {
                v = match_name(&s, cnt == 3 ? DAY_ABBR : DAY_FULL, 7);
                if (v < 0 || !set_field(&r->wday, v)) return 0;
            }
            break;
        case 'h': case 'H': case 'm': case 's':
            cnt = repeat_count(f, i);
            if (!digits(&s, cnt == 1 ? 1 : 2, 2, &v)) return 0;
            if (c == 'h' && v > 12) return 0;
            if (c == 'H' && v > 23) return 0;
            if ((c == 'm' || c == 's') && v > 59) return 0;
            if (!set_field(c == 'm' ? &r->minute : c == 's' ? &r->second : &r->hour, v)) return 0;
            break;
        case 'f': case 'F':
            cnt = repeat_count(f, i);
            if (cnt > 7) return 0;
            if (!digits(&s, c == 'f' ? cnt : 0, cnt, &v)) return 0;
            break;
        case 't':
            cnt = repeat_count(f, i);
            if (cnt == 1) {
                if (lower((unsigned char)*s) == 'a') v = 0;
                else if (lower((unsigned char)*s) == 'p') v = 1;
                else return 0;
                s++;
            } else {
                if (match_ci(&s, "AM")) v = 0;
                else if (match_ci(&s, "PM")) v = 1;
                else return 0;
            }
            if (!set_field(&r->ampm, v)) return 0;
            break;
        case 'z': {
            long off;
            cnt = repeat_count(f, i);
            if (!parse_offset(&s, cnt > 3 ? 3 : cnt, &off)) return 0;
            if (r->has_offset && r->offset != off) return 0;
            r->has_offset = 1;
            r->offset = off;
            break;
        }
        case 'K':
            if (*s == 'Z' || *s == 'z') { s++; r->has_offset = 1; r->offset = 0; }
            else if (*s == '+' || *s == '-') {
                long off;
                if (!parse_offset(&s, 3, &off)) return 0;
                r->has_offset = 1;
                r->offset = off;
            }
            break;
        case 'g':
            cnt = repeat_count(f, i);
            if (!match_ci(&s, "A.D.") && !match_ci(&s, "AD")) return 0;
            break;
        case '\'': case '"': {
            size_t j = i + 1;
            int closed = 0;
            while (j < n) {
                char lc = f[j];
                if (lc == c) { closed = 1; j++; break; }
                if (lc == '\\') {
                    if (j + 1 >= n) return 0;
                    lc = f[++j];
                }
                if (*s != lc) return 0;
                s++;
                j++;
            }
            if (!closed) return 0;
            cnt = (int)(j - i);
            break;
        }
        case '%': {
            if (i + 1 >= n || f[i + 1] == '%') return 0;
            char one[2] = { f[i + 1], 0 };
            if (!parse_custom(one, &s, r)) return 0;
            cnt = 2;
            break;
        }
        case '\\':
            if (i + 1 >= n || *s != f[i + 1]) return 0;
            s++;
            cnt = 2;
            break;
        default:
            if (*s != c) return 0;
            s++;
        }
        i += (size_t)cnt;
    }
    *sp = s;
    return 1;
}

/* 1 - розібрано, *out - мить (секунди від 1970, UTC) */
static int parse_date(const char *s, const char *f, long long *out)
{
    PR r = { -1, -1, -1, -1, -1, -1, -1, -1, 0, 0, 0 };
    if (!*f) return 0;
    if (f[0] && !f[1]) {
        const char *p = standard_pattern(f[0]);
        if (!p) return 0;
        f = p;
    }
    const char *p = s;
    if (!parse_custom(f, &p, &r) || *p) return 0;
    if (r.year != -1 && r.two_digit_year) r.year += r.year <= 49 ? 2000 : 1900;
    if (r.year == -1 && r.month == -1 && r.day == -1) {
        DT now;
        dt_local((long long)time(NULL), &now);
        r.year = now.year;
        r.month = now.month;
        r.day = now.day;
    } else {
        if (r.year == -1) {
            DT now;
            dt_local((long long)time(NULL), &now);
            r.year = now.year;
        }
        if (r.month == -1) r.month = 1;
        if (r.day == -1) r.day = 1;
    }
    if (r.year < 1 || r.year > 9999 || r.day > days_in_month(r.year, r.month)) return 0;
    int hour = r.hour == -1 ? 0 : r.hour;
    if (r.ampm != -1) {
        if (hour > 12) return 0;
        hour = r.ampm ? (hour % 12) + 12 : hour % 12;
    }
    long long days = days_from_civil(r.year, r.month, r.day);
    if (r.wday != -1 && (int)(((days % 7) + 11) % 7) != r.wday) return 0;
    long long l = days * 86400 + hour * 3600LL + (r.minute == -1 ? 0 : r.minute) * 60LL + (r.second == -1 ? 0 : r.second);
    *out = r.has_offset ? l - r.offset : local_to_utc(l);
    return 1;
}

NXH_FN(n_parseDate)
{
    (void)ud;
    NXH_NEED(2);
    char *s = nxh_str(vm, argv[0]), *f = nxh_str(vm, argv[1]);
    long long t;
    int rc = NYX_OK;
    if (parse_date(s, f, &t)) *ret = nyx_number((double)t);
    else rc = nxh_raisef(vm, "parseDate: не вдалось розпарсити \"%s\" за форматом \"%s\"", s, f);
    free(s);
    free(f);
    return rc;
}

void nxh_register_time(NyxVM *vm)
{
    nyx_register(vm, "now", -1, n_now, NULL);
    nyx_register(vm, "today", -1, n_today, NULL);
    nyx_register(vm, "timestamp", -1, n_timestamp, NULL);
    nyx_register(vm, "timeMs", -1, n_timeMs, NULL);
    nyx_register(vm, "sleep", -1, n_sleep, NULL);
    nyx_register(vm, "formatDate", -1, n_formatDate, NULL);
    nyx_register(vm, "parseDate", -1, n_parseDate, NULL);
}
