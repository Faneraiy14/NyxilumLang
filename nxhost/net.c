/* nxhost/net.c - сокети, з'єднання з буфером читання, tcp* (TcpModule.cs)
 * і реєстрація мережі nx-next. Див. net_int.h. */
#include "net_int.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <netdb.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#endif

#define TCP_TIMEOUT_MS 30000   /* ReceiveTimeout/SendTimeout і тайм-аут підключення в C# */

/* ---------- Помилки ОС ---------- */
int nxh_sock_lasterr(void)
{
#ifdef _WIN32
    return WSAGetLastError();
#else
    return errno;
#endif
}

void nxh_sock_errtext(int code, char *err, size_t n)
{
#ifdef _WIN32
    wchar_t buf[512];
    DWORD k = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, (DWORD)code,
                             MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), buf, 512, NULL);
    if (!k) {
        snprintf(err, n, "Unknown error (0x%x)", (unsigned)code);
        return;
    }
    while (k > 0 && (buf[k - 1] == L'\r' || buf[k - 1] == L'\n' || buf[k - 1] == L' ')) buf[--k] = 0;
    char *u = nxh_utf8(buf);
    snprintf(err, n, "%s", u);
    free(u);
#else
    snprintf(err, n, "%s", strerror(code));
#endif
}

static int would_block(int e)
{
#ifdef _WIN32
    return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS;
#else
    return e == EAGAIN || e == EWOULDBLOCK || e == EINPROGRESS;
#endif
}

int nxh_sock_nonblock(nxh_fd fd)
{
#ifdef _WIN32
    u_long on = 1;
    return ioctlsocket(fd, FIONBIO, &on) == 0 ? 0 : -1;
#else
    int fl = fcntl(fd, F_GETFL, 0);
    return fl >= 0 && fcntl(fd, F_SETFL, fl | O_NONBLOCK) == 0 ? 0 : -1;
#endif
}

void nxh_sock_close(nxh_fd fd)
{
    if (fd == NXH_BADFD) return;
#ifdef _WIN32
    closesocket(fd);
#else
    close(fd);
#endif
}

int nxh_wait_fd(nxh_fd fd, int for_write, int timeout_ms)
{
#ifdef _WIN32
    /* select, а не WSAPoll: WSAPoll на старших Windows не повідомляє про
     * невдале підключення */
    fd_set rs, ws, es;
    FD_ZERO(&rs); FD_ZERO(&ws); FD_ZERO(&es);
    if (for_write) FD_SET(fd, &ws); else FD_SET(fd, &rs);
    FD_SET(fd, &es);
    struct timeval tv, *tp = NULL;
    if (timeout_ms >= 0) {
        tv.tv_sec = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;
        tp = &tv;
    }
    int r = select(0, &rs, &ws, &es, tp);
    if (r == SOCKET_ERROR) return -1;
    return r > 0 ? 1 : 0;
#else
    struct pollfd p;
    p.fd = fd;
    p.events = for_write ? POLLOUT : POLLIN;
    p.revents = 0;
    for (;;) {
        int r = poll(&p, 1, timeout_ms);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) return -1;
        return r > 0 ? 1 : 0;
    }
#endif
}

long nxh_raw_read(nxh_fd fd, void *p, size_t n, int timeout_ms, char *err)
{
    for (;;) {
#ifdef _WIN32
        int r = recv(fd, (char *)p, n > 0x40000000 ? 0x40000000 : (int)n, 0);
#else
        ssize_t r = recv(fd, p, n, 0);
#endif
        if (r >= 0) return (long)r;
        int e = nxh_sock_lasterr();
#ifndef _WIN32
        if (e == EINTR) continue;
#endif
        if (!would_block(e)) {
            nxh_sock_errtext(e, err, NXH_ERRLEN);
            return NXH_IO_ERR;
        }
        int w = nxh_wait_fd(fd, 0, timeout_ms);
        if (w == 0) return NXH_IO_TIMEOUT;
        if (w < 0) {
            nxh_sock_errtext(nxh_sock_lasterr(), err, NXH_ERRLEN);
            return NXH_IO_ERR;
        }
    }
}

int nxh_raw_write(nxh_fd fd, const void *p, size_t n, int timeout_ms, char *err)
{
    const char *q = p;
    while (n > 0) {
#ifdef _WIN32
        int r = send(fd, q, n > 0x40000000 ? 0x40000000 : (int)n, 0);
#elif defined(MSG_NOSIGNAL)
        ssize_t r = send(fd, q, n, MSG_NOSIGNAL);
#else
        ssize_t r = send(fd, q, n, 0);
#endif
        if (r > 0) {
            q += r;
            n -= (size_t)r;
            continue;
        }
        int e = nxh_sock_lasterr();
#ifndef _WIN32
        if (r < 0 && e == EINTR) continue;
#endif
        if (r < 0 && !would_block(e)) {
            nxh_sock_errtext(e, err, NXH_ERRLEN);
            return NXH_IO_ERR;
        }
        int w = nxh_wait_fd(fd, 1, timeout_ms);
        if (w == 0) return NXH_IO_TIMEOUT;
        if (w < 0) {
            nxh_sock_errtext(nxh_sock_lasterr(), err, NXH_ERRLEN);
            return NXH_IO_ERR;
        }
    }
    return 0;
}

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

int nxh_sock_connect(const char *host, int port, int timeout_ms, nxh_fd *out, char *err)
{
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    char ps[16];
    snprintf(ps, sizeof ps, "%d", port);
    int rc = getaddrinfo(host, ps, &hints, &res);
    if (rc != 0 || !res) {
#ifdef _WIN32
        nxh_sock_errtext(rc ? rc : WSAHOST_NOT_FOUND, err, NXH_ERRLEN);
#else
        if (rc == EAI_SYSTEM) nxh_sock_errtext(errno, err, NXH_ERRLEN);
        else snprintf(err, NXH_ERRLEN, "%s", gai_strerror(rc));
#endif
        return 3;
    }
    long long deadline = now_ms() + timeout_ms;
    int result = 1;
    snprintf(err, NXH_ERRLEN, "Connection refused");
    for (struct addrinfo *a = res; a; a = a->ai_next) {
        nxh_fd fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (fd == NXH_BADFD) {
            nxh_sock_errtext(nxh_sock_lasterr(), err, NXH_ERRLEN);
            continue;
        }
        nxh_sock_nonblock(fd);
        int ok = 0;
        if (connect(fd, a->ai_addr, (int)a->ai_addrlen) == 0) ok = 1;
        else {
            int e = nxh_sock_lasterr();
            if (!would_block(e)) nxh_sock_errtext(e, err, NXH_ERRLEN);
            else {
                long long left = deadline - now_ms();
                int w = left > 0 ? nxh_wait_fd(fd, 1, (int)left) : 0;
                if (w == 0) {
                    nxh_sock_close(fd);
                    result = 2;
                    break;
                }
                int se = 0;
                socklen_t sl = sizeof se;
                if (w < 0) se = nxh_sock_lasterr();
                else if (getsockopt(fd, SOL_SOCKET, SO_ERROR, (char *)&se, &sl) != 0) se = nxh_sock_lasterr();
                if (se == 0) ok = 1;
                else nxh_sock_errtext(se, err, NXH_ERRLEN);
            }
        }
        if (ok) {
            int one = 1;
            setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof one);
            *out = fd;
            result = 0;
            break;
        }
        nxh_sock_close(fd);
    }
    freeaddrinfo(res);
    return result;
}

/* ---------- З'єднання ---------- */
NxhConn *nxh_conn_new(nxh_fd fd, int timeout_ms)
{
    NxhConn *c = calloc(1, sizeof *c);
    c->fd = fd;
    c->timeout_ms = timeout_ms;
    return c;
}

void nxh_conn_free(NxhConn *c)
{
    if (!c) return;
    if (c->tls) nxh_tls_free(c);
    nxh_sock_close(c->fd);
    free(c->buf);
    free(c);
}

static long conn_read_direct(NxhConn *c, void *p, size_t n, int timeout_ms, char *err)
{
    return c->tls ? nxh_tls_read(c, p, n, timeout_ms, err) : nxh_raw_read(c->fd, p, n, timeout_ms, err);
}

long nxh_conn_read(NxhConn *c, void *p, size_t n, int timeout_ms, char *err)
{
    if (c->pos < c->len) {
        size_t k = c->len - c->pos;
        if (k > n) k = n;
        memcpy(p, c->buf + c->pos, k);
        c->pos += k;
        return (long)k;
    }
    return conn_read_direct(c, p, n, timeout_ms, err);
}

long nxh_conn_fill(NxhConn *c, int timeout_ms, char *err)
{
    if (c->pos > 0) {
        memmove(c->buf, c->buf + c->pos, c->len - c->pos);
        c->len -= c->pos;
        c->pos = 0;
    }
    if (c->cap - c->len < 16384) {
        c->cap = c->cap ? c->cap * 2 : 32768;
        c->buf = realloc(c->buf, c->cap);
    }
    long r = conn_read_direct(c, c->buf + c->len, c->cap - c->len, timeout_ms, err);
    if (r > 0) c->len += (size_t)r;
    return r;
}

int nxh_conn_write(NxhConn *c, const void *p, size_t n, char *err)
{
    return c->tls ? nxh_tls_write(c, p, n, err) : nxh_raw_write(c->fd, p, n, c->timeout_ms, err);
}

size_t nxh_conn_pending(NxhConn *c)
{
    return (c->len - c->pos) + (c->tls ? nxh_tls_pending(c) : 0);
}

/* ---------- Спільне ---------- */
long nxh_ref_inc(long *r)
{
#ifdef _WIN32
    return InterlockedIncrement((volatile LONG *)r);
#else
    return __atomic_add_fetch(r, 1, __ATOMIC_ACQ_REL);
#endif
}

long nxh_ref_dec(long *r)
{
#ifdef _WIN32
    return InterlockedDecrement((volatile LONG *)r);
#else
    return __atomic_sub_fetch(r, 1, __ATOMIC_ACQ_REL);
#endif
}

const char *nxh_net_typename(NyxVal v)
{
    switch (nyx_type(v)) {
    case NYX_T_NUMBER: return "System.Double";
    case NYX_T_STRING: return "System.String";
    case NYX_T_BOOL: return "System.Boolean";
    case NYX_T_ARRAY: return "System.Collections.Generic.List`1[System.Object]";
    case NYX_T_MAP: return "NyxilumLang.Runtime.NxMap";
    case NYX_T_STRUCT: return "System.Collections.Generic.Dictionary`2[System.String,System.Object]";
    case NYX_T_FUNCTION: return "NyxilumLang.Runtime.NxFunctionRef";
    case NYX_T_COROUTINE: return "NyxilumLang.VM.NxCoroutine";
    default: return "System.Object";
    }
}

char *nxh_net_tostr(NyxVM *vm, NyxVal v)
{
    const char *s;
    switch (nyx_type(v)) {
    case NYX_T_NULL: s = ""; break;
    case NYX_T_BOOL: s = nyx_to_bool(v) ? "True" : "False"; break;
    case NYX_T_ARRAY: case NYX_T_MAP: case NYX_T_STRUCT: case NYX_T_FUNCTION: case NYX_T_COROUTINE:
        s = nxh_net_typename(v);
        break;
    default: s = nyx_to_string(vm, v); break;
    }
    size_t n = strlen(s);
    char *r = malloc(n + 1);
    memcpy(r, s, n + 1);
    return r;
}

char *nxh_net_utf8_fix(const unsigned char *p, size_t n)
{
    char *o = malloc(n * 3 + 1);   /* кожен невалідний байт -> 3 байти U+FFFD */
    size_t k = 0, i = 0;
    while (i < n) {
        unsigned char b = p[i];
        if (b < 0x80) {
            o[k++] = (char)b;
            i++;
            continue;
        }
        size_t need = 0;
        unsigned char lo = 0x80, hi = 0xBF;
        if (b >= 0xC2 && b <= 0xDF) need = 1;
        else if (b >= 0xE0 && b <= 0xEF) {
            need = 2;
            if (b == 0xE0) lo = 0xA0;
            if (b == 0xED) hi = 0x9F;
        } else if (b >= 0xF0 && b <= 0xF4) {
            need = 3;
            if (b == 0xF0) lo = 0x90;
            if (b == 0xF4) hi = 0x8F;
        }
        size_t j = 1;
        if (need) {
            /* найдовша валідна частина послідовності -> один U+FFFD */
            while (j <= need && i + j < n) {
                unsigned char c = p[i + j];
                if (j == 1 ? (c < lo || c > hi) : (c < 0x80 || c > 0xBF)) break;
                j++;
            }
        }
        if (need && j == need + 1) {
            memcpy(o + k, p + i, j);
            k += j;
            i += j;
        } else {
            o[k++] = (char)0xEF; o[k++] = (char)0xBF; o[k++] = (char)0xBD;
            i += j;
        }
    }
    o[k] = 0;
    return o;
}

char *nxh_script_error(NyxVM *vm, int strip_where)
{
    const char *e = nyx_error(vm);
    if (!strncmp(e, "Traceback", 9)) {
        const char *nl = strchr(e, '\n');
        while (nl && nl[1] == ' ' && nl[2] == ' ') nl = strchr(nl + 1, '\n');
        e = nl ? nl + 1 : e + strlen(e);
    }
    if (strip_where) {
        /* "[файл: ]рядок N: " */
        const char *r = strstr(e, "рядок ");
        const char *nl = strchr(e, '\n');
        if (r && (!nl || r < nl) && (r == e || (r - e >= 2 && r[-2] == ':' && r[-1] == ' '))) {
            const char *d = r + strlen("рядок ");
            const char *d0 = d;
            while (*d >= '0' && *d <= '9') d++;
            if (d > d0 && d[0] == ':' && d[1] == ' ') e = d + 2;
        }
    }
    size_t n = strlen(e);
    char *s = malloc(n + 1);
    memcpy(s, e, n + 1);
    return s;
}

/* ---------- tcp* (TcpModule.cs) ---------- */
/* Хендл з'єднання. Клас - у кожній VM свій (spawn: воркер - нова VM, що
 * реєструє вбудовані заново), шукається за іменем; хендл можна передати
 * у spawn/канал (nyx_class_shareable): кожна копія тримає посилання,
 * останній finalize закриває з'єднання. */
typedef struct TcpObj {
    NxhConn *c;
    int disposed;
    int tls;          /* після tcpStartTls потік - SslStream */
    long refs;
} TcpObj;

#define TCP_CLS(vm) nyx_class_find((vm), "NxTcpConnection")

static void tcp_retain(void *ptr, void *ud)
{
    (void)ud;
    nxh_ref_inc(&((TcpObj *)ptr)->refs);
}

static void tcp_finalize(void *ptr, void *ud)
{
    (void)ud;
    TcpObj *t = ptr;
    if (nxh_ref_dec(&t->refs) > 0) return;
    if (!t->disposed) nxh_conn_free(t->c);
    free(t);
}

static int tcp_arg(NyxVM *vm, NyxVal v, TcpObj **out)
{
    *out = nyx_object_ptr(v, TCP_CLS(vm));
    return *out ? NYX_OK : nyx_raise(vm, "очікувалось TCP-з'єднання з tcpConnect()");
}

static int tcp_disposed(NyxVM *vm, TcpObj *t)
{
    return nxh_raisef(vm, "Cannot access a disposed object.\nObject name: '%s'.",
                      t->tls ? "System.Net.Security.SslStream" : "System.Net.Sockets.NetworkStream");
}

NXH_FN(n_tcpConnect)
{
    (void)ud;
    NXH_NEED(2);
    int port;
    if (nxh_int32(vm, argv[1], &port) != NYX_OK) return NYX_ERR_RUNTIME;
    if (port < 0 || port > 65535) return nyx_raise(vm, "Specified argument was out of the range of valid values. (Parameter 'port')");
    char *host = nxh_str(vm, argv[0]);
    nxh_fd fd;
    char err[NXH_ERRLEN];
    int rc = nxh_sock_connect(host, port, TCP_TIMEOUT_MS, &fd, err);
    if (rc == 2) {
        int r = nxh_raisef(vm, "tcpConnect: тайм-аут підключення до %s:%d", host, port);
        free(host);
        return r;
    }
    free(host);
    if (rc != 0) return nxh_raisef(vm, "One or more errors occurred. (%s)", err);
    TcpObj *t = calloc(1, sizeof *t);
    t->c = nxh_conn_new(fd, TCP_TIMEOUT_MS);
    t->refs = 1;
    *ret = nyx_object(vm, TCP_CLS(vm), t);
    return NYX_OK;
}

NXH_FN(n_tcpSend)
{
    (void)ud; (void)ret;
    NXH_NEED(2);
    TcpObj *t;
    if (tcp_arg(vm, argv[0], &t) != NYX_OK) return NYX_ERR_RUNTIME;
    int n = nyx_array_len(argv[1]);
    if (n < 0) return nyx_raise(vm, "tcpSend: очікувався масив байтів");
    unsigned char *b = malloc(n > 0 ? (size_t)n : 1);
    for (int i = 0; i < n; i++) {
        int x;
        if (nxh_int32(vm, nyx_array_get(argv[1], i), &x) != NYX_OK) {
            free(b);
            return NYX_ERR_RUNTIME;
        }
        b[i] = (unsigned char)x;   /* (byte) у C# - без перевірки меж */
    }
    if (t->disposed) {
        free(b);
        return tcp_disposed(vm, t);
    }
    char err[NXH_ERRLEN];
    int rc = nxh_conn_write(t->c, b, (size_t)n, err);
    free(b);
    if (rc == NXH_IO_TIMEOUT) nxh_sock_errtext(
#ifdef _WIN32
        WSAETIMEDOUT,
#else
        ETIMEDOUT,
#endif
        err, sizeof err);
    if (rc != 0) return nxh_raisef(vm, "Unable to write data to the transport connection: %s.", err);
    return NYX_OK;
}

NXH_FN(n_tcpReceive)
{
    (void)ud;
    NXH_NEED(2);
    TcpObj *t;
    if (tcp_arg(vm, argv[0], &t) != NYX_OK) return NYX_ERR_RUNTIME;
    int n;
    if (nxh_int32(vm, argv[1], &n) != NYX_OK) return NYX_ERR_RUNTIME;
    if (n < 0) return nyx_raise(vm, "Arithmetic operation resulted in an overflow.");
    /* буфер росте в міру надходження даних, а не n наперед (n - часто довжина з заголовка чужого сервера) */
    int cap = n > 65536 ? 65536 : (n > 0 ? n : 1);
    unsigned char *b = malloc((size_t)cap);
    if (!b) return nyx_raise(vm, "Out of memory");
    int got = 0;
    if (n > 0 && t->disposed) {
        free(b);
        return tcp_disposed(vm, t);
    }
    while (got < n) {
        char err[NXH_ERRLEN];
        if (got == cap) {
            int nc = cap > n / 2 ? n : cap * 2;
            unsigned char *nb = realloc(b, (size_t)nc);
            if (!nb) { free(b); return nyx_raise(vm, "Out of memory"); }
            b = nb; cap = nc;
        }
        long r = nxh_conn_read(t->c, b + got, (size_t)(cap - got), t->c->timeout_ms, err);
        if (r == 0) {
            free(b);
            return nxh_raisef(vm, "tcpReceive: з'єднання закрито (отримано %d з %d байт)", got, n);
        }
        if (r < 0) {
            free(b);
            if (r == NXH_IO_TIMEOUT) nxh_sock_errtext(
#ifdef _WIN32
                WSAETIMEDOUT,
#else
                ETIMEDOUT,
#endif
                err, sizeof err);
            return nxh_raisef(vm, "Unable to read data from the transport connection: %s.", err);
        }
        got += (int)r;
    }
    NyxVal arr = nyx_array_new(vm);
    for (int i = 0; i < n; i++) nyx_array_push(vm, arr, nyx_number(b[i]));
    free(b);
    *ret = arr;
    return NYX_OK;
}

NXH_FN(n_tcpStartTls)
{
    (void)ud; (void)ret;
    NXH_NEED(2);
    TcpObj *t;
    if (tcp_arg(vm, argv[0], &t) != NYX_OK) return NYX_ERR_RUNTIME;
    /* verify = args.Length < 3 || args[2] is not bool b || b */
    int verify = argc < 3 || nyx_type(argv[2]) != NYX_T_BOOL || nyx_to_bool(argv[2]);
    if (t->disposed) return tcp_disposed(vm, t);
    char *host = nxh_str(vm, argv[1]);
    char err[NXH_ERRLEN];
    int rc = nxh_tls_client(t->c, host, verify, err);
    free(host);
    if (rc != 0) return nyx_raise(vm, err);
    t->tls = 1;
    return NYX_OK;
}

NXH_FN(n_tcpClose)
{
    (void)ud; (void)ret;
    NXH_NEED(1);
    TcpObj *t;
    if (tcp_arg(vm, argv[0], &t) != NYX_OK) return NYX_ERR_RUNTIME;
    if (!t->disposed) {
        nxh_conn_free(t->c);
        t->c = NULL;
        t->disposed = 1;
    }
    return NYX_OK;
}

void nxh_register_net(NyxVM *vm)
{
    /* кожна VM (і воркер spawn) - знову: обидва виклики ідемпотентні */
#ifdef _WIN32
    WSADATA wd;
    WSAStartup(MAKEWORD(2, 2), &wd);
#else
    signal(SIGPIPE, SIG_IGN);   /* запис у розірване з'єднання - помилка, а не смерть процесу */
#endif
    nyx_class_shareable(nyx_class_new(vm, "NxTcpConnection", tcp_finalize, NULL), tcp_retain);
    nyx_register(vm, "tcpConnect", -1, n_tcpConnect, NULL);
    nyx_register(vm, "tcpSend", -1, n_tcpSend, NULL);
    nyx_register(vm, "tcpReceive", -1, n_tcpReceive, NULL);
    nyx_register(vm, "tcpStartTls", -1, n_tcpStartTls, NULL);
    nyx_register(vm, "tcpClose", -1, n_tcpClose, NULL);
    nxh_http_register(vm);
    nxh_ws_register(vm);
}
