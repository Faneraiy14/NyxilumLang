/* nxhost/net_ws.c - WebSocket (RFC 6455): клієнт wsConnect/wsSend/
 * wsReceive/wsClose і серверний бік httpServer(port, handler, wsHandler).
 * Поведінка - як ClientWebSocket/ManagedWebSocket у C# (WebSocketModule.cs):
 * ті самі стани (Open, CloseReceived, CloseSent, Closed, Aborted) і тексти
 * помилок; ping отримує pong автоматично; wsReceive з тайм-аутом не ламає
 * з'єднання - недочитаний кадр лишається в буфері до наступного виклику. */
#include "net_int.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <unistd.h>
#endif

#define WS_TYPE "NyxilumLang.Runtime.Modules.NxWebSocket"

enum { WS_OPEN, WS_CLOSE_RECEIVED, WS_CLOSE_SENT, WS_CLOSED, WS_ABORTED };
static const char *state_name(int s)
{
    static const char *n[] = { "Open", "CloseReceived", "CloseSent", "Closed", "Aborted" };
    return n[s];
}

struct NxhWs {
    NxhConn *c;
    int server;            /* серверний бік: кадри без маски */
    int state;
    int disposed;
    unsigned char *msg;    /* частини повідомлення з кількох кадрів */
    size_t msg_len, msg_cap;
    long refs;
};

/* клас - свій у кожній VM (див. TcpObj у net.c) */
#define WS_CLS(vm) nyx_class_find((vm), "NxWebSocket")

/* ---------- SHA-1 і base64 (для Sec-WebSocket-Accept) ---------- */
static unsigned rol(unsigned x, int n) { return (x << n) | (x >> (32 - n)); }

static void sha1(const unsigned char *data, size_t len, unsigned char out[20])
{
    unsigned h[5] = { 0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u };
    size_t total = ((len + 8) / 64 + 1) * 64;
    unsigned char *m = calloc(total, 1);
    memcpy(m, data, len);
    m[len] = 0x80;
    unsigned long long bits = (unsigned long long)len * 8;
    for (int i = 0; i < 8; i++) m[total - 1 - i] = (unsigned char)(bits >> (8 * i));
    for (size_t off = 0; off < total; off += 64) {
        unsigned w[80];
        for (int i = 0; i < 16; i++)
            w[i] = (unsigned)m[off + 4 * i] << 24 | (unsigned)m[off + 4 * i + 1] << 16 |
                   (unsigned)m[off + 4 * i + 2] << 8 | m[off + 4 * i + 3];
        for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        unsigned a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            unsigned f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
            unsigned t = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    free(m);
    for (int i = 0; i < 5; i++) {
        out[4 * i] = (unsigned char)(h[i] >> 24);
        out[4 * i + 1] = (unsigned char)(h[i] >> 16);
        out[4 * i + 2] = (unsigned char)(h[i] >> 8);
        out[4 * i + 3] = (unsigned char)h[i];
    }
}

static void base64(const unsigned char *p, size_t n, char *out)
{
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t k = 0;
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = (unsigned)p[i] << 16 | (i + 1 < n ? (unsigned)p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
        out[k++] = t[(v >> 18) & 63];
        out[k++] = t[(v >> 12) & 63];
        out[k++] = i + 1 < n ? t[(v >> 6) & 63] : '=';
        out[k++] = i + 2 < n ? t[v & 63] : '=';
    }
    out[k] = 0;
}

void nxh_ws_accept_key(const char *key, char out[29])
{
    static const char guid[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    size_t kl = strlen(key);
    unsigned char *s = malloc(kl + sizeof guid);
    memcpy(s, key, kl);
    memcpy(s + kl, guid, sizeof guid - 1);
    unsigned char d[20];
    sha1(s, kl + sizeof guid - 1, d);
    free(s);
    base64(d, 20, out);
}

static void random_bytes(unsigned char *p, size_t n)
{
#ifdef _WIN32
    if (BCryptGenRandom(NULL, p, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0) return;
#else
    FILE *f = fopen("/dev/urandom", "rb");
    if (f) {
        size_t got = fread(p, 1, n, f);
        fclose(f);
        if (got == n) return;
    }
#endif
    /* запасний варіант без спільного стану (потоки) */
    unsigned long long x = (unsigned long long)time(NULL) ^ (unsigned long long)clock() ^
                           (unsigned long long)(size_t)p ^ 0x9E3779B97F4A7C15ull;
    for (size_t i = 0; i < n; i++) {
        x ^= x << 13; x ^= x >> 7; x ^= x << 17;
        p[i] = (unsigned char)x;
    }
}

/* ---------- Об'єкт ---------- */
static void ws_dispose(NxhWs *w)
{
    if (w->disposed) return;
    w->disposed = 1;
    nxh_conn_free(w->c);
    w->c = NULL;
    free(w->msg);
    w->msg = NULL;
    w->msg_len = w->msg_cap = 0;
}

static void ws_retain(void *ptr, void *ud)
{
    (void)ud;
    nxh_ref_inc(&((NxhWs *)ptr)->refs);
}

static void ws_finalize(void *ptr, void *ud)
{
    (void)ud;
    NxhWs *w = ptr;
    if (nxh_ref_dec(&w->refs) > 0) return;
    ws_dispose(w);
    free(w);
}

/* (NxWebSocket)args[0] */
static int ws_arg(NyxVM *vm, NyxVal v, NxhWs **out)
{
    *out = nyx_object_ptr(v, WS_CLS(vm));
    if (*out) return NYX_OK;
    if (nyx_type(v) == NYX_T_NULL) return nyx_raise(vm, "Object reference not set to an instance of an object.");
    return nxh_raisef(vm, "Unable to cast object of type '%s' to type '" WS_TYPE "'.", nxh_net_typename(v));
}

static int ws_disposed_err(NyxVM *vm, NxhWs *w)
{
    return nxh_raisef(vm, "Cannot access a disposed object.\nObject name: '%s'.",
                      w->server ? "System.Net.WebSockets.ManagedWebSocket" : "System.Net.WebSockets.ClientWebSocket");
}

/* кадр: FIN + opcode, маска - лише з боку клієнта */
static int ws_send_frame(NxhWs *w, int op, const unsigned char *p, size_t n, char *err)
{
    unsigned char hdr[14];
    size_t hl = 0;
    hdr[hl++] = (unsigned char)(0x80 | op);
    unsigned char mbit = w->server ? 0 : 0x80;
    if (n < 126) hdr[hl++] = (unsigned char)(mbit | n);
    else if (n < 65536) {
        hdr[hl++] = (unsigned char)(mbit | 126);
        hdr[hl++] = (unsigned char)(n >> 8);
        hdr[hl++] = (unsigned char)n;
    } else {
        hdr[hl++] = (unsigned char)(mbit | 127);
        for (int i = 7; i >= 0; i--) hdr[hl++] = (unsigned char)((unsigned long long)n >> (8 * i));
    }
    unsigned char key[4] = { 0, 0, 0, 0 };
    if (!w->server) {
        random_bytes(key, 4);
        memcpy(hdr + hl, key, 4);
        hl += 4;
    }
    unsigned char *f = malloc(hl + n + 1);
    memcpy(f, hdr, hl);
    for (size_t i = 0; i < n; i++) f[hl + i] = (unsigned char)(p[i] ^ key[i & 3]);
    int rc = nxh_conn_write(w->c, f, hl + n, err);
    free(f);
    return rc;
}

static int ws_send_close(NxhWs *w, char *err)
{
    unsigned char code[2] = { 0x03, 0xE8 };   /* 1000 NormalClosure, без причини */
    return ws_send_frame(w, 0x8, code, 2, err);
}

/* Наступний кадр з буфера (дочитуючи до deadline_ms; < 0 - без межі).
 * 1 - кадр (payload - копія, free), 0 - кінець потоку, NXH_IO_*. */
static long ws_read_frame(NxhWs *w, int timeout_ms, int *fin, int *op, unsigned char **payload, size_t *plen, char *err)
{
    NxhConn *c = w->c;
    for (;;) {
        unsigned char *b = c->buf ? c->buf + c->pos : NULL;
        size_t n = c->len - c->pos;
        if (n >= 2) {
            size_t need = 2;
            unsigned long long len = b[1] & 0x7F;
            int masked = (b[1] & 0x80) != 0;
            if (len == 126) need += 2;
            else if (len == 127) need += 8;
            if (masked) need += 4;
            if (n >= need) {
                size_t i = 2;
                if (len == 126) { len = (unsigned long long)b[2] << 8 | b[3]; i = 4; }
                else if (len == 127) {
                    len = 0;
                    for (int k = 0; k < 8; k++) len = len << 8 | b[2 + k];
                    i = 10;
                }
                if (len > (1ull << 31)) {
                    snprintf(err, NXH_ERRLEN, "The WebSocket received a frame that is too large.");
                    return NXH_IO_ERR;
                }
                unsigned char key[4] = { 0, 0, 0, 0 };
                if (masked) { memcpy(key, b + i, 4); i += 4; }
                if (n >= i + len) {
                    *fin = (b[0] & 0x80) != 0;
                    *op = b[0] & 0x0F;
                    *plen = (size_t)len;
                    *payload = malloc((size_t)len + 1);
                    for (size_t k = 0; k < len; k++) (*payload)[k] = (unsigned char)(b[i + k] ^ key[k & 3]);
                    c->pos += i + (size_t)len;
                    return 1;
                }
            }
        }
        long r = nxh_conn_fill(c, timeout_ms, err);
        if (r <= 0) return r;
    }
}

/* ---------- wsConnect ---------- */
static long read_http_head(NxhConn *c, int timeout_ms, char *err)
{
    size_t scan = 0;
    for (;;) {
        unsigned char *b = c->buf ? c->buf + c->pos : NULL;
        size_t n = c->len - c->pos;
        for (size_t i = scan; i + 3 < n; i++)
            if (b[i] == '\r' && b[i + 1] == '\n' && b[i + 2] == '\r' && b[i + 3] == '\n') return (long)(i + 4);
        scan = n > 3 ? n - 3 : 0;
        if (n > 64 * 1024) return NXH_IO_ERR;
        long r = nxh_conn_fill(c, timeout_ms, err);
        if (r <= 0) return r;
    }
}

static int ieq_n(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y || !y) return 0;
    }
    return 1;
}

NXH_FN(n_wsConnect)
{
    (void)ud;
    NXH_NEED(1);
    if (nyx_type(argv[0]) == NYX_T_NULL) return nyx_raise(vm, "Object reference not set to an instance of an object.");
    char *url = nxh_net_tostr(vm, argv[0]);
    NxhUrl u;
    int rc = nxh_url_parse(url, &u);
    free(url);
    if (rc != NXH_URL_OK) return nyx_raise(vm, nxh_url_error(rc));
    if (strcmp(u.scheme, "ws") != 0 && strcmp(u.scheme, "wss") != 0) {
        nxh_url_free(&u);
        return nyx_raise(vm, "Only Uris starting with 'ws://' or 'wss://' are supported. (Parameter 'uri')");
    }
    static const char FAIL[] = "Unable to connect to the remote server";
    char err[NXH_ERRLEN];
    nxh_fd fd;
    if (nxh_sock_connect(u.host, u.port, 100000, &fd, err) != 0) {
        nxh_url_free(&u);
        return nyx_raise(vm, FAIL);
    }
    NxhConn *c = nxh_conn_new(fd, 100000);
    if (!strcmp(u.scheme, "wss") && nxh_tls_client(c, u.host, 1, err) != 0) {
        nxh_conn_free(c);
        nxh_url_free(&u);
        return nyx_raise(vm, FAIL);
    }
    unsigned char kb[16];
    random_bytes(kb, 16);
    char key[32];
    base64(kb, 16, key);
    char *hp = nxh_url_hostport(&u);
    size_t qn = strlen(u.target) + strlen(hp) + 256;
    char *q = malloc(qn);
    snprintf(q, qn, "GET %s HTTP/1.1\r\nHost: %s\r\nConnection: Upgrade\r\nUpgrade: websocket\r\n"
                    "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n", u.target, hp, key);
    free(hp);
    nxh_url_free(&u);
    rc = nxh_conn_write(c, q, strlen(q), err);
    free(q);
    long hl = rc == 0 ? read_http_head(c, 100000, err) : -1;
    if (hl <= 0) {
        nxh_conn_free(c);
        return nyx_raise(vm, FAIL);
    }
    char *head = malloc((size_t)hl + 1);
    memcpy(head, c->buf + c->pos, (size_t)hl);
    head[hl] = 0;
    c->pos += (size_t)hl;
    int status = 0;
    const char *sp = strchr(head, ' ');
    if (!strncmp(head, "HTTP/", 5) && sp) status = atoi(sp + 1);
    if (status != 101) {
        free(head);
        nxh_conn_free(c);
        return nxh_raisef(vm, "The server returned status code '%d' when status code '101' was expected.", status);
    }
    /* Sec-WebSocket-Accept */
    char want[29];
    nxh_ws_accept_key(key, want);
    const char *p = head, *got = NULL;
    size_t got_n = 0;
    while ((p = strchr(p, '\n')) != NULL) {
        p++;
        static const char h[] = "Sec-WebSocket-Accept:";
        if (ieq_n(p, h, sizeof h - 1)) {
            got = p + sizeof h - 1;
            while (*got == ' ' || *got == '\t') got++;
            const char *e = got;
            while (*e && *e != '\r' && *e != '\n' && *e != ' ') e++;
            got_n = (size_t)(e - got);
        }
    }
    if (!got || got_n != strlen(want) || strncmp(got, want, got_n) != 0) {
        char shown[64];
        snprintf(shown, sizeof shown, "%.*s", got ? (int)(got_n < 60 ? got_n : 60) : 0, got ? got : "");
        free(head);
        nxh_conn_free(c);
        return nxh_raisef(vm, "The 'Sec-WebSocket-Accept' header value '%s' is invalid.", shown);
    }
    free(head);
    NxhWs *w = calloc(1, sizeof *w);
    w->c = c;
    w->state = WS_OPEN;
    w->refs = 1;
    *ret = nyx_object(vm, WS_CLS(vm), w);
    return NYX_OK;
}

NyxVal nxh_ws_server_object(NyxVM *vm, NxhConn *c)
{
    NxhWs *w = calloc(1, sizeof *w);
    w->c = c;
    w->server = 1;
    w->state = WS_OPEN;
    w->refs = 1;
    return nyx_object(vm, WS_CLS(vm), w);
}

/* ---------- wsSend ---------- */
NXH_FN(n_wsSend)
{
    (void)ud; (void)ret;
    NXH_NEED(2);
    NxhWs *w;
    if (ws_arg(vm, argv[0], &w) != NYX_OK) return NYX_ERR_RUNTIME;
    char *s = nxh_net_tostr(vm, argv[1]);
    if (w->disposed) {
        free(s);
        return ws_disposed_err(vm, w);
    }
    if (w->state != WS_OPEN && w->state != WS_CLOSE_RECEIVED) {
        free(s);
        return nxh_raisef(vm, "The WebSocket is in an invalid state ('%s') for this operation. Valid states are: 'Open, CloseReceived'",
                          state_name(w->state));
    }
    char err[NXH_ERRLEN];
    w->c->timeout_ms = 100000;
    int rc = ws_send_frame(w, 0x1, (const unsigned char *)s, strlen(s), err);
    free(s);
    if (rc != 0) {
        w->state = WS_ABORTED;
        return nxh_raisef(vm, "Unable to write data to the transport connection: %s.", rc == NXH_IO_TIMEOUT ? "Connection timed out" : err);
    }
    return NYX_OK;
}

/* ---------- wsReceive ---------- */
static void msg_append(NxhWs *w, const unsigned char *p, size_t n)
{
    if (w->msg_len + n + 1 > w->msg_cap) {
        while (w->msg_len + n + 1 > w->msg_cap) w->msg_cap = w->msg_cap ? w->msg_cap * 2 : 1024;
        w->msg = realloc(w->msg, w->msg_cap);
    }
    memcpy(w->msg + w->msg_len, p, n);
    w->msg_len += n;
}

/* обрив: "WebSocket-з'єднання розірвано: ..." */
static int ws_broken(NyxVM *vm, NxhWs *w, const char *why)
{
    w->msg_len = 0;
    if (w->state == WS_OPEN || w->state == WS_CLOSE_SENT) w->state = WS_ABORTED;
    return nxh_raisef(vm, "WebSocket-з'єднання розірвано: %s", why);
}

NXH_FN(n_wsReceive)
{
    (void)ud;
    NXH_NEED(1);
    NxhWs *w;
    if (ws_arg(vm, argv[0], &w) != NYX_OK) return NYX_ERR_RUNTIME;
    int timeout = 30000;
    if (argc > 1 && nxh_int32(vm, argv[1], &timeout) != NYX_OK) return NYX_ERR_RUNTIME;
    if (timeout < -1)
        return nyx_raise(vm, "The value needs to be either -1 (signifying an infinite timeout), 0 or a positive integer. (Parameter 'millisecondsDelay')");
    if (w->disposed) return ws_disposed_err(vm, w);
    if (w->state != WS_OPEN && w->state != WS_CLOSE_SENT) {
        char why[256];
        snprintf(why, sizeof why, "The WebSocket is in an invalid state ('%s') for this operation. Valid states are: 'Open, CloseSent'",
                 state_name(w->state));
        w->msg_len = 0;
        return nxh_raisef(vm, "WebSocket-з'єднання розірвано: %s", why);
    }
    for (;;) {
        int fin = 0, op = 0;
        unsigned char *pl = NULL;
        size_t n = 0;
        char err[NXH_ERRLEN];
        long r = ws_read_frame(w, timeout, &fin, &op, &pl, &n, err);
        if (r == NXH_IO_TIMEOUT) return NYX_OK;   /* null - нічого не прийшло, з'єднання ціле */
        if (r == 0) return ws_broken(vm, w, "The remote party closed the WebSocket connection without completing the close handshake.");
        if (r < 0) {
            char why[NXH_ERRLEN + 64];
            snprintf(why, sizeof why, "Unable to read data from the transport connection: %s.", err);
            return ws_broken(vm, w, why);
        }
        if (op == 0x9) {   /* ping -> pong */
            ws_send_frame(w, 0xA, pl, n, err);
            free(pl);
            continue;
        }
        if (op == 0xA) { free(pl); continue; }
        if (op == 0x8) {
            int code = 1000;
            char *reason = NULL;
            if (n >= 2) {
                code = pl[0] << 8 | pl[1];
                reason = nxh_net_utf8_fix(pl + 2, n - 2);
            }
            free(pl);
            w->state = w->state == WS_CLOSE_SENT ? WS_CLOSED : WS_CLOSE_RECEIVED;
            w->msg_len = 0;
            int rr = nxh_raisef(vm, "WebSocket закрито сервером (код %d, причина: %s)", code, reason ? reason : "");
            free(reason);
            return rr;
        }
        if (op != 0x0 && op != 0x1 && op != 0x2) {
            free(pl);
            return ws_broken(vm, w, "The WebSocket received a frame with an invalid opcode.");
        }
        msg_append(w, pl, n);
        free(pl);
        if (fin) {
            char *s = nxh_net_utf8_fix(w->msg ? w->msg : (const unsigned char *)"", w->msg_len);
            w->msg_len = 0;
            *ret = nyx_string(vm, s);
            free(s);
            return NYX_OK;
        }
    }
}

/* CloseAsync(NormalClosure) з межею часу: надіслати close і дочекатися
 * відповіді (кадри даних між ними відкидаються). */
static void ws_close_handshake(NxhWs *w, int timeout_ms)
{
    if (w->disposed) return;
    char err[NXH_ERRLEN];
    if (w->state == WS_CLOSE_RECEIVED) {
        ws_send_close(w, err);
        w->state = WS_CLOSED;
        return;
    }
    if (w->state != WS_OPEN) return;
    w->c->timeout_ms = timeout_ms;
    if (ws_send_close(w, err) != 0) {
        w->state = WS_ABORTED;
        return;
    }
    w->state = WS_CLOSE_SENT;
    for (;;) {
        int fin, op;
        unsigned char *pl = NULL;
        size_t n;
        long r = ws_read_frame(w, timeout_ms, &fin, &op, &pl, &n, err);
        if (r <= 0) return;
        free(pl);
        if (op == 0x8) {
            w->state = WS_CLOSED;
            return;
        }
    }
}

NXH_FN(n_wsClose)
{
    (void)ud; (void)ret;
    NXH_NEED(1);
    NxhWs *w;
    if (ws_arg(vm, argv[0], &w) != NYX_OK) return NYX_ERR_RUNTIME;
    ws_close_handshake(w, 5000);   /* помилки й тайм-аут - не помилка (catch у C#) */
    ws_dispose(w);
    return NYX_OK;
}

void nxh_ws_server_finish(NyxVM *vm, NyxVal ws)
{
    NxhWs *w = nyx_object_ptr(ws, WS_CLS(vm));
    if (w && !w->disposed && w->state == WS_OPEN) ws_close_handshake(w, 5000);
}

void nxh_ws_register(NyxVM *vm)
{
    nyx_class_shareable(nyx_class_new(vm, "NxWebSocket", ws_finalize, NULL), ws_retain);
    nyx_register(vm, "wsConnect", -1, n_wsConnect, NULL);
    nyx_register(vm, "wsSend", -1, n_wsSend, NULL);
    nyx_register(vm, "wsReceive", -1, n_wsReceive, NULL);
    nyx_register(vm, "wsClose", -1, n_wsClose, NULL);
}
