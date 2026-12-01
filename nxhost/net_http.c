/* nxhost/net_http.c - HTTP: клієнт (httpGet, httpPost, httpRequest,
 * urlStatus - як HttpClient у C#) і сервер httpServer (як HttpListener у
 * HttpModule.cs). Див. net_int.h.
 *
 * Клієнт - HTTP/1.1, нове з'єднання на кожен запит (як новий HttpClient у
 * C#), автоматичні переспрямування (до 50, як HttpClientHandler), без
 * стиснення (HttpClient його типово теж не просить). Заголовки запиту - ті
 * самі й у тому самому порядку, що в .NET: Host, свої, Content-Type,
 * Content-Length.
 *
 * Сервер - однопотоковий цикл подій (poll) у потоці VM: обробник
 * викликається по черзі для кожного повного запиту, як у C# (там цикл
 * GetContext теж послідовний). Відповідь - як у HttpListener: ті самі
 * заголовки (Server, Date, Connection/Keep-Alive), сторінки помилок, 100
 * Continue, перевірка Host. WebSocket-запит (Upgrade) з wsHandler - як у
 * C#: окремий потік з новою VM і копією глобальних (nyx_pack), якщо
 * господар задав nxh_net_set_worker_init; інакше на POSIX - fork (та сама
 * копія стану, той самий stdout), на Windows - на місці. */
#include "net_int.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include <errno.h>
#ifdef _WIN32
#include <windows.h>
#define NL "\r\n"
#else
#include <unistd.h>
#include <poll.h>
#include <netdb.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#define NL "\n"
#endif

int nyx_exit_code(const NyxVM *vm);   /* nyxvm: код з exit(n), -1 - не викликали */

/* ======================= Спільне ======================= */
static long long now_ms(void)
{
#ifdef _WIN32
    return (long long)GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
#endif
}

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return 0;
    }
    return *a == *b;
}

static char *sdupn(const char *s, size_t n)
{
    char *r = malloc(n + 1);
    memcpy(r, s, n);
    r[n] = 0;
    return r;
}
static char *sdup(const char *s) { return sdupn(s, strlen(s)); }

/* Буфер, що росте. */
typedef struct Buf { char *p; size_t n, cap; } Buf;
static void b_put(Buf *b, const void *s, size_t n)
{
    if (b->n + n + 1 > b->cap) {
        while (b->n + n + 1 > b->cap) b->cap = b->cap ? b->cap * 2 : 256;
        b->p = realloc(b->p, b->cap);
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}
static void b_str(Buf *b, const char *s) { b_put(b, s, strlen(s)); }
static void b_fmt(Buf *b, const char *fmt, ...)
{
    char tmp[1024];
    va_list ap;
    va_start(ap, fmt);
    int k = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (k > 0) b_put(b, tmp, (size_t)k < sizeof tmp ? (size_t)k : sizeof tmp - 1);
}

const char *nxh_http_reason(int code)
{
    switch (code) {
    case 100: return "Continue"; case 101: return "Switching Protocols"; case 102: return "Processing";
    case 103: return "Early Hints";
    case 200: return "OK"; case 201: return "Created"; case 202: return "Accepted";
    case 203: return "Non-Authoritative Information"; case 204: return "No Content"; case 205: return "Reset Content";
    case 206: return "Partial Content"; case 207: return "Multi-Status"; case 208: return "Already Reported";
    case 226: return "IM Used";
    case 300: return "Multiple Choices"; case 301: return "Moved Permanently"; case 302: return "Found";
    case 303: return "See Other"; case 304: return "Not Modified"; case 305: return "Use Proxy";
    case 307: return "Temporary Redirect"; case 308: return "Permanent Redirect";
    case 400: return "Bad Request"; case 401: return "Unauthorized"; case 402: return "Payment Required";
    case 403: return "Forbidden"; case 404: return "Not Found"; case 405: return "Method Not Allowed";
    case 406: return "Not Acceptable"; case 407: return "Proxy Authentication Required"; case 408: return "Request Timeout";
    case 409: return "Conflict"; case 410: return "Gone"; case 411: return "Length Required";
    case 412: return "Precondition Failed"; case 413: return "Request Entity Too Large"; case 414: return "Request-Uri Too Long";
    case 415: return "Unsupported Media Type"; case 416: return "Requested Range Not Satisfiable";
    case 417: return "Expectation Failed"; case 421: return "Misdirected Request"; case 422: return "Unprocessable Entity";
    case 423: return "Locked"; case 424: return "Failed Dependency"; case 426: return "Upgrade Required";
    case 428: return "Precondition Required"; case 429: return "Too Many Requests";
    case 431: return "Request Header Fields Too Large"; case 451: return "Unavailable For Legal Reasons";
    case 500: return "Internal Server Error"; case 501: return "Not Implemented"; case 502: return "Bad Gateway";
    case 503: return "Service Unavailable"; case 504: return "Gateway Timeout"; case 505: return "Http Version Not Supported";
    case 506: return "Variant Also Negotiates"; case 507: return "Insufficient Storage"; case 508: return "Loop Detected";
    case 510: return "Not Extended"; case 511: return "Network Authentication Required";
    default: return "";
    }
}

void nxh_http_date(char out[40])
{
    static const char *wd[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    static const char *mo[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    time_t t = time(NULL);
    struct tm g;
#ifdef _WIN32
    gmtime_s(&g, &t);
#else
    gmtime_r(&t, &g);
#endif
    snprintf(out, 40, "%s, %02d %s %04d %02d:%02d:%02d GMT", wd[g.tm_wday], g.tm_mday, mo[g.tm_mon],
             g.tm_year + 1900, g.tm_hour, g.tm_min, g.tm_sec);
}

/* ======================= URL ======================= */
static int hexv(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int unreserved(int c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
           c == '-' || c == '.' || c == '_' || c == '~';
}

/* символи, які Uri екранує в шляху й запиті */
static int must_escape(unsigned char c)
{
    return c <= 0x20 || c >= 0x7F || c == '"' || c == '<' || c == '>' || c == '`' ||
           c == '{' || c == '}' || c == '|' || c == '^';
}

static void put_pct(Buf *b, unsigned char c)
{
    char t[4];
    snprintf(t, sizeof t, "%%%02X", c);
    b_put(b, t, 3);
}

/* Екранування: latin1 - сирі байти >= 0x80 як символи Latin-1 (так
 * HttpListener читає рядок запиту), інакше як UTF-8; decode_unres - "%41"
 * -> "A" (Uri робить так у шляху). */
static char *escape_part(const char *s, size_t n, int latin1, int decode_unres, int backslash)
{
    Buf b = { 0 };
    b_put(&b, "", 0);
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '%') {
            int h1 = i + 1 < n ? hexv((unsigned char)s[i + 1]) : -1;
            int h2 = i + 2 < n ? hexv((unsigned char)s[i + 2]) : -1;
            if (h1 < 0 || h2 < 0) {
                b_str(&b, "%25");
                continue;
            }
            int v = h1 * 16 + h2;
            if (decode_unres && unreserved(v)) {
                char ch = (char)v;
                b_put(&b, &ch, 1);
            } else put_pct(&b, (unsigned char)v);
            i += 2;
        } else if (c == '\\' && backslash) {
            b_put(&b, "/", 1);
        } else if (c >= 0x80 && latin1) {
            put_pct(&b, (unsigned char)(0xC0 | (c >> 6)));
            put_pct(&b, (unsigned char)(0x80 | (c & 0x3F)));
        } else if (must_escape(c)) {
            put_pct(&b, c);
        } else {
            b_put(&b, (const char *)&c, 1);
        }
    }
    return b.p;
}

/* RFC 3986 remove_dot_segments */
static char *remove_dots(const char *in)
{
    size_t n = strlen(in);
    char *out = malloc(n + 2);
    size_t k = 0;
    const char *p = in;
    while (*p) {
        if (!strncmp(p, "../", 3)) p += 3;
        else if (!strncmp(p, "./", 2)) p += 2;
        else if (!strncmp(p, "/./", 3)) p += 2;
        else if (!strcmp(p, "/.")) { p += 1; out[k++] = '/'; break; }
        else if (!strncmp(p, "/../", 4) || !strcmp(p, "/..")) {
            p += 3;
            while (k > 0 && out[k - 1] != '/') k--;
            if (k > 0) k--;
            if (!*p) { out[k++] = '/'; break; }
        } else if (!strcmp(p, ".") || !strcmp(p, "..")) break;
        else {
            if (*p == '/') out[k++] = *p++;
            while (*p && *p != '/') out[k++] = *p++;
        }
    }
    if (k == 0) out[k++] = '/';
    out[k] = 0;
    return out;
}

char *nxh_norm_path(const char *p, size_t n)
{
    char *e = escape_part(p, n, 1, 1, 1);
    char *r = remove_dots(e);
    free(e);
    return r;
}

void nxh_url_free(NxhUrl *u)
{
    free(u->host);
    free(u->target);
    u->host = u->target = NULL;
}

const char *nxh_url_error(int code)
{
    switch (code) {
    case NXH_URL_EMPTY: return "Invalid URI: The URI is empty.";
    case NXH_URL_RELATIVE: return "Invalid URI: The format of the URI could not be determined.";
    case NXH_URL_BADPORT: return "Invalid URI: Invalid port specified.";
    default: return "Invalid URI: The hostname could not be parsed.";
    }
}

int nxh_url_parse(const char *s, NxhUrl *u)
{
    memset(u, 0, sizeof *u);
    while (*s == ' ' || (*s >= 9 && *s <= 13)) s++;
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || (s[n - 1] >= 9 && s[n - 1] <= 13))) n--;
    if (n == 0) return NXH_URL_EMPTY;
    /* схема */
    size_t i = 0;
    if ((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z')) {
        while (i < n && ((s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= 'a' && s[i] <= 'z') ||
                         (s[i] >= '0' && s[i] <= '9') || s[i] == '+' || s[i] == '-' || s[i] == '.')) i++;
    }
    if (i == 0 || i >= n || s[i] != ':' || i >= sizeof u->scheme) {
#ifndef _WIN32
        if (s[0] == '/') {   /* шлях Unix - для .NET це file:// */
            strcpy(u->scheme, "file");
            return NXH_URL_OK;
        }
#endif
        return NXH_URL_RELATIVE;
    }
    for (size_t k = 0; k < i; k++) u->scheme[k] = (char)(s[k] >= 'A' && s[k] <= 'Z' ? s[k] + 32 : s[k]);
    u->scheme[i] = 0;
    i++;
    int web = !strcmp(u->scheme, "http") || !strcmp(u->scheme, "https") || !strcmp(u->scheme, "ws") || !strcmp(u->scheme, "wss");
    if (!web) return NXH_URL_OK;   /* решта схем - відкидає викликач */
    if (i + 1 >= n || s[i] != '/' || s[i + 1] != '/') return NXH_URL_BADHOST;
    i += 2;
    size_t a0 = i;
    while (i < n && s[i] != '/' && s[i] != '?' && s[i] != '#' && s[i] != '\\') i++;
    size_t a1 = i;
    /* userinfo@ */
    for (size_t k = a1; k > a0; k--)
        if (s[k - 1] == '@') { a0 = k; break; }
    const char *h = s + a0;
    size_t hn = a1 - a0, pstart = 0;
    if (hn > 0 && h[0] == '[') {
        const char *rb = memchr(h, ']', hn);
        if (!rb) return NXH_URL_BADHOST;
        u->host = sdupn(h + 1, (size_t)(rb - h - 1));
        u->ipv6 = 1;
        pstart = (size_t)(rb - h + 1);
        if (pstart < hn && h[pstart] != ':') { nxh_url_free(u); return NXH_URL_BADHOST; }
    } else {
        const char *col = memchr(h, ':', hn);
        size_t hl = col ? (size_t)(col - h) : hn;
        u->host = sdupn(h, hl);
        pstart = hl;
    }
    if (!u->host[0]) { nxh_url_free(u); return NXH_URL_BADHOST; }
    for (char *q = u->host; *q; q++) {
        if (*q >= 'A' && *q <= 'Z') *q = (char)(*q + 32);
        if (!u->ipv6 && (*q == ' ' || *q == '%' || *q == '<' || *q == '>' || *q == '"')) { nxh_url_free(u); return NXH_URL_BADHOST; }
    }
    int defport = (!strcmp(u->scheme, "https") || !strcmp(u->scheme, "wss")) ? 443 : 80;
    u->port = defport;
    if (pstart < hn) {   /* ":порт" */
        size_t k = pstart + 1;
        if (k < hn) {
            long v = 0;
            for (; k < hn; k++) {
                if (h[k] < '0' || h[k] > '9') { nxh_url_free(u); return NXH_URL_BADPORT; }
                v = v * 10 + (h[k] - '0');
                if (v > 65535) { nxh_url_free(u); return NXH_URL_BADPORT; }
            }
            u->port = (int)v;
        }
    }
    /* шлях і запит (без фрагмента) */
    size_t p0 = i, q0;
    while (i < n && s[i] != '?' && s[i] != '#') i++;
    q0 = i;
    while (i < n && s[i] != '#') i++;
    Buf t = { 0 };
    char *path = p0 < q0 ? escape_part(s + p0, q0 - p0, 0, 1, 1) : sdup("/");
    char *np = remove_dots(path[0] == '/' ? path : "/");
    if (path[0] != '/') {   /* "http://h?x" */
        free(np);
        np = sdup("/");
    }
    b_str(&t, np);
    free(np);
    free(path);
    if (q0 < i) {
        char *q = escape_part(s + q0, i - q0, 0, 0, 0);
        b_str(&t, q);
        free(q);
    }
    u->target = t.p;
    return NXH_URL_OK;
}

char *nxh_url_hostport(const NxhUrl *u)
{
    int def = (!strcmp(u->scheme, "https") || !strcmp(u->scheme, "wss")) ? 443 : 80;
    Buf b = { 0 };
    if (u->ipv6) b_fmt(&b, "[%s]", u->host);
    else b_str(&b, u->host);
    if (u->port != def) b_fmt(&b, ":%d", u->port);
    return b.p;
}

/* ======================= Клієнт ======================= */
typedef struct KV { char *k, *v; } KV;

typedef struct HReq {
    char *method;
    char *body;          /* NULL - без вмісту (content == null у C#) */
    char *ctype;         /* Content-Type вмісту */
    KV *hdr;             /* свої заголовки запиту */
    int nhdr;
    KV *chdr;            /* свої заголовки вмісту (Content-Language тощо) */
    int nchdr;
    int timeout_s;
} HReq;

typedef struct HResp {
    int status;
    char *reason;
    unsigned char *body;
    size_t blen;
    char *ctype;
    char *location;
} HResp;

static void resp_free(HResp *r)
{
    free(r->reason);
    free(r->body);
    free(r->ctype);
    free(r->location);
    memset(r, 0, sizeof *r);
}

static int left_ms(long long deadline)
{
    long long l = deadline - now_ms();
    return l > 0 ? (l > 0x7fffffff ? 0x7fffffff : (int)l) : 0;
}

/* Дочитати до "\r\n\r\n"; повертає довжину заголовків (з роздільником)
 * або <= 0 (0 - з'єднання закрилось, NXH_IO_*). */
static long read_head(NxhConn *c, long long deadline, char *err)
{
    size_t scan = 0;
    for (;;) {
        unsigned char *b = c->buf + c->pos;
        size_t n = c->len - c->pos;
        for (size_t i = scan; i + 3 < n; i++)
            if (b[i] == '\r' && b[i + 1] == '\n' && b[i + 2] == '\r' && b[i + 3] == '\n') return (long)(i + 4);
        scan = n > 3 ? n - 3 : 0;
        if (n > 1024 * 1024) {
            snprintf(err, NXH_ERRLEN, "header too large");
            return NXH_IO_ERR;
        }
        int lm = left_ms(deadline);
        if (lm == 0) return NXH_IO_TIMEOUT;
        long r = nxh_conn_fill(c, lm, err);
        if (r <= 0) return r;
    }
}

/* рядок заголовка name з тексту заголовків (без першого рядка); копія - free */
static char *find_header(const char *head, size_t hn, const char *name)
{
    const char *p = memchr(head, '\n', hn);
    const char *end = head + hn;
    size_t nl = strlen(name);
    char *found = NULL;
    while (p && p < end) {
        p++;
        const char *e = memchr(p, '\n', (size_t)(end - p));
        if (!e) e = end;
        const char *col = memchr(p, ':', (size_t)(e - p));
        if (col && (size_t)(col - p) == nl) {
            char tmp[128];
            if (nl < sizeof tmp) {
                memcpy(tmp, p, nl);
                tmp[nl] = 0;
                if (ieq(tmp, name)) {
                    const char *v = col + 1;
                    while (v < e && (*v == ' ' || *v == '\t')) v++;
                    const char *ve = e;
                    while (ve > v && (ve[-1] == '\r' || ve[-1] == ' ' || ve[-1] == '\t')) ve--;
                    free(found);
                    found = sdupn(v, (size_t)(ve - v));
                }
            }
        }
        p = e < end ? e : NULL;
    }
    return found;
}

static int has_token(const char *v, const char *tok)
{
    if (!v) return 0;
    size_t tl = strlen(tok);
    const char *p = v;
    while (*p) {
        while (*p == ' ' || *p == ',' || *p == '\t') p++;
        const char *s = p;
        while (*p && *p != ',') p++;
        const char *e = p;
        while (e > s && (e[-1] == ' ' || e[-1] == '\t')) e--;
        if ((size_t)(e - s) == tl) {
            char tmp[64];
            if (tl < sizeof tmp) {
                memcpy(tmp, s, tl);
                tmp[tl] = 0;
                if (ieq(tmp, tok)) return 1;
            }
        }
    }
    return 0;
}

/* тіло: точно n байт / chunked / до кінця. 0 - гаразд. */
static int read_body(NxhConn *c, long long deadline, int chunked, long long clen, Buf *out, char *err)
{
    if (chunked) {
        for (;;) {
            /* рядок розміру */
            for (;;) {
                unsigned char *b = c->buf + c->pos;
                size_t n = c->len - c->pos;
                unsigned char *nlp = memchr(b, '\n', n);
                if (nlp) {
                    long long sz = 0;
                    size_t i = 0;
                    int any = 0;
                    /* розмір chunk понад 2 ГіБ - помилка (раніше sz*16 переповнювався: крах, аудит 2.3) */
                    while (b + i < nlp && hexv(b[i]) >= 0) {
                        sz = sz * 16 + hexv(b[i]); i++; any = 1;
                        if (sz > 0x7fffffffLL) { any = 0; break; }
                    }
                    if (!any) { snprintf(err, NXH_ERRLEN, "bad chunk"); return NXH_IO_ERR; }
                    c->pos += (size_t)(nlp - b) + 1;
                    if (sz == 0) {
                        /* трейлери до порожнього рядка */
                        for (;;) {
                            b = c->buf + c->pos;
                            n = c->len - c->pos;
                            nlp = memchr(b, '\n', n);
                            if (nlp) {
                                int empty = nlp == b || (nlp == b + 1 && b[0] == '\r');
                                c->pos += (size_t)(nlp - b) + 1;
                                if (empty) return 0;
                                continue;
                            }
                            int lm = left_ms(deadline);
                            if (!lm) return NXH_IO_TIMEOUT;
                            long r = nxh_conn_fill(c, lm, err);
                            if (r == 0) return 0;
                            if (r < 0) return (int)r;
                        }
                    }
                    /* дані + CRLF */
                    while ((long long)(c->len - c->pos) < sz + 2) {
                        int lm = left_ms(deadline);
                        if (!lm) return NXH_IO_TIMEOUT;
                        long r = nxh_conn_fill(c, lm, err);
                        if (r == 0) { snprintf(err, NXH_ERRLEN, "eof"); return NXH_IO_ERR; }
                        if (r < 0) return (int)r;
                    }
                    b_put(out, c->buf + c->pos, (size_t)sz);
                    c->pos += (size_t)sz + 2;
                    break;
                }
                int lm = left_ms(deadline);
                if (!lm) return NXH_IO_TIMEOUT;
                long r = nxh_conn_fill(c, lm, err);
                if (r == 0) { snprintf(err, NXH_ERRLEN, "eof"); return NXH_IO_ERR; }
                if (r < 0) return (int)r;
            }
        }
    }
    for (;;) {
        size_t have = c->len - c->pos;
        if (clen >= 0 && (long long)have >= clen - (long long)out->n) {
            size_t k = (size_t)(clen - (long long)out->n);
            b_put(out, c->buf + c->pos, k);
            c->pos += k;
            return 0;
        }
        b_put(out, c->buf + c->pos, have);
        c->pos += have;
        int lm = left_ms(deadline);
        if (!lm) return NXH_IO_TIMEOUT;
        long r = nxh_conn_fill(c, lm, err);
        if (r == 0) {
            if (clen < 0) return 0;
            snprintf(err, NXH_ERRLEN, "eof");
            return NXH_IO_ERR;
        }
        if (r < 0) return (int)r;
    }
}

static void timeout_msg(char *err, int timeout_s)
{
    snprintf(err, NXH_ERRLEN, "The request was canceled due to the configured HttpClient.Timeout of %d seconds elapsing.", timeout_s);
}

/* Один обмін (без переспрямувань). 0 - є відповідь, -1 - помилка (err). */
static int http_once(const NxhUrl *u, HReq *rq, long long deadline, HResp *rs, char *err)
{
    int https = !strcmp(u->scheme, "https");
    char oserr[NXH_ERRLEN];
    nxh_fd fd;
    int lm = left_ms(deadline);
    int rc = nxh_sock_connect(u->host, u->port, lm, &fd, oserr);
    if (rc == 2) { timeout_msg(err, rq->timeout_s); return -1; }
    if (rc != 0) {
        if (u->ipv6) snprintf(err, NXH_ERRLEN, "%.300s ([%.100s]:%d)", oserr, u->host, u->port);
        else snprintf(err, NXH_ERRLEN, "%.300s (%.100s:%d)", oserr, u->host, u->port);
        return -1;
    }
    NxhConn *c = nxh_conn_new(fd, left_ms(deadline));
    if (https) {
        if (nxh_tls_client(c, u->host, 1, oserr) != 0) {
            nxh_conn_free(c);
            if (!strncmp(oserr, "TLS недоступний", strlen("TLS недоступний"))) snprintf(err, NXH_ERRLEN, "%s", oserr);
            else snprintf(err, NXH_ERRLEN, "The SSL connection could not be established, see inner exception.");
            return -1;
        }
    }
    /* запит */
    Buf q = { 0 };
    b_fmt(&q, "%s ", rq->method);
    b_str(&q, u->target);
    b_str(&q, " HTTP/1.1\r\nHost: ");
    char *hp = nxh_url_hostport(u);
    const char *host_over = NULL;
    for (int i = 0; i < rq->nhdr; i++)
        if (ieq(rq->hdr[i].k, "Host")) host_over = rq->hdr[i].v;
    b_str(&q, host_over ? host_over : hp);
    free(hp);
    b_str(&q, "\r\n");
    for (int i = 0; i < rq->nhdr; i++) {
        if (ieq(rq->hdr[i].k, "Host")) continue;
        b_str(&q, rq->hdr[i].k);
        b_str(&q, ": ");
        b_str(&q, rq->hdr[i].v);
        b_str(&q, "\r\n");
    }
    size_t blen = rq->body ? strlen(rq->body) : 0;
    if (rq->body) {
        if (rq->ctype) b_fmt(&q, "Content-Type: %s\r\n", rq->ctype);
        for (int i = 0; i < rq->nchdr; i++) {
            b_str(&q, rq->chdr[i].k);
            b_str(&q, ": ");
            b_str(&q, rq->chdr[i].v);
            b_str(&q, "\r\n");
        }
        b_fmt(&q, "Content-Length: %zu\r\n", blen);
    }
    b_str(&q, "\r\n");
    if (rq->body) b_put(&q, rq->body, blen);
    c->timeout_ms = left_ms(deadline);
    rc = nxh_conn_write(c, q.p, q.n, oserr);
    free(q.p);
    if (rc != 0) {
        nxh_conn_free(c);
        if (rc == NXH_IO_TIMEOUT) timeout_msg(err, rq->timeout_s);
        else snprintf(err, NXH_ERRLEN, "An error occurred while sending the request.");
        return -1;
    }
    /* відповідь (1xx пропускаємо) */
    long hl;
    char *head = NULL;
    for (;;) {
        hl = read_head(c, deadline, oserr);
        if (hl <= 0) {
            nxh_conn_free(c);
            if (hl == NXH_IO_TIMEOUT) timeout_msg(err, rq->timeout_s);
            else if (hl == 0) snprintf(err, NXH_ERRLEN, "The response ended prematurely. (ResponseEnded)");
            else snprintf(err, NXH_ERRLEN, "An error occurred while sending the request.");
            return -1;
        }
        head = sdupn((const char *)c->buf + c->pos, (size_t)hl);
        c->pos += (size_t)hl;
        int st = 0;
        const char *sp = strchr(head, ' ');
        if (strncmp(head, "HTTP/", 5) != 0 || !sp) {
            free(head);
            nxh_conn_free(c);
            snprintf(err, NXH_ERRLEN, "The server returned an invalid or unrecognized response.");
            return -1;
        }
        st = atoi(sp + 1);
        if (st >= 100 && st < 200 && st != 101) {
            free(head);
            continue;
        }
        rs->status = st;
        const char *r = sp + 1;
        while (*r >= '0' && *r <= '9') r++;
        if (*r == ' ') r++;
        const char *re = strchr(r, '\r');
        if (!re) re = strchr(r, '\n');
        rs->reason = sdupn(r, re ? (size_t)(re - r) : strlen(r));
        break;
    }
    rs->ctype = find_header(head, (size_t)hl, "Content-Type");
    rs->location = find_header(head, (size_t)hl, "Location");
    char *te = find_header(head, (size_t)hl, "Transfer-Encoding");
    char *cl = find_header(head, (size_t)hl, "Content-Length");
    free(head);
    Buf body = { 0 };
    b_put(&body, "", 0);
    rc = 0;
    if (!(ieq(rq->method, "HEAD") || rs->status == 204 || rs->status == 304)) {
        int chunked = has_token(te, "chunked");
        long long clen = -1;
        if (!chunked && cl) clen = atoll(cl);
        rc = read_body(c, deadline, chunked, clen, &body, oserr);
    }
    free(te);
    free(cl);
    nxh_conn_free(c);
    if (rc != 0) {
        free(body.p);
        if (rc == NXH_IO_TIMEOUT) timeout_msg(err, rq->timeout_s);
        else snprintf(err, NXH_ERRLEN, "Error while copying content to a stream.");
        return -1;
    }
    rs->body = (unsigned char *)body.p;
    rs->blen = body.n;
    return 0;
}

/* URL з рядка за правилами HttpClient (Uri RelativeOrAbsolute). */
static int client_url(const char *s, NxhUrl *u, char *err)
{
    int rc = nxh_url_parse(s, u);
    if (rc == NXH_URL_EMPTY || rc == NXH_URL_RELATIVE) {
        snprintf(err, NXH_ERRLEN, "An invalid request URI was provided. Either the request URI must be an absolute URI or BaseAddress must be set.");
        return -1;
    }
    if (rc != NXH_URL_OK) {
        snprintf(err, NXH_ERRLEN, "%s", nxh_url_error(rc));
        return -1;
    }
    if (strcmp(u->scheme, "http") != 0 && strcmp(u->scheme, "https") != 0) {
        snprintf(err, NXH_ERRLEN, "The '%s' scheme is not supported.", u->scheme);
        nxh_url_free(u);
        return -1;
    }
    return 0;
}

/* відносна адреса Location -> абсолютна (RFC 3986 спрощено) */
static char *resolve_location(const NxhUrl *base, const char *loc)
{
    NxhUrl t;
    if (nxh_url_parse(loc, &t) == NXH_URL_OK && t.host) {
        nxh_url_free(&t);
        return sdup(loc);
    }
    Buf b = { 0 };
    b_fmt(&b, "%s://", base->scheme);
    if (base->ipv6) b_fmt(&b, "[%s]", base->host); else b_str(&b, base->host);
    b_fmt(&b, ":%d", base->port);
    if (loc[0] == '/' && loc[1] == '/') {
        b.n = 0;
        b_fmt(&b, "%s:%s", base->scheme, loc);
    } else if (loc[0] == '/') b_str(&b, loc);
    else if (loc[0] == '?') {
        const char *q = strchr(base->target, '?');
        b_put(&b, base->target, q ? (size_t)(q - base->target) : strlen(base->target));
        b_str(&b, loc);
    } else {
        const char *q = strchr(base->target, '?');
        size_t pl = q ? (size_t)(q - base->target) : strlen(base->target);
        size_t k = pl;
        while (k > 0 && base->target[k - 1] != '/') k--;
        b_put(&b, base->target, k);
        b_str(&b, loc);
    }
    return b.p;
}

/* Запит з переспрямуваннями (як HttpClientHandler: до 50; 301/302 POST ->
 * GET, 303 -> GET; з https на http не йде; Authorization не переносить). */
static int http_exchange(const char *url, HReq *rq, HResp *rs, char *err)
{
    NxhUrl u;
    if (client_url(url, &u, err) != 0) return -1;
    long long deadline = now_ms() + (long long)rq->timeout_s * 1000;
    for (int hop = 0;; hop++) {
        memset(rs, 0, sizeof *rs);
        if (http_once(&u, rq, deadline, rs, err) != 0) {
            nxh_url_free(&u);
            return -1;
        }
        int s = rs->status;
        int redir = (s == 300 || s == 301 || s == 302 || s == 303 || s == 307 || s == 308) && rs->location && hop < 50;
        if (!redir) break;
        char *next = resolve_location(&u, rs->location);
        NxhUrl nu;
        int ok = nxh_url_parse(next, &nu) == NXH_URL_OK && nu.host &&
                 (!strcmp(nu.scheme, "http") || !strcmp(nu.scheme, "https")) &&
                 !(strcmp(u.scheme, "https") == 0 && strcmp(nu.scheme, "http") == 0);
        free(next);
        if (!ok) {
            if (nu.host) nxh_url_free(&nu);
            break;
        }
        nxh_url_free(&u);
        u = nu;
        if (((s == 301 || s == 302) && ieq(rq->method, "POST")) || (s == 303 && !ieq(rq->method, "HEAD"))) {
            free(rq->method);
            rq->method = sdup("GET");
            free(rq->body);
            rq->body = NULL;
        }
        for (int i = 0; i < rq->nhdr; i++)
            if (ieq(rq->hdr[i].k, "Authorization")) {
                free(rq->hdr[i].k);
                free(rq->hdr[i].v);
                rq->hdr[i] = rq->hdr[--rq->nhdr];
                i--;
            }
        resp_free(rs);
    }
    nxh_url_free(&u);
    return 0;
}

/* ReadAsStringAsync: кодування з charset (типово UTF-8), BOM прибирається */
static char *body_string(const HResp *rs)
{
    const unsigned char *b = rs->body;
    size_t n = rs->blen;
    int latin1 = 0;
    if (rs->ctype) {
        const char *cs = strstr(rs->ctype, "charset=");
        if (!cs) cs = strstr(rs->ctype, "CHARSET=");
        if (cs) {
            cs += 8;
            if (*cs == '"') cs++;
            char nm[32];
            size_t k = 0;
            while (cs[k] && cs[k] != ';' && cs[k] != '"' && cs[k] != ' ' && k < sizeof nm - 1) { nm[k] = cs[k]; k++; }
            nm[k] = 0;
            if (ieq(nm, "iso-8859-1") || ieq(nm, "latin1") || ieq(nm, "us-ascii") || ieq(nm, "ascii")) latin1 = 1;
        }
    }
    if (n >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) {
        b += 3;
        n -= 3;
        latin1 = 0;
    }
    if (latin1) {
        Buf o = { 0 };
        b_put(&o, "", 0);
        for (size_t i = 0; i < n; i++) {
            if (b[i] < 0x80) b_put(&o, b + i, 1);
            else {
                unsigned char t[2] = { (unsigned char)(0xC0 | (b[i] >> 6)), (unsigned char)(0x80 | (b[i] & 0x3F)) };
                b_put(&o, t, 2);
            }
        }
        return o.p;
    }
    return nxh_net_utf8_fix(b, n);
}

static void req_free(HReq *rq)
{
    free(rq->method);
    free(rq->body);
    free(rq->ctype);
    for (int i = 0; i < rq->nhdr; i++) { free(rq->hdr[i].k); free(rq->hdr[i].v); }
    for (int i = 0; i < rq->nchdr; i++) { free(rq->chdr[i].k); free(rq->chdr[i].v); }
    free(rq->hdr);
    free(rq->chdr);
}

/* args[0].ToString()! - null дає NullReferenceException */
static int url_arg(NyxVM *vm, NyxVal v, char **out)
{
    if (nyx_type(v) == NYX_T_NULL) return nyx_raise(vm, "Object reference not set to an instance of an object.");
    *out = nxh_net_tostr(vm, v);
    return NYX_OK;
}

NXH_FN(n_httpGet)
{
    (void)ud;
    NXH_NEED(1);
    char *url = NULL;
    if (url_arg(vm, argv[0], &url) != NYX_OK) return NYX_ERR_RUNTIME;
    HReq rq;
    memset(&rq, 0, sizeof rq);
    rq.method = sdup("GET");
    rq.timeout_s = 100;
    HResp rs;
    char err[NXH_ERRLEN];
    int rc = http_exchange(url, &rq, &rs, err);
    free(url);
    req_free(&rq);
    if (rc != 0) return nyx_raise(vm, err);
    if (rs.status < 200 || rs.status > 299) {
        if (rs.reason[0]) snprintf(err, sizeof err, "Response status code does not indicate success: %d (%s).", rs.status, rs.reason);
        else snprintf(err, sizeof err, "Response status code does not indicate success: %d.", rs.status);
        resp_free(&rs);
        return nyx_raise(vm, err);
    }
    char *s = body_string(&rs);
    *ret = nyx_string(vm, s);
    free(s);
    resp_free(&rs);
    return NYX_OK;
}

NXH_FN(n_httpPost)
{
    (void)ud;
    NXH_NEED(1);
    char *url = NULL;
    if (url_arg(vm, argv[0], &url) != NYX_OK) return NYX_ERR_RUNTIME;
    HReq rq;
    memset(&rq, 0, sizeof rq);
    rq.method = sdup("POST");
    rq.body = argc > 1 ? nxh_net_tostr(vm, argv[1]) : sdup("");
    rq.ctype = sdup("application/json; charset=utf-8");
    rq.timeout_s = 100;
    HResp rs;
    char err[NXH_ERRLEN];
    int rc = http_exchange(url, &rq, &rs, err);
    free(url);
    req_free(&rq);
    if (rc != 0) return nyx_raise(vm, err);
    char *s = body_string(&rs);
    *ret = nyx_string(vm, s);
    free(s);
    resp_free(&rs);
    return NYX_OK;
}

/* new HttpMethod(method): токен RFC 7230 */
static int valid_method(const char *m)
{
    for (const char *p = m; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (!(unreserved(c) || strchr("!#$%&'*+^`|", c))) return 0;
    }
    return 1;
}

static int valid_header_name(const char *k)
{
    if (!*k) return 0;
    return valid_method(k);
}

static int is_content_header(const char *k)
{
    static const char *names[] = { "Allow", "Content-Disposition", "Content-Encoding", "Content-Language",
                                   "Content-Length", "Content-Location", "Content-MD5", "Content-Range",
                                   "Content-Type", "Expires", "Last-Modified", NULL };
    for (int i = 0; names[i]; i++)
        if (ieq(k, names[i])) return 1;
    return 0;
}

static void kv_add(KV **a, int *n, const char *k, const char *v)
{
    *a = realloc(*a, (size_t)(*n + 1) * sizeof(KV));
    (*a)[*n].k = sdup(k);
    (*a)[*n].v = sdup(v);
    (*n)++;
}

NXH_FN(n_httpRequest)
{
    (void)ud;
    NXH_NEED(1);
    char *url = NULL;
    if (url_arg(vm, argv[0], &url) != NYX_OK) return NYX_ERR_RUNTIME;
    HReq rq;
    memset(&rq, 0, sizeof rq);
    rq.timeout_s = 100;
    if (argc > 1 && nyx_type(argv[1]) != NYX_T_NULL) {
        char *m = nxh_net_tostr(vm, argv[1]);
        for (char *p = m; *p; p++)
            if (*p >= 'a' && *p <= 'z') *p = (char)(*p - 32);
        rq.method = m;
    } else rq.method = sdup("GET");
    char *body = argc > 2 ? nxh_net_tostr(vm, argv[2]) : sdup("");
    int blank = 1;
    for (const char *p = rq.method; *p; p++)
        if (!(*p == ' ' || (*p >= 9 && *p <= 13))) blank = 0;
    if (blank) {
        free(url); free(body); req_free(&rq);
        return nyx_raise(vm, "The value cannot be an empty string or composed entirely of whitespace. (Parameter 'method')");
    }
    if (!valid_method(rq.method)) {
        free(url); free(body); req_free(&rq);
        return nyx_raise(vm, "The format of the HTTP method is invalid.");
    }
    if (body[0]) {
        rq.body = body;
        rq.ctype = sdup("application/json; charset=utf-8");
    } else free(body);
    if (argc > 3 && nyx_type(argv[3]) == NYX_T_MAP) {
        NyxVal keys = nyx_map_keys(vm, argv[3]);
        int nk = nyx_array_len(keys);
        for (int i = 0; i < nk; i++) {
            NyxVal kv = nyx_array_get(keys, i), val = nyx_null();
            char *k = nxh_net_tostr(vm, kv);
            nyx_field_get(vm, argv[3], k, &val);
            char *v = nxh_net_tostr(vm, val);
            if (ieq(k, "Content-Type")) {
                /* свій Content-Type замінює типовий (лише якщо є вміст) */
                if (rq.body) { free(rq.ctype); rq.ctype = sdup(v); }
            } else if (valid_header_name(k)) {
                if (!is_content_header(k)) kv_add(&rq.hdr, &rq.nhdr, k, v);
                else if (rq.body && !ieq(k, "Content-Length")) kv_add(&rq.chdr, &rq.nchdr, k, v);
            }
            free(k);
            free(v);
        }
    }
    HResp rs;
    char err[NXH_ERRLEN];
    int rc = http_exchange(url, &rq, &rs, err);
    free(url);
    req_free(&rq);
    if (rc != 0) return nyx_raise(vm, err);
    char *s = body_string(&rs);
    NyxVal m = nyx_map_new(vm);
    nyx_field_set(vm, m, "status", nyx_number(rs.status));
    nyx_field_set(vm, m, "body", nyx_string(vm, s));
    free(s);
    resp_free(&rs);
    *ret = m;
    return NYX_OK;
}

NXH_FN(n_urlStatus)
{
    (void)ud;
    *ret = nyx_number(-1);
    if (argc < 1 || nyx_type(argv[0]) == NYX_T_NULL) return NYX_OK;   /* catch у C# - усе дає -1 */
    char *url = nxh_net_tostr(vm, argv[0]);
    HReq rq;
    memset(&rq, 0, sizeof rq);
    rq.method = sdup("GET");
    rq.timeout_s = 5;
    HResp rs;
    char err[NXH_ERRLEN];
    int rc = http_exchange(url, &rq, &rs, err);
    free(url);
    req_free(&rq);
    if (rc == 0) {
        *ret = nyx_number(rs.status);
        resp_free(&rs);
    }
    return NYX_OK;
}

/* ======================= Сервер ======================= */
typedef struct SReq {
    char *method, *target;
    int v10;              /* HTTP/1.0 (або без версії) */
    KV *h;
    int nh;
    unsigned char *body;
    size_t blen;
} SReq;

typedef struct SConn {
    NxhConn *c;
    int reuses;
    int sent_continue;
} SConn;

typedef struct Server {
    NyxVM *vm;
    NyxVal handler, ws_handler;
    int has_ws;
    int pins[2];
    char *host;           /* "localhost", "+" або як у NX_HTTP_HOST */
    nxh_fd lfd[8];
    int nl;
    SConn *conns;
    int nconns, cap;
#ifndef _WIN32
    pid_t *kids;
    int nkids, kcap;
#endif
} Server;

static void sreq_free(SReq *r)
{
    free(r->method);
    free(r->target);
    for (int i = 0; i < r->nh; i++) { free(r->h[i].k); free(r->h[i].v); }
    free(r->h);
    free(r->body);
    memset(r, 0, sizeof *r);
}

static const char *sreq_header(const SReq *r, const char *name)
{
    for (int i = 0; i < r->nh; i++)
        if (ieq(r->h[i].k, name)) return r->h[i].v;
    return NULL;
}

static void host_println(NyxVM *vm, const char *s)
{
    nxh_flush(vm);
    fputs(s, stdout);
    fputs(NL, stdout);
    fflush(stdout);
}

/* Відповідь із заголовками HttpListener. 1 - з'єднання закрити. */
static int srv_respond(SConn *sc, const SReq *rq, int code, const char *ctype, const char *body, size_t blen, int head)
{
    int keep;
    const char *conn = rq ? sreq_header(rq, "Connection") : NULL;
    int v10 = rq ? rq->v10 : 1;
    if (v10) keep = has_token(conn, "keep-alive");
    else keep = !has_token(conn, "close");
    int close_it = code == 400 || code == 408 || code == 411 || code == 413 || code == 414 || code == 500 ||
                   code == 503 || !keep || sc->reuses >= 100;
    char date[40];
    nxh_http_date(date);
    Buf b = { 0 };
    b_fmt(&b, "HTTP/1.1 %d %s\r\n", code, nxh_http_reason(code));
    if (ctype) b_fmt(&b, "Content-Type: %s\r\n", ctype);
    b_fmt(&b, "Server: Microsoft-NetCore/2.0\r\nDate: %s\r\nContent-Length: %zu\r\n", date, blen);
    if (close_it) b_str(&b, "Connection: close\r\n");
    if (v10) {
        b_str(&b, "Keep-Alive: true\r\n");
        if (!close_it) b_str(&b, "Connection: keep-alive\r\n");
    }
    b_str(&b, "\r\n");
    if (!head) b_put(&b, body, blen);
    char err[NXH_ERRLEN];
    sc->c->timeout_ms = 30000;
    int rc = nxh_conn_write(sc->c, b.p, b.n, err);
    free(b.p);
    sc->reuses++;
    return close_it || rc != 0;
}

/* сторінка помилки HttpListener: "<h1>Опис (деталі)</h1>" */
static int srv_error_page(SConn *sc, const SReq *rq, int code, const char *detail)
{
    char body[256];
    if (*detail) snprintf(body, sizeof body, "<h1>%s (%s)</h1>", nxh_http_reason(code), detail);
    else snprintf(body, sizeof body, "<h1>%s</h1>", nxh_http_reason(code));
    return srv_respond(sc, rq, code, "text/html", body, strlen(body), 0);
}

/* Розбір запиту з буфера. 1 - повний (r заповнено, байти спожито),
 * 0 - ще не весь, -1 - помилка (detail/код у *ecode). */
static int srv_parse(SConn *sc, SReq *r, int *ecode, const char **edetail)
{
    NxhConn *c = sc->c;
    memset(r, 0, sizeof *r);
    unsigned char *b = c->buf + c->pos;
    size_t n = c->len - c->pos;
    /* порожні рядки перед запитом пропускаються */
    size_t skip = 0;
    while (skip < n && (b[skip] == '\r' || b[skip] == '\n')) skip++;
    b += skip;
    n -= skip;
    size_t hl = 0;
    for (size_t i = 0; i + 3 < n; i++)
        if (b[i] == '\r' && b[i + 1] == '\n' && b[i + 2] == '\r' && b[i + 3] == '\n') { hl = i + 4; break; }
    if (!hl) {
        if (n > 64 * 1024) { *ecode = 400; *edetail = "Header too large"; return -1; }
        return 0;
    }
    memset(r, 0, sizeof *r);
    /* рядок запиту */
    const char *ln = (const char *)b;
    const char *le = memchr(ln, '\r', hl);
    const char *s1 = memchr(ln, ' ', (size_t)(le - ln));
    const char *s2 = s1 ? memchr(s1 + 1, ' ', (size_t)(le - s1 - 1)) : NULL;
    if (!s1 || !s2 || memchr(s2 + 1, ' ', (size_t)(le - s2 - 1))) {
        r->v10 = 1;
        *ecode = 400;
        *edetail = "Invalid request line (parts).";
        c->pos += skip + hl;
        return -1;
    }
    r->method = sdupn(ln, (size_t)(s1 - ln));
    r->target = sdupn(s1 + 1, (size_t)(s2 - s1 - 1));
    char ver[16];
    size_t vl = (size_t)(le - s2 - 1);
    snprintf(ver, sizeof ver, "%.*s", (int)(vl < 15 ? vl : 15), s2 + 1);
    r->v10 = strcmp(ver, "HTTP/1.1") != 0;
    if (strncmp(ver, "HTTP/1.", 7) != 0) {
        *ecode = 400;
        *edetail = "Invalid request line (version).";
        c->pos += skip + hl;
        return -1;
    }
    /* заголовки: повтор - останнє значення, ім'я - як уперше */
    const char *p = le + 2;
    const char *end = (const char *)b + hl - 2;
    while (p < end) {
        const char *e = memchr(p, '\r', (size_t)(end - p));
        if (!e) e = end;
        const char *col = memchr(p, ':', (size_t)(e - p));
        if (col && col > p) {
            const char *v = col + 1;
            while (v < e && (*v == ' ' || *v == '\t')) v++;
            const char *ve = e;
            while (ve > v && (ve[-1] == ' ' || ve[-1] == '\t')) ve--;
            char *k = sdupn(p, (size_t)(col - p));
            int found = 0;
            for (int i = 0; i < r->nh; i++)
                if (ieq(r->h[i].k, k)) {
                    free(r->h[i].v);
                    r->h[i].v = sdupn(v, (size_t)(ve - v));
                    found = 1;
                    break;
                }
            if (!found) {
                r->h = realloc(r->h, (size_t)(r->nh + 1) * sizeof(KV));
                r->h[r->nh].k = k;
                r->h[r->nh].v = sdupn(v, (size_t)(ve - v));
                r->nh++;
            } else free(k);
        }
        p = e + 2;
    }
    /* тіло */
    const char *te = sreq_header(r, "Transfer-Encoding");
    const char *cl = sreq_header(r, "Content-Length");
    size_t have = n - hl;
    const unsigned char *bp = b + hl;
    if (te && has_token(te, "chunked")) {
        Buf body = { 0 };
        b_put(&body, "", 0);
        size_t i = 0;
        for (;;) {
            const unsigned char *nlp = memchr(bp + i, '\n', have - i);
            if (!nlp) goto incomplete_body;
            long long sz = 0;
            size_t k = i;
            int huge = 0;
            while (bp + k < nlp && hexv(bp[k]) >= 0) {
                sz = sz * 16 + hexv(bp[k]); k++;
                if (sz > 0x7fffffffLL) { huge = 1; break; }   /* переповнення sz - крах (аудит 2.3) */
            }
            if (huge) {
                free(body.p);
                *ecode = 400;
                *edetail = "Bad chunk size";
                c->pos += skip + hl;
                return -1;
            }
            i = (size_t)(nlp - bp) + 1;
            if (sz == 0) {
                for (;;) {
                    nlp = memchr(bp + i, '\n', have - i);
                    if (!nlp) goto incomplete_body;
                    int empty = nlp == bp + i || (nlp == bp + i + 1 && bp[i] == '\r');
                    i = (size_t)(nlp - bp) + 1;
                    if (empty) break;
                }
                break;
            }
            if ((long long)(have - i) < sz + 2) goto incomplete_body;
            b_put(&body, bp + i, (size_t)sz);
            i += (size_t)sz + 2;
        }
        r->body = (unsigned char *)body.p;
        r->blen = body.n;
        c->pos += skip + hl + i;
        return 1;
    incomplete_body:
        free(body.p);
        goto need_more;
    } else if (cl) {
        long long len = atoll(cl);
        if (len < 0) len = 0;
        if ((long long)have < len) goto need_more;
        r->body = malloc((size_t)len + 1);
        memcpy(r->body, bp, (size_t)len);
        r->blen = (size_t)len;
        c->pos += skip + hl + (size_t)len;
        return 1;
    } else if (!strcmp(r->method, "POST") || !strcmp(r->method, "PUT")) {
        *ecode = 411;
        *edetail = "";
        c->pos += skip + hl;
        return -1;
    }
    c->pos += skip + hl;
    return 1;
need_more:
    {
        /* Expect: 100-continue - відповісти раз, поки тіла ще нема */
        const char *ex = sreq_header(r, "Expect");
        if (ex && ieq(ex, "100-continue") && !sc->sent_continue) {
            char err[NXH_ERRLEN];
            sc->sent_continue = 1;
            nxh_conn_write(c, "HTTP/1.1 100 Continue\r\n\r\n", 25, err);
        }
    }
    sreq_free(r);
    return 0;
}

/* мапа запиту {path, method, body, query, headers} */
static NyxVal request_map(NyxVM *vm, const SReq *r)
{
    const char *t = r->target;
    /* абсолютна форма "http://host/шлях" */
    if (!strncmp(t, "http://", 7) || !strncmp(t, "https://", 8)) {
        const char *s = strstr(t, "://") + 3;
        const char *sl = strchr(s, '/');
        t = sl ? sl : "/";
    }
    size_t tn = strlen(t);
    const char *hash = memchr(t, '#', tn);
    if (hash) tn = (size_t)(hash - t);
    const char *q = memchr(t, '?', tn);
    size_t pn = q ? (size_t)(q - t) : tn;
    char *path = nxh_norm_path(t, pn);
    char *query = q ? escape_part(q + 1, tn - pn - 1, 1, 0, 0) : sdup("");
    /* тіло: UTF-8 (ContentEncoding типово), BOM прибирає StreamReader */
    const unsigned char *bb = r->body;
    size_t bl = r->blen;
    if (bl >= 3 && bb[0] == 0xEF && bb[1] == 0xBB && bb[2] == 0xBF) { bb += 3; bl -= 3; }
    char *body = nxh_net_utf8_fix(bb ? bb : (const unsigned char *)"", bl);
    NyxVal hm = nyx_map_new(vm);
    for (int i = 0; i < r->nh; i++) {
        char *k = nxh_net_utf8_fix((const unsigned char *)r->h[i].k, strlen(r->h[i].k));
        char *v = nxh_net_utf8_fix((const unsigned char *)r->h[i].v, strlen(r->h[i].v));
        nyx_field_set(vm, hm, k, nyx_string(vm, v));
        free(k);
        free(v);
    }
    NyxVal m = nyx_map_new(vm);
    nyx_field_set(vm, m, "path", nyx_string(vm, path));
    nyx_field_set(vm, m, "method", nyx_string(vm, r->method));
    nyx_field_set(vm, m, "body", nyx_string(vm, body));
    nyx_field_set(vm, m, "query", nyx_string(vm, query));
    nyx_field_set(vm, m, "headers", hm);
    free(path);
    free(query);
    free(body);
    return m;
}

static void srv_drop_conn(Server *s, int i)
{
    nxh_conn_free(s->conns[i].c);
    s->conns[i] = s->conns[--s->nconns];
}

/* exit(n) з обробника - завершити процес, як у C# */
static void check_exit(NyxVM *vm)
{
    int code = nyx_exit_code(vm);
    if (code >= 0) {
        nxh_flush(vm);
        exit(code);
    }
}

static int is_ws_request(const SReq *r)
{
    const char *c = sreq_header(r, "Connection"), *u = sreq_header(r, "Upgrade");
    if (!c || !*c || !u || !*u) return 0;
    return has_token(c, "Upgrade") && has_token(u, "websocket");
}

static void ws_error_line(NyxVM *vm)
{
    char *e = nxh_script_error(vm, 0);
    Buf b = { 0 };
    b_str(&b, "[Nx] wsHandler завершився з помилкою: ");
    b_str(&b, e);
    host_println(vm, b.p);
    free(b.p);
    free(e);
}

/* обробник WebSocket-з'єднання на місці (дочірній процес або без потоків) */
static void run_ws_handler(Server *s, NxhConn *c, NyxVal req)
{
    NyxVal ws = nxh_ws_server_object(s->vm, c);
    NyxVal args[2] = { ws, req };
    if (nyx_call_value(s->vm, s->ws_handler, 2, args, NULL) != NYX_OK) {
        check_exit(s->vm);
        ws_error_line(s->vm);
    }
    nxh_ws_server_finish(s->vm, ws);
    nxh_flush(s->vm);
}

/* ---------- wsHandler у потоці (як AcceptWebSocket у C#) ---------- */
static void (*g_worker_init)(NyxVM *vm);   /* задається раз до запуску, далі лише читається */

void nxh_net_set_worker_init(void (*init)(NyxVM *vm)) { g_worker_init = init; }

typedef struct WsJob {
    NxhConn *c;
    unsigned char *prog;
    size_t prog_len;
    NyxPack *globals, *fn, *req;
} WsJob;

static void ws_job_free(WsJob *j)
{
    if (j->c) nxh_conn_free(j->c);
    nyx_bytes_free(j->prog);
    nyx_pack_free(j->globals);
    nyx_pack_free(j->fn);
    nyx_pack_free(j->req);
    free(j);
}

static void ws_job_run(WsJob *j)
{
    NyxVM *vm = nyx_new();
    nyx_allow(vm, NYX_ALLOW_ALL);
    g_worker_init(vm);
    NyxVal fn = nyx_null(), req = nyx_null();
    int rc = nyx_load_bytes(vm, j->prog, j->prog_len);
    if (rc == NYX_OK) rc = nyx_ready(vm);
    if (rc == NYX_OK) rc = nyx_unpack_globals(vm, j->globals, 1);
    if (rc == NYX_OK) rc = nyx_unpack(vm, j->fn, 1, &fn);
    if (rc == NYX_OK) rc = nyx_unpack(vm, j->req, 1, &req);
    if (rc == NYX_OK) {
        nyx_pin(vm, fn);
        nyx_pin(vm, req);
        NyxVal ws = nxh_ws_server_object(vm, j->c);
        j->c = NULL;   /* тепер належить об'єкту ws */
        nyx_pin(vm, ws);
        NyxVal args[2] = { ws, req };
        rc = nyx_call_value(vm, fn, 2, args, NULL);
        if (rc != NYX_OK) {
            int code = nyx_exit_code(vm);
            if (code >= 0) {   /* exit(n) - кінець процесу, як Environment.Exit */
                nxh_flush(vm);
                exit(code);
            }
        }
        if (rc != NYX_OK) ws_error_line(vm);
        nxh_ws_server_finish(vm, ws);
    } else ws_error_line(vm);
    nxh_flush(vm);
    nyx_free(vm);   /* finalize закриває з'єднання */
    ws_job_free(j);
}

#ifdef _WIN32
static DWORD WINAPI ws_thread(LPVOID p) { ws_job_run(p); return 0; }
#else
static void *ws_thread(void *p) { ws_job_run(p); return NULL; }
#endif

/* 1 - потік запущено (з'єднання передано), 0 - ні */
static int ws_spawn_thread(Server *s, NxhConn *c, NyxVal req)
{
    WsJob *j = calloc(1, sizeof *j);
    j->fn = nyx_pack(s->vm, s->ws_handler);
    j->req = j->fn ? nyx_pack(s->vm, req) : NULL;
    j->globals = j->req ? nyx_pack_globals(s->vm) : NULL;
    j->prog = j->globals ? nyx_program_bytes(s->vm, &j->prog_len) : NULL;
    if (!j->prog) {
        ws_error_line(s->vm);   /* текст - з nyx_error пакування */
        ws_job_free(j);
        return 0;
    }
    j->c = c;
    nxh_flush(s->vm);
#ifdef _WIN32
    HANDLE h = CreateThread(NULL, (SIZE_T)8 << 20, ws_thread, j, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (h) { CloseHandle(h); return 1; }
#else
    pthread_t th;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, (size_t)8 << 20);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    int ok = pthread_create(&th, &at, ws_thread, j) == 0;
    pthread_attr_destroy(&at);
    if (ok) return 1;
#endif
    j->c = NULL;
    ws_job_free(j);
    return 0;
}

/* Upgrade: websocket. 1 - з'єднання забрано (у s->conns його вже нема). */
static int srv_websocket(Server *s, int ci, SReq *r)
{
    SConn *sc = &s->conns[ci];
    const char *ver = sreq_header(r, "Sec-WebSocket-Version");
    const char *key = sreq_header(r, "Sec-WebSocket-Key");
    const char *bad = NULL;
    char msg[300];
    if (!ver || !*ver) bad = "The ValidateWebSocketHeaders operation was called on an incoming WebSocket request without required 'Sec-WebSocket-Version' header. ";
    else if (strcmp(ver, "13") != 0) {
        snprintf(msg, sizeof msg, "The ValidateWebSocketHeaders operation was called on an incoming request with WebSocket version '%s', expected '13'. ", ver);
        bad = msg;
    } else if (!key || !*key) bad = "The ValidateWebSocketHeaders operation was called on an incoming WebSocket request without required 'Sec-WebSocket-Key' header. ";
    if (bad) {
        /* як у C#: 500, тіло без Content-Type, chunked, з'єднання закрито */
        char date[40];
        nxh_http_date(date);
        Buf b = { 0 };
        size_t bl = strlen("WebSocket handshake failed: ") + strlen(bad);
        b_fmt(&b, "HTTP/1.1 500 Internal Server Error\r\nServer: Microsoft-NetCore/2.0\r\nDate: %s\r\n"
                  "Connection: close\r\nTransfer-Encoding: chunked\r\n\r\n%zx\r\nWebSocket handshake failed: ", date, bl);
        b_str(&b, bad);
        b_str(&b, "\r\n0\r\n\r\n");
        char err[NXH_ERRLEN];
        nxh_conn_write(sc->c, b.p, b.n, err);
        free(b.p);
        srv_drop_conn(s, ci);
        return 1;
    }
    char acc[29];
    nxh_ws_accept_key(key, acc);
    char resp[256];
    snprintf(resp, sizeof resp, "HTTP/1.1 101 Switching Protocols\r\nConnection: Upgrade\r\nUpgrade: websocket\r\n"
                                "Sec-WebSocket-Accept: %s\r\n\r\n", acc);
    char err[NXH_ERRLEN];
    if (nxh_conn_write(sc->c, resp, strlen(resp), err) != 0) {
        srv_drop_conn(s, ci);
        return 1;
    }
    NxhConn *c = sc->c;
    s->conns[ci] = s->conns[--s->nconns];   /* з'єднання тепер належить ws */
    NyxVal req = request_map(s->vm, r);
    if (g_worker_init) {
        if (ws_spawn_thread(s, c, req)) return 1;
        nxh_conn_free(c);   /* пакування не вдалося - помилку вже надруковано */
        return 1;
    }
#ifndef _WIN32
    nxh_flush(s->vm);
    fflush(stderr);
    pid_t pid = fork();
    if (pid == 0) {
        /* дочірній: лише це з'єднання */
        for (int i = 0; i < s->nl; i++) nxh_sock_close(s->lfd[i]);
        for (int i = 0; i < s->nconns; i++) nxh_sock_close(s->conns[i].c->fd);
        run_ws_handler(s, c, req);
        fflush(stdout);
        _exit(0);
    }
    if (pid > 0) {
        if (s->nkids == s->kcap) {
            s->kcap = s->kcap ? s->kcap * 2 : 8;
            s->kids = realloc(s->kids, (size_t)s->kcap * sizeof(pid_t));
        }
        s->kids[s->nkids++] = pid;
        /* копію з'єднання в батьківському процесі закриваємо без TLS-сповіщення */
        nxh_sock_close(c->fd);
        free(c->buf);
        free(c);
        return 1;
    }
    /* fork не вдався - на місці */
#endif
    run_ws_handler(s, c, req);
    return 1;
}

/* Повний запит. 1 - з'єднання закрито/забрано, 0 - живе далі,
 * -2 - помилка, що виходить зі httpServer (текст у vm). */
static int srv_request(Server *s, int ci, SReq *r)
{
    SConn *sc = &s->conns[ci];
    const char *host = sreq_header(r, "Host");
    if (!host) {
        int cl = r->v10 ? srv_error_page(sc, r, 404, "Not Found") : srv_error_page(sc, r, 400, "Invalid host name");
        if (cl) srv_drop_conn(s, ci);
        return cl;
    }
    if (strcmp(s->host, "+") != 0) {
        char hn[256];
        size_t k = 0;
        const char *h = host;
        if (*h == '[') {
            h++;
            while (*h && *h != ']' && k < sizeof hn - 1) hn[k++] = *h++;
        } else
            while (*h && *h != ':' && k < sizeof hn - 1) hn[k++] = *h++;
        hn[k] = 0;
        if (!ieq(hn, s->host)) {
            int cl = srv_error_page(sc, r, 404, "Not Found");
            if (cl) srv_drop_conn(s, ci);
            return cl;
        }
    }
    if (s->has_ws && is_ws_request(r)) return srv_websocket(s, ci, r);
    NyxVM *vm = s->vm;
    NyxVal req = request_map(vm, r);
    NyxVal res = nyx_null();
    int status = 200;
    char *body = NULL;
    char *ctype = sdup("text/html; charset=utf-8");
    if (nyx_call_value(vm, s->handler, 1, &req, &res) != NYX_OK) {
        check_exit(vm);
        char *e = nxh_script_error(vm, 1);
        Buf b = { 0 };
        b_str(&b, "Internal Server Error: ");
        b_str(&b, e);
        free(e);
        body = b.p;
        status = 500;
    } else if (nyx_type(res) == NYX_T_MAP) {
        NyxVal v;
        if (nyx_field_get(vm, res, "status", &v)) {
            if (nxh_int32(vm, v, &status) != NYX_OK) {
                free(ctype);
                return -2;
            }
        }
        body = nyx_field_get(vm, res, "body", &v) ? nxh_net_tostr(vm, v) : sdup("");
        if (nyx_field_get(vm, res, "contentType", &v) && nyx_type(v) != NYX_T_NULL) {
            free(ctype);
            ctype = nxh_net_tostr(vm, v);
        }
    } else body = nxh_net_tostr(vm, res);
    nxh_flush(vm);
    if (status < 100 || status > 999) {
        free(body);
        free(ctype);
        nyx_raise(vm, "The status code must be exactly three digits.");
        return -2;
    }
    /* HttpListener надсилає тіло й на HEAD */
    int cl = srv_respond(sc, r, status, ctype, body, strlen(body), 0);
    free(body);
    free(ctype);
    if (cl) srv_drop_conn(s, ci);
    return cl;
}

static int srv_listen(Server *s, int port, char *err)
{
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    char ps[16];
    snprintf(ps, sizeof ps, "%d", port);
    const char *node;
    if (!strcmp(s->host, "+")) {
        hints.ai_family = AF_INET;
        hints.ai_flags = AI_PASSIVE;
        node = NULL;
    } else if (!strcmp(s->host, "localhost")) {
        hints.ai_family = AF_INET;
        node = "127.0.0.1";
    } else {
        hints.ai_family = AF_UNSPEC;
        node = s->host;
    }
    int rc = getaddrinfo(node, ps, &hints, &res);
    if (rc != 0 || !res) {
#ifdef _WIN32
        nxh_sock_errtext(rc ? rc : WSAHOST_NOT_FOUND, err, NXH_ERRLEN);
#else
        snprintf(err, NXH_ERRLEN, "%s", gai_strerror(rc));
#endif
        return -1;
    }
    int ok = 0;
    for (struct addrinfo *a = res; a && s->nl < 8; a = a->ai_next) {
        nxh_fd fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (fd == NXH_BADFD) continue;
        int one = 1;
#ifdef _WIN32
        setsockopt(fd, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&one, sizeof one);
#else
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&one, sizeof one);
#endif
        if (bind(fd, a->ai_addr, (int)a->ai_addrlen) != 0 || listen(fd, 128) != 0) {
            nxh_sock_errtext(nxh_sock_lasterr(), err, NXH_ERRLEN);
            nxh_sock_close(fd);
            continue;
        }
        nxh_sock_nonblock(fd);
        s->lfd[s->nl++] = fd;
        ok = 1;
    }
    freeaddrinfo(res);
    return ok ? 0 : -1;
}

static void srv_close_all(Server *s)
{
    nyx_unpin(s->vm, s->pins[0]);
    if (s->pins[1] >= 0) nyx_unpin(s->vm, s->pins[1]);
    for (int i = 0; i < s->nl; i++) nxh_sock_close(s->lfd[i]);
    for (int i = 0; i < s->nconns; i++) nxh_conn_free(s->conns[i].c);
    free(s->conns);
    free(s->host);
#ifndef _WIN32
    free(s->kids);
#endif
}

NXH_FN(n_httpServer)
{
    (void)ud; (void)ret;
    NXH_NEED(2);
    Server s;
    memset(&s, 0, sizeof s);
    s.vm = vm;
    int port;
    if (nxh_int32(vm, argv[0], &port) != NYX_OK) return NYX_ERR_RUNTIME;
    if (nyx_type(argv[1]) != NYX_T_FUNCTION) {
        if (nyx_type(argv[1]) == NYX_T_NULL) return nyx_raise(vm, "Object reference not set to an instance of an object.");
        return nxh_raisef(vm, "Unable to cast object of type '%s' to type 'NyxilumLang.Runtime.NxFunctionRef'.",
                          nxh_net_typename(argv[1]));
    }
    /* закріплені: сервер живе довше за звичайний виклик C-функції */
    s.handler = argv[1];
    s.pins[0] = nyx_pin(vm, s.handler);
    s.has_ws = argc > 2 && nyx_type(argv[2]) == NYX_T_FUNCTION;
    s.pins[1] = -1;
    if (s.has_ws) {
        s.ws_handler = argv[2];
        s.pins[1] = nyx_pin(vm, s.ws_handler);
    }
    char *env = nxh_getenv("NX_HTTP_HOST");
    int blank = 1;
    if (env)
        for (const char *p = env; *p; p++)
            if (!(*p == ' ' || (*p >= 9 && *p <= 13))) blank = 0;
    if (blank) s.host = sdup("localhost");
    else if (!strcmp(env, "0.0.0.0") || !strcmp(env, "*") || !strcmp(env, "+")) s.host = sdup("+");
    else {
        const char *a = env;
        while (*a == ' ' || (*a >= 9 && *a <= 13)) a++;
        size_t n = strlen(a);
        while (n > 0 && (a[n - 1] == ' ' || (a[n - 1] >= 9 && a[n - 1] <= 13))) n--;
        s.host = sdupn(a, n);
    }
    char err[NXH_ERRLEN];
    if (port < 0 || port > 65535 || srv_listen(&s, port, err) != 0) {
        if (port < 0 || port > 65535) snprintf(err, sizeof err, "Invalid port in prefix.");
        free(env);
        srv_close_all(&s);
        return nyx_raise(vm, err);
    }
    {
        Buf b = { 0 };
        b_fmt(&b, "[Nx] Сервер запущено на порту %d", port);
        if (strcmp(s.host, "localhost") != 0) {
            b_str(&b, " (усі інтерфейси: ");
            b_str(&b, env);
            b_str(&b, ")");
        }
        host_println(vm, b.p);
        free(b.p);
    }
    free(env);
    /* сервер не повертається: без цього збирач у вкладених викликах
     * обробників стоїть і пам'ять росте з кожним запитом. Наші значення -
     * лише закріплені обробники (argv далі не читаємо), запит передається
     * аргументом, відповідь читається одразу після виклику. */
    nyx_native_gc_safe(vm);
    for (;;) {
#ifndef _WIN32
        for (int i = 0; i < s.nkids; i++)
            if (waitpid(s.kids[i], NULL, WNOHANG) != 0) s.kids[i--] = s.kids[--s.nkids];
#endif
        /* знімок з'єднань (обробка змінює масив), далі poll / select */
        int nc = s.nconns;
        nxh_fd *conn_fds = malloc((size_t)(nc > 0 ? nc : 1) * sizeof(nxh_fd));
        int *ready = calloc((size_t)(nc > 0 ? nc : 1), sizeof(int));
        int lready[8] = { 0 };
        for (int i = 0; i < nc; i++) conn_fds[i] = s.conns[i].c->fd;
#ifdef _WIN32
        fd_set rs;
        FD_ZERO(&rs);
        for (int i = 0; i < s.nl; i++) FD_SET(s.lfd[i], &rs);
        for (int i = 0; i < nc && i < FD_SETSIZE - s.nl; i++) FD_SET(conn_fds[i], &rs);
        struct timeval tv = { 1, 0 };
        int pr = select(0, &rs, NULL, NULL, &tv);
        if (pr > 0) {
            for (int i = 0; i < s.nl; i++) lready[i] = FD_ISSET(s.lfd[i], &rs) ? 1 : 0;
            for (int i = 0; i < nc; i++) ready[i] = FD_ISSET(conn_fds[i], &rs) ? 1 : 0;
        }
#else
        int total = s.nl + nc;
        struct pollfd *pf = calloc((size_t)total, sizeof *pf);
        for (int i = 0; i < s.nl; i++) { pf[i].fd = s.lfd[i]; pf[i].events = POLLIN; }
        for (int i = 0; i < nc; i++) { pf[s.nl + i].fd = conn_fds[i]; pf[s.nl + i].events = POLLIN; }
        int pr = poll(pf, (nfds_t)total, s.nkids ? 500 : -1);
        if (pr > 0) {
            for (int i = 0; i < s.nl; i++) lready[i] = pf[i].revents != 0;
            for (int i = 0; i < nc; i++) ready[i] = pf[s.nl + i].revents != 0;
        }
        free(pf);
#endif
        for (int k = 0; k < nc; k++) {
            if (!ready[k]) continue;
            int ci = -1;
            for (int i = 0; i < s.nconns; i++)
                if (s.conns[i].c->fd == conn_fds[k]) { ci = i; break; }
            if (ci < 0) continue;
            long r = nxh_conn_fill(s.conns[ci].c, 0, err);
            if (r == NXH_IO_TIMEOUT) continue;
            if (r <= 0) {
                srv_drop_conn(&s, ci);
                continue;
            }
            for (;;) {
                SReq rq;
                int ecode = 0;
                const char *edetail = "";
                int pr2 = srv_parse(&s.conns[ci], &rq, &ecode, &edetail);
                if (pr2 == 0) break;
                if (pr2 < 0) {
                    int cl = srv_error_page(&s.conns[ci], &rq, ecode, edetail);
                    sreq_free(&rq);
                    if (cl) { srv_drop_conn(&s, ci); break; }
                    continue;
                }
                s.conns[ci].sent_continue = 0;
                nxh_fd myfd = s.conns[ci].c->fd;
                int st = srv_request(&s, ci, &rq);
                sreq_free(&rq);
                if (st == -2) {
                    free(conn_fds);
                    free(ready);
                    srv_close_all(&s);
                    return NYX_ERR_RUNTIME;
                }
                if (st == 1) break;
                /* індекс міг змінитися (інші з'єднання прибрано) */
                ci = -1;
                for (int i = 0; i < s.nconns; i++)
                    if (s.conns[i].c->fd == myfd) { ci = i; break; }
                if (ci < 0) break;
            }
        }
        free(conn_fds);
        free(ready);
        for (int i = 0; i < s.nl; i++) {
            if (!lready[i]) continue;
            for (;;) {
                nxh_fd fd = accept(s.lfd[i], NULL, NULL);
                if (fd == NXH_BADFD) break;
                nxh_sock_nonblock(fd);
                int one = 1;
                setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof one);
                if (s.nconns == s.cap) {
                    s.cap = s.cap ? s.cap * 2 : 16;
                    s.conns = realloc(s.conns, (size_t)s.cap * sizeof(SConn));
                }
                memset(&s.conns[s.nconns], 0, sizeof(SConn));
                s.conns[s.nconns++].c = nxh_conn_new(fd, 30000);
            }
        }
    }
}

void nxh_http_register(NyxVM *vm)
{
    nyx_register(vm, "httpServer", -1, n_httpServer, NULL);
    nyx_register(vm, "httpGet", -1, n_httpGet, NULL);
    nyx_register(vm, "urlStatus", -1, n_urlStatus, NULL);
    nyx_register(vm, "httpPost", -1, n_httpPost, NULL);
    nyx_register(vm, "httpRequest", -1, n_httpRequest, NULL);
}
