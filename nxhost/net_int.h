/* nxhost/net_int.h - спільне для net*.c (внутрішнє; публічне - net.h).
 *
 * Мережа nx-next (SELFHOST_ROADMAP.md, H3.2): TCP/TLS,
 * HTTP-клієнт і сервер, WebSocket. Імена, аргументи, результати й тексти
 * помилок - як у C# (Runtime/Modules/TcpModule.cs, HttpModule.cs,
 * WebSocketModule.cs).
 *
 * Шари:
 *   net.c       - сокети (POSIX/Winsock), з'єднання з буфером читання,
 *                 tcp*, реєстрація;
 *   net_tls.c   - TLS-клієнт: OpenSSL (libssl через dlopen, без заголовків
 *                 на етапі збірки) на Linux, SChannel на Windows;
 *   net_http.c  - URL, httpGet/httpPost/httpRequest/urlStatus, httpServer;
 *   net_ws.c    - WebSocket (клієнт wsConnect і серверний бік httpServer),
 *                 SHA-1/base64 для рукостискання.
 * Сокети - неблокувальні, кожне очікування - poll з тайм-аутом. */
#ifndef NXHOST_NET_INT_H
#define NXHOST_NET_INT_H

#ifdef _WIN32
#ifndef FD_SETSIZE
#define FD_SETSIZE 1024   /* select у httpServer */
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET nxh_fd;
#define NXH_BADFD INVALID_SOCKET
#endif

#include "host.h"

#ifndef _WIN32
typedef int nxh_fd;
#define NXH_BADFD (-1)
#endif

#include "net.h"

/* ---------- Сокети (net.c) ---------- */
/* Результати операцій вводу-виводу. */
enum { NXH_IO_ERR = -1, NXH_IO_TIMEOUT = -2 };

#define NXH_ERRLEN 512

/* Текст помилки ОС за кодом (strerror / FormatMessage), як Message
 * SocketException у .NET. */
void nxh_sock_errtext(int code, char *err, size_t n);
int nxh_sock_lasterr(void);
/* Чекати готовності: 1 - готовий, 0 - тайм-аут, -1 - помилка (код у
 * nxh_sock_lasterr). timeout_ms < 0 - без обмеження. */
int nxh_wait_fd(nxh_fd fd, int for_write, int timeout_ms);
/* Сирі неблокувальні read/write з очікуванням. read: >0 байт, 0 - кінець,
 * NXH_IO_ERR/NXH_IO_TIMEOUT. write: 0 - усе записано. Текст - у err. */
long nxh_raw_read(nxh_fd fd, void *p, size_t n, int timeout_ms, char *err);
int nxh_raw_write(nxh_fd fd, const void *p, size_t n, int timeout_ms, char *err);
void nxh_sock_close(nxh_fd fd);
int nxh_sock_nonblock(nxh_fd fd);

/* Підключення: 0 - є, 1 - помилка підключення, 2 - тайм-аут, 3 - помилка
 * DNS. err - текст ОС (напр. "Connection refused"). */
int nxh_sock_connect(const char *host, int port, int timeout_ms, nxh_fd *out, char *err);

typedef struct NxhTls NxhTls;

typedef struct NxhConn {
    nxh_fd fd;
    NxhTls *tls;              /* NULL - без шифрування */
    unsigned char *buf;       /* прочитане наперед */
    size_t pos, len, cap;
    int timeout_ms;           /* для запису (і читання tcpReceive) */
} NxhConn;

NxhConn *nxh_conn_new(nxh_fd fd, int timeout_ms);
/* Закрити (TLS - з close_notify) і звільнити. */
void nxh_conn_free(NxhConn *c);
/* Прочитати до n байт (спершу з буфера). Як nxh_raw_read. */
long nxh_conn_read(NxhConn *c, void *p, size_t n, int timeout_ms, char *err);
/* Дочитати в буфер ще порцію: >0, 0 - кінець, помилка/тайм-аут. */
long nxh_conn_fill(NxhConn *c, int timeout_ms, char *err);
int nxh_conn_write(NxhConn *c, const void *p, size_t n, char *err);
/* Скільки байт уже є в буфері або в TLS (можна читати без очікування). */
size_t nxh_conn_pending(NxhConn *c);

/* ---------- TLS (net_tls.c) ---------- */
/* Клієнтське рукостискання поверх c->fd. verify - перевіряти сертифікат
 * (ланцюжок і ім'я host), як SslStream.AuthenticateAsClient.
 * 0 - є; 1 - сертифікат не пройшов перевірку; 2 - помилка з'єднання;
 * 3 - TLS недоступний (нема бібліотеки). err - текст як у .NET. */
int nxh_tls_client(NxhConn *c, const char *host, int verify, char *err);
long nxh_tls_read(NxhConn *c, void *p, size_t n, int timeout_ms, char *err);
int nxh_tls_write(NxhConn *c, const void *p, size_t n, char *err);
size_t nxh_tls_pending(NxhConn *c);
void nxh_tls_free(NxhConn *c);

/* ---------- Спільне ---------- */
/* Атомарний лічильник посилань хендлів (спільні між VM різних потоків). */
long nxh_ref_inc(long *r);
long nxh_ref_dec(long *r);
/* object.ToString() значення, як у C# (bool - True/False, масив - ім'я
 * типу .NET). null - "" (а не "null"). Копія - free. */
char *nxh_net_tostr(NyxVM *vm, NyxVal v);
/* Ім'я типу .NET значення для "Unable to cast object of type '...'". */
const char *nxh_net_typename(NyxVal v);
/* Байти -> UTF-8 з заміною невалідних послідовностей на U+FFFD (як
 * Encoding.UTF8.GetString). Копія - free. */
char *nxh_net_utf8_fix(const unsigned char *p, size_t n);
/* Текст помилки скрипта з nyx_error без traceback; strip_where - без
 * префікса "[файл: ]рядок N: " (Message винятку в C#). Копія - free. */
char *nxh_script_error(NyxVM *vm, int strip_where);

/* WebSocket (net_ws.c) */
typedef struct NxhWs NxhWs;
void nxh_ws_register(NyxVM *vm);
/* Серверний бік: прийняте з'єднання після рукостискання -> об'єкт ws. */
NyxVal nxh_ws_server_object(NyxVM *vm, NxhConn *c);
/* Закрити, якщо ще відкритий (finally у C#-AcceptWebSocket). */
void nxh_ws_server_finish(NyxVM *vm, NyxVal ws);
/* SHA-1 і base64 для Sec-WebSocket-Accept */
void nxh_ws_accept_key(const char *key, char out[29]);

/* HTTP (net_http.c) */
void nxh_http_register(NyxVM *vm);

/* URL, як System.Uri для http/https/ws/wss: схема й хост - малими
 * літерами, target - шлях (екранований, без "./" і "../") з запитом, без
 * фрагмента. */
typedef struct NxhUrl {
    char scheme[24];
    char *host;          /* без [] для IPv6 */
    int port;
    int ipv6;
    char *target;
} NxhUrl;
enum { NXH_URL_OK, NXH_URL_EMPTY, NXH_URL_RELATIVE, NXH_URL_BADPORT, NXH_URL_BADHOST };
int nxh_url_parse(const char *s, NxhUrl *u);
void nxh_url_free(NxhUrl *u);
/* "host[:port]" для заголовка Host (порт - лише нетиповий). Копія - free. */
char *nxh_url_hostport(const NxhUrl *u);
/* Текст UriFormatException для коду nxh_url_parse. */
const char *nxh_url_error(int code);
/* Нормалізація шляху запиту, як Uri.AbsolutePath (байти >= 0x80 - як
 * Latin-1, екранування, "%41" -> "A", без "./" і "../"). Копія - free. */
char *nxh_norm_path(const char *p, size_t n);
/* Рядок дати для заголовка Date (RFC 1123). */
void nxh_http_date(char out[40]);
/* Стандартна фраза статусу (HttpStatusDescription у .NET), "" - нема. */
const char *nxh_http_reason(int code);

#endif
