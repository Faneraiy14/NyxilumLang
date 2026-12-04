/* nxhost/net_tls.c - TLS-клієнт для tcpStartTls, https:// і wss://.
 *
 * Linux (і інші POSIX): OpenSSL, завантажений через dlopen (libssl.so.3,
 * далі libssl.so.1.1) - збірка не залежить від заголовків OpenSSL, а без
 * бібліотеки nx-next працює, лише TLS дає зрозумілу помилку.
 * Windows: SChannel (secur32 + crypt32).
 *
 * Перевірка сертифіката - як у SslStream.AuthenticateAsClient (C#):
 * ланцюжок до довірених коренів ОС і ім'я сервера (SAN/IP), тексти
 * помилок - ті самі. Рукостискання робимо без перевірки, а перевіряємо
 * після нього: так видно обидві вади одразу (ім'я і ланцюжок), як у .NET. */
#include "net_int.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#define TLS_TIMEOUT_MS 30000

static const char MSG_EOF[] = "Received an unexpected EOF or 0 bytes from the transport stream.";
static const char MSG_AUTH[] = "Authentication failed, see inner exception.";

/* текст відмови перевірки, як у .NET: chain - назви X509ChainStatusFlags
 * через ", " (порожньо - ланцюжок гаразд), name_bad - ім'я не збіглося */
static void verify_message(char *err, const char *chain, int name_bad)
{
    if (name_bad)
        snprintf(err, NXH_ERRLEN, "The remote certificate is invalid according to the validation procedure: %s%s",
                 "RemoteCertificateNameMismatch", *chain ? ", RemoteCertificateChainErrors" : "");
    else
        snprintf(err, NXH_ERRLEN, "The remote certificate is invalid because of errors in the certificate chain: %s", chain);
}

#ifndef _WIN32
/* ======================= OpenSSL (dlopen) ======================= */
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <limits.h>
#include <arpa/inet.h>

struct NxhTls {
    void *ssl, *ctx;
};

static struct {
    int state;   /* 0 - не пробували, 1 - є, -1 - нема */
    const void *(*TLS_client_method)(void);
    void *(*SSL_CTX_new)(const void *);
    void (*SSL_CTX_free)(void *);
    int (*SSL_CTX_set_default_verify_paths)(void *);
    uint64_t (*SSL_CTX_set_options)(void *, uint64_t);
    void *(*SSL_new)(void *);
    void (*SSL_free)(void *);
    int (*SSL_set_fd)(void *, int);
    long (*SSL_ctrl)(void *, int, long, void *);
    int (*SSL_connect)(void *);
    int (*SSL_read)(void *, void *, int);
    int (*SSL_write)(void *, const void *, int);
    int (*SSL_get_error)(const void *, int);
    int (*SSL_shutdown)(void *);
    int (*SSL_pending)(const void *);
    long (*SSL_get_verify_result)(const void *);
    void *(*SSL_get1_peer_certificate)(const void *);
    int (*X509_check_host)(void *, const char *, size_t, unsigned int, char **);
    int (*X509_check_ip_asc)(void *, const char *, unsigned int);
    void (*X509_free)(void *);
    unsigned long (*ERR_get_error)(void);
    void (*ERR_clear_error)(void);
} O;

/* Значення з заголовків OpenSSL (стабільні між 1.1 і 3.x). */
#define SSL_ERROR_SSL 1
#define SSL_ERROR_WANT_READ 2
#define SSL_ERROR_WANT_WRITE 3
#define SSL_ERROR_SYSCALL 5
#define SSL_ERROR_ZERO_RETURN 6
#define SSL_CTRL_SET_TLSEXT_HOSTNAME 55
#define TLSEXT_NAMETYPE_host_name 0
#define SSL_OP_IGNORE_UNEXPECTED_EOF ((uint64_t)1 << 7)   /* лише 3.x */

static void *sym(void *a, void *b, const char *name)
{
    void *p = a ? dlsym(a, name) : NULL;
    if (!p && b) p = dlsym(b, name);
    return p;
}

/* dlsym повертає void*, а ISO C не дозволяє приводити його до вказівника
 * на функцію - копіюємо байти */
#define LOAD(field, name) do { void *p_ = sym(hs, hc, name); memcpy(&O.field, &p_, sizeof p_); } while (0)

static void ossl_load_once(void)
{
    {
        static const char *ssl_names[] = { "libssl.so.3", "libssl.so.1.1", "libssl.so", "libssl.3.dylib", NULL };
        static const char *crypto_names[] = { "libcrypto.so.3", "libcrypto.so.1.1", "libcrypto.so", "libcrypto.3.dylib", NULL };
        void *hs = NULL, *hc = NULL;
        for (int i = 0; ssl_names[i] && !hs; i++) {
            hs = dlopen(ssl_names[i], RTLD_NOW | RTLD_LOCAL);
            if (hs) hc = dlopen(crypto_names[i], RTLD_NOW | RTLD_LOCAL);
        }
        O.state = -1;
        if (hs) {
            LOAD(TLS_client_method, "TLS_client_method");
            LOAD(SSL_CTX_new, "SSL_CTX_new");
            LOAD(SSL_CTX_free, "SSL_CTX_free");
            LOAD(SSL_CTX_set_default_verify_paths, "SSL_CTX_set_default_verify_paths");
            LOAD(SSL_CTX_set_options, "SSL_CTX_set_options");   /* у 1.1 - макрос, тоді NULL */
            LOAD(SSL_new, "SSL_new");
            LOAD(SSL_free, "SSL_free");
            LOAD(SSL_set_fd, "SSL_set_fd");
            LOAD(SSL_ctrl, "SSL_ctrl");
            LOAD(SSL_connect, "SSL_connect");
            LOAD(SSL_read, "SSL_read");
            LOAD(SSL_write, "SSL_write");
            LOAD(SSL_get_error, "SSL_get_error");
            LOAD(SSL_shutdown, "SSL_shutdown");
            LOAD(SSL_pending, "SSL_pending");
            LOAD(SSL_get_verify_result, "SSL_get_verify_result");
            LOAD(SSL_get1_peer_certificate, "SSL_get1_peer_certificate");
            if (!O.SSL_get1_peer_certificate) LOAD(SSL_get1_peer_certificate, "SSL_get_peer_certificate");   /* 1.1 */
            LOAD(X509_check_host, "X509_check_host");
            LOAD(X509_check_ip_asc, "X509_check_ip_asc");
            LOAD(X509_free, "X509_free");
            LOAD(ERR_get_error, "ERR_get_error");
            LOAD(ERR_clear_error, "ERR_clear_error");
            if (O.TLS_client_method && O.SSL_CTX_new && O.SSL_CTX_free && O.SSL_CTX_set_default_verify_paths &&
                O.SSL_new && O.SSL_free && O.SSL_set_fd && O.SSL_ctrl && O.SSL_connect && O.SSL_read &&
                O.SSL_write && O.SSL_get_error && O.SSL_shutdown && O.SSL_pending && O.SSL_get_verify_result &&
                O.SSL_get1_peer_certificate && O.X509_check_host && O.X509_check_ip_asc && O.X509_free &&
                O.ERR_get_error && O.ERR_clear_error)
                O.state = 1;
        }
    }
}

/* завантаження - один раз на процес (pthread_once: TLS з кількох потоків spawn) */
static int ossl_load(char *err)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, ossl_load_once);
    if (O.state == 1) return 1;
    snprintf(err, NXH_ERRLEN, "TLS недоступний: не вдалося завантажити OpenSSL (libssl.so.3)");
    return 0;
}

static int is_ip(const char *h)
{
    unsigned char b[16];
    return inet_pton(AF_INET, h, b) == 1 || inet_pton(AF_INET6, h, b) == 1;
}

/* X509_V_ERR_* -> X509ChainStatusFlags (.NET) */
static const char *chain_flag(long v)
{
    switch (v) {
    case 9: case 10: return "NotTimeValid";            /* CERT_NOT_YET_VALID, CERT_HAS_EXPIRED */
    case 7: return "NotSignatureValid";                /* CERT_SIGNATURE_FAILURE */
    case 18: case 19: return "UntrustedRoot";          /* DEPTH_ZERO_SELF_SIGNED_CERT, SELF_SIGNED_CERT_IN_CHAIN */
    case 23: return "Revoked";                          /* CERT_REVOKED */
    case 24: return "InvalidBasicConstraints";         /* INVALID_CA */
    case 26: return "NotValidForUsage";                /* INVALID_PURPOSE */
    case 2: case 20: case 21: return "PartialChain";   /* немає видавця */
    default: return "PartialChain";
    }
}

/* чекати, чого просить OpenSSL; 0 - можна повторити */
static int ossl_wait(NxhConn *c, int e, int timeout_ms)
{
    int w = nxh_wait_fd(c->fd, e == SSL_ERROR_WANT_WRITE, timeout_ms);
    return w > 0 ? 0 : (w == 0 ? NXH_IO_TIMEOUT : NXH_IO_ERR);
}

static void ossl_drop(NxhTls *t)
{
    if (t->ssl) O.SSL_free(t->ssl);
    if (t->ctx) O.SSL_CTX_free(t->ctx);
    free(t);
}

int nxh_tls_client(NxhConn *c, const char *host, int verify, char *err)
{
    if (!ossl_load(err)) return 3;
    NxhTls *t = calloc(1, sizeof *t);
    t->ctx = O.SSL_CTX_new(O.TLS_client_method());
    if (!t->ctx) {
        free(t);
        snprintf(err, NXH_ERRLEN, "%s", MSG_AUTH);
        return 2;
    }
    O.SSL_CTX_set_default_verify_paths(t->ctx);   /* сховище ОС (і SSL_CERT_FILE/SSL_CERT_DIR) */
    if (O.SSL_CTX_set_options) O.SSL_CTX_set_options(t->ctx, SSL_OP_IGNORE_UNEXPECTED_EOF);
    t->ssl = O.SSL_new(t->ctx);
    if (!t->ssl || !O.SSL_set_fd(t->ssl, (int)c->fd)) {
        ossl_drop(t);
        snprintf(err, NXH_ERRLEN, "%s", MSG_AUTH);
        return 2;
    }
    if (*host && !is_ip(host)) O.SSL_ctrl(t->ssl, SSL_CTRL_SET_TLSEXT_HOSTNAME, TLSEXT_NAMETYPE_host_name, (void *)host);
    for (;;) {
        O.ERR_clear_error();
        errno = 0;
        int r = O.SSL_connect(t->ssl);
        if (r == 1) break;
        int e = O.SSL_get_error(t->ssl, r);
        if (e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE) {
            int w = ossl_wait(c, e, TLS_TIMEOUT_MS);
            if (w == 0) continue;
            char t2[256];
            nxh_sock_errtext(w == NXH_IO_TIMEOUT ? ETIMEDOUT : errno, t2, sizeof t2);
            snprintf(err, NXH_ERRLEN, "Unable to read data from the transport connection: %s.", t2);
        } else if (e == SSL_ERROR_SYSCALL && errno != 0) {
            char t2[256];
            nxh_sock_errtext(errno, t2, sizeof t2);
            snprintf(err, NXH_ERRLEN, "Unable to read data from the transport connection: %s.", t2);
        } else if (e == SSL_ERROR_SYSCALL || e == SSL_ERROR_ZERO_RETURN) {
            snprintf(err, NXH_ERRLEN, "%s", MSG_EOF);
        } else {
            snprintf(err, NXH_ERRLEN, "%s", MSG_AUTH);
        }
        ossl_drop(t);
        return 2;
    }
    if (verify) {
        void *cert = O.SSL_get1_peer_certificate(t->ssl);
        if (!cert) {
            snprintf(err, NXH_ERRLEN, "The remote certificate is invalid according to the validation procedure: RemoteCertificateNotAvailable");
            ossl_drop(t);
            return 1;
        }
        long v = O.SSL_get_verify_result(t->ssl);
        int name_ok = is_ip(host) ? O.X509_check_ip_asc(cert, host, 0) == 1
                                  : O.X509_check_host(cert, host, strlen(host), 0, NULL) == 1;
        O.X509_free(cert);
        if (v != 0 || !name_ok) {
            verify_message(err, v != 0 ? chain_flag(v) : "", !name_ok);
            ossl_drop(t);
            return 1;
        }
    }
    c->tls = t;
    return 0;
}

long nxh_tls_read(NxhConn *c, void *p, size_t n, int timeout_ms, char *err)
{
    NxhTls *t = c->tls;
    int k = n > INT_MAX ? INT_MAX : (int)n;
    for (;;) {
        O.ERR_clear_error();
        errno = 0;
        int r = O.SSL_read(t->ssl, p, k);
        if (r > 0) return r;
        int e = O.SSL_get_error(t->ssl, r);
        if (e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE) {
            int w = ossl_wait(c, e, timeout_ms);
            if (w == 0) continue;
            if (w == NXH_IO_ERR) nxh_sock_errtext(errno, err, NXH_ERRLEN);
            return w;
        }
        if (e == SSL_ERROR_SYSCALL && errno != 0) {
            nxh_sock_errtext(errno, err, NXH_ERRLEN);
            return NXH_IO_ERR;
        }
        /* close_notify, обрив без нього чи зіпсований запис - кінець потоку
         * (SslStream.Read дає 0) */
        return 0;
    }
}

int nxh_tls_write(NxhConn *c, const void *p, size_t n, char *err)
{
    NxhTls *t = c->tls;
    const char *q = p;
    while (n > 0) {
        int k = n > (1 << 30) ? (1 << 30) : (int)n;
        O.ERR_clear_error();
        errno = 0;
        int r = O.SSL_write(t->ssl, q, k);
        if (r > 0) {
            q += r;
            n -= (size_t)r;
            continue;
        }
        int e = O.SSL_get_error(t->ssl, r);
        if (e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE) {
            int w = ossl_wait(c, e, c->timeout_ms);
            if (w == 0) continue;
            if (w == NXH_IO_ERR) nxh_sock_errtext(errno, err, NXH_ERRLEN);
            return w;
        }
        nxh_sock_errtext(errno ? errno : EPIPE, err, NXH_ERRLEN);
        return NXH_IO_ERR;
    }
    return 0;
}

size_t nxh_tls_pending(NxhConn *c)
{
    int k = O.SSL_pending(c->tls->ssl);
    return k > 0 ? (size_t)k : 0;
}

void nxh_tls_free(NxhConn *c)
{
    NxhTls *t = c->tls;
    if (!t) return;
    O.ERR_clear_error();
    O.SSL_shutdown(t->ssl);   /* close_notify; відповіді не чекаємо */
    ossl_drop(t);
    c->tls = NULL;
}

#else
/* ======================= Windows: SChannel ======================= */
#define SECURITY_WIN32
#include <windows.h>
#include <wincrypt.h>
#include <security.h>
#include <schannel.h>
#ifdef _MSC_VER
#pragma comment(lib, "secur32.lib")
#pragma comment(lib, "crypt32.lib")
#endif

#ifndef SECURITY_FLAG_IGNORE_REVOCATION
#define SECURITY_FLAG_IGNORE_REVOCATION 0x00000080
#endif
#ifndef SECURITY_FLAG_IGNORE_UNKNOWN_CA
#define SECURITY_FLAG_IGNORE_UNKNOWN_CA 0x00000100
#endif
#ifndef SECURITY_FLAG_IGNORE_WRONG_USAGE
#define SECURITY_FLAG_IGNORE_WRONG_USAGE 0x00000200
#endif
#ifndef SECURITY_FLAG_IGNORE_CERT_DATE_INVALID
#define SECURITY_FLAG_IGNORE_CERT_DATE_INVALID 0x00002000
#endif

struct NxhTls {
    CredHandle cred;
    CtxtHandle ctx;
    int have_cred, have_ctx;
    wchar_t *target;
    SecPkgContext_StreamSizes sizes;
    unsigned char *in;            /* зашифровані байти, ще не розібрані */
    size_t in_len, in_cap;
    unsigned char *plain;         /* розшифровані, ще не віддані */
    size_t plain_pos, plain_len, plain_cap;
    int eof;
};

#define ISC_FLAGS (ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY | \
                   ISC_REQ_EXTENDED_ERROR | ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM | \
                   ISC_REQ_MANUAL_CRED_VALIDATION)

static void sch_drop(NxhTls *t)
{
    if (t->have_ctx) DeleteSecurityContext(&t->ctx);
    if (t->have_cred) FreeCredentialsHandle(&t->cred);
    free(t->target);
    free(t->in);
    free(t->plain);
    free(t);
}

static void in_reserve(NxhTls *t, size_t extra)
{
    if (t->in_cap - t->in_len >= extra) return;
    while (t->in_cap - t->in_len < extra) t->in_cap = t->in_cap ? t->in_cap * 2 : 32768;
    t->in = realloc(t->in, t->in_cap);
}

/* надіслати вихідний токен рукостискання й звільнити його */
static int send_token(NxhConn *c, SecBuffer *b, char *err)
{
    int rc = 0;
    if (b->cbBuffer > 0 && b->pvBuffer) rc = nxh_raw_write(c->fd, b->pvBuffer, b->cbBuffer, TLS_TIMEOUT_MS, err);
    if (b->pvBuffer) FreeContextBuffer(b->pvBuffer);
    b->pvBuffer = NULL;
    b->cbBuffer = 0;
    return rc;
}

static void io_text(char *err, long r, const char *tmp)
{
    if (r == 0) snprintf(err, NXH_ERRLEN, "%s", MSG_EOF);
    else if (r == NXH_IO_TIMEOUT) {
        char t2[256];
        nxh_sock_errtext(WSAETIMEDOUT, t2, sizeof t2);
        snprintf(err, NXH_ERRLEN, "Unable to read data from the transport connection: %s.", t2);
    } else snprintf(err, NXH_ERRLEN, "Unable to read data from the transport connection: %s.", tmp);
}

/* цикл InitializeSecurityContext: рукостискання (first - перший виклик без
 * контексту) або повторне (SEC_I_RENEGOTIATE, дані вже в t->in) */
static int sch_loop(NxhConn *c, NxhTls *t, int first, char *err)
{
    SECURITY_STATUS st;
    int need_read = 0;
    if (first) {
        SecBuffer ob = { 0, SECBUFFER_TOKEN, NULL };
        SecBufferDesc od = { SECBUFFER_VERSION, 1, &ob };
        DWORD attr = 0;
        st = InitializeSecurityContextW(&t->cred, NULL, t->target, ISC_FLAGS, 0, 0, NULL, 0, &t->ctx, &od, &attr, NULL);
        if (st != SEC_I_CONTINUE_NEEDED) {
            if (ob.pvBuffer) FreeContextBuffer(ob.pvBuffer);
            snprintf(err, NXH_ERRLEN, "%s", MSG_AUTH);
            return 2;
        }
        t->have_ctx = 1;
        char tmp[NXH_ERRLEN];
        if (send_token(c, &ob, tmp) != 0) {
            snprintf(err, NXH_ERRLEN, "Unable to write data to the transport connection: %s.", tmp);
            return 2;
        }
        need_read = 1;
    } else need_read = t->in_len == 0;
    for (;;) {
        if (need_read) {
            char tmp[NXH_ERRLEN];
            in_reserve(t, 16384);
            long r = nxh_raw_read(c->fd, t->in + t->in_len, t->in_cap - t->in_len, TLS_TIMEOUT_MS, tmp);
            if (r <= 0) {
                io_text(err, r, tmp);
                return 2;
            }
            t->in_len += (size_t)r;
        }
        need_read = 1;
        SecBuffer ib[2] = { { (unsigned long)t->in_len, SECBUFFER_TOKEN, t->in }, { 0, SECBUFFER_EMPTY, NULL } };
        SecBufferDesc idd = { SECBUFFER_VERSION, 2, ib };
        SecBuffer ob = { 0, SECBUFFER_TOKEN, NULL };
        SecBufferDesc od = { SECBUFFER_VERSION, 1, &ob };
        DWORD attr = 0;
        st = InitializeSecurityContextW(&t->cred, &t->ctx, t->target, ISC_FLAGS, 0, 0, &idd, 0, NULL, &od, &attr, NULL);
        if (st == SEC_E_INCOMPLETE_MESSAGE) {
            if (ob.pvBuffer) FreeContextBuffer(ob.pvBuffer);
            continue;
        }
        char tmp[NXH_ERRLEN];
        if (send_token(c, &ob, tmp) != 0) {
            snprintf(err, NXH_ERRLEN, "Unable to write data to the transport connection: %s.", tmp);
            return 2;
        }
        if (st == SEC_I_INCOMPLETE_CREDENTIALS) {
            need_read = 0;   /* сервер просить сертифікат клієнта - продовжуємо без нього */
            continue;
        }
        if (st == SEC_E_OK || st == SEC_I_CONTINUE_NEEDED) {
            if (ib[1].BufferType == SECBUFFER_EXTRA && ib[1].cbBuffer > 0) {
                memmove(t->in, t->in + (t->in_len - ib[1].cbBuffer), ib[1].cbBuffer);
                t->in_len = ib[1].cbBuffer;
                need_read = 0;
            } else t->in_len = 0;
            if (st == SEC_E_OK) return 0;
            continue;
        }
        snprintf(err, NXH_ERRLEN, "%s", MSG_AUTH);
        return 2;
    }
}

/* ланцюжок і ім'я, як SslStream (CERT_TRUST_* -> X509ChainStatusFlags) */
static int sch_verify(NxhTls *t, char *err)
{
    PCCERT_CONTEXT cert = NULL;
    if (QueryContextAttributesW(&t->ctx, SECPKG_ATTR_REMOTE_CERT_CONTEXT, &cert) != SEC_E_OK || !cert) {
        snprintf(err, NXH_ERRLEN, "The remote certificate is invalid according to the validation procedure: RemoteCertificateNotAvailable");
        return 1;
    }
    LPSTR usage[1] = { (LPSTR)szOID_PKIX_KP_SERVER_AUTH };
    CERT_CHAIN_PARA cp;
    memset(&cp, 0, sizeof cp);
    cp.cbSize = sizeof cp;
    cp.RequestedUsage.dwType = USAGE_MATCH_TYPE_OR;
    cp.RequestedUsage.Usage.cUsageIdentifier = 1;
    cp.RequestedUsage.Usage.rgpszUsageIdentifier = usage;
    PCCERT_CHAIN_CONTEXT chain = NULL;
    if (!CertGetCertificateChain(NULL, cert, NULL, cert->hCertStore, &cp, 0, NULL, &chain) || !chain) {
        CertFreeCertificateContext(cert);
        verify_message(err, "PartialChain", 0);
        return 1;
    }
    char flags[256] = "";
    DWORD es = chain->TrustStatus.dwErrorStatus;
    static const struct { DWORD bit; const char *name; } map[] = {
        { CERT_TRUST_IS_NOT_TIME_VALID, "NotTimeValid" },
        { CERT_TRUST_IS_REVOKED, "Revoked" },
        { CERT_TRUST_IS_NOT_SIGNATURE_VALID, "NotSignatureValid" },
        { CERT_TRUST_IS_NOT_VALID_FOR_USAGE, "NotValidForUsage" },
        { CERT_TRUST_IS_UNTRUSTED_ROOT, "UntrustedRoot" },
        { CERT_TRUST_IS_CYCLIC, "Cyclic" },
        { CERT_TRUST_INVALID_BASIC_CONSTRAINTS, "InvalidBasicConstraints" },
        { CERT_TRUST_IS_PARTIAL_CHAIN, "PartialChain" },
    };
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++)
        if (es & map[i].bit) {
            if (flags[0]) strcat(flags, ", ");
            strcat(flags, map[i].name);
        }
    if (es && !flags[0]) strcpy(flags, "PartialChain");
    /* ім'я - окремо, з ігноруванням решти вад */
    HTTPSPolicyCallbackData pd;
    memset(&pd, 0, sizeof pd);
    pd.cbStruct = sizeof pd;
    pd.dwAuthType = AUTHTYPE_SERVER;
    pd.fdwChecks = SECURITY_FLAG_IGNORE_REVOCATION | SECURITY_FLAG_IGNORE_UNKNOWN_CA |
                   SECURITY_FLAG_IGNORE_WRONG_USAGE | SECURITY_FLAG_IGNORE_CERT_DATE_INVALID;
    pd.pwszServerName = t->target;
    CERT_CHAIN_POLICY_PARA pp;
    memset(&pp, 0, sizeof pp);
    pp.cbSize = sizeof pp;
    pp.pvExtraPolicyPara = &pd;
    CERT_CHAIN_POLICY_STATUS ps;
    memset(&ps, 0, sizeof ps);
    ps.cbSize = sizeof ps;
    int name_bad = 0;
    if (CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL, chain, &pp, &ps) && ps.dwError == (DWORD)CERT_E_CN_NO_MATCH)
        name_bad = 1;
    CertFreeCertificateChain(chain);
    CertFreeCertificateContext(cert);
    if (flags[0] || name_bad) {
        verify_message(err, flags, name_bad);
        return 1;
    }
    return 0;
}

int nxh_tls_client(NxhConn *c, const char *host, int verify, char *err)
{
    NxhTls *t = calloc(1, sizeof *t);
    t->target = nxh_wide(host);
    SCHANNEL_CRED sc;
    memset(&sc, 0, sizeof sc);
    sc.dwVersion = SCHANNEL_CRED_VERSION;
    sc.dwFlags = SCH_CRED_NO_DEFAULT_CREDS | SCH_CRED_MANUAL_CRED_VALIDATION | SCH_USE_STRONG_CRYPTO;
    if (AcquireCredentialsHandleW(NULL, (SEC_WCHAR *)UNISP_NAME_W, SECPKG_CRED_OUTBOUND, NULL, &sc, NULL, NULL,
                                  &t->cred, NULL) != SEC_E_OK) {
        sch_drop(t);
        snprintf(err, NXH_ERRLEN, "%s", MSG_AUTH);
        return 2;
    }
    t->have_cred = 1;
    int rc = sch_loop(c, t, 1, err);
    if (rc == 0 && QueryContextAttributesW(&t->ctx, SECPKG_ATTR_STREAM_SIZES, &t->sizes) != SEC_E_OK) {
        snprintf(err, NXH_ERRLEN, "%s", MSG_AUTH);
        rc = 2;
    }
    if (rc == 0 && verify) rc = sch_verify(t, err);
    if (rc != 0) {
        sch_drop(t);
        return rc;
    }
    c->tls = t;
    return 0;
}

long nxh_tls_read(NxhConn *c, void *p, size_t n, int timeout_ms, char *err)
{
    NxhTls *t = c->tls;
    for (;;) {
        if (t->plain_pos < t->plain_len) {
            size_t k = t->plain_len - t->plain_pos;
            if (k > n) k = n;
            memcpy(p, t->plain + t->plain_pos, k);
            t->plain_pos += k;
            return (long)k;
        }
        if (t->eof) return 0;
        int need_read = t->in_len == 0;
        if (!need_read) {
            SecBuffer b[4] = { { (unsigned long)t->in_len, SECBUFFER_DATA, t->in }, { 0, SECBUFFER_EMPTY, NULL },
                               { 0, SECBUFFER_EMPTY, NULL }, { 0, SECBUFFER_EMPTY, NULL } };
            SecBufferDesc d = { SECBUFFER_VERSION, 4, b };
            SECURITY_STATUS st = DecryptMessage(&t->ctx, &d, 0, NULL);
            if (st == SEC_E_INCOMPLETE_MESSAGE) need_read = 1;
            else if (st == SEC_E_OK || st == SEC_I_RENEGOTIATE || st == SEC_I_CONTEXT_EXPIRED) {
                t->plain_pos = t->plain_len = 0;
                size_t extra = 0;
                for (int i = 1; i < 4; i++) {
                    if (b[i].BufferType == SECBUFFER_DATA && b[i].cbBuffer > 0) {
                        if (t->plain_cap < b[i].cbBuffer) {
                            t->plain_cap = b[i].cbBuffer;
                            t->plain = realloc(t->plain, t->plain_cap);
                        }
                        memcpy(t->plain, b[i].pvBuffer, b[i].cbBuffer);
                        t->plain_len = b[i].cbBuffer;
                    }
                    if (b[i].BufferType == SECBUFFER_EXTRA) extra = b[i].cbBuffer;
                }
                if (extra) memmove(t->in, t->in + (t->in_len - extra), extra);
                t->in_len = extra;
                if (st == SEC_I_CONTEXT_EXPIRED) t->eof = 1;   /* close_notify */
                if (st == SEC_I_RENEGOTIATE && sch_loop(c, t, 0, err) != 0) return NXH_IO_ERR;
                continue;
            } else {
                nxh_sock_errtext((int)st, err, NXH_ERRLEN);
                return NXH_IO_ERR;
            }
        }
        in_reserve(t, 16384);
        long r = nxh_raw_read(c->fd, t->in + t->in_len, t->in_cap - t->in_len, timeout_ms, err);
        if (r <= 0) return r;   /* 0 - обрив (SslStream.Read теж дає 0) */
        t->in_len += (size_t)r;
    }
}

int nxh_tls_write(NxhConn *c, const void *p, size_t n, char *err)
{
    NxhTls *t = c->tls;
    size_t maxm = t->sizes.cbMaximumMessage;
    unsigned char *buf = malloc(t->sizes.cbHeader + maxm + t->sizes.cbTrailer);
    const unsigned char *q = p;
    while (n > 0) {
        size_t k = n < maxm ? n : maxm;
        memcpy(buf + t->sizes.cbHeader, q, k);
        SecBuffer b[4] = {
            { t->sizes.cbHeader, SECBUFFER_STREAM_HEADER, buf },
            { (unsigned long)k, SECBUFFER_DATA, buf + t->sizes.cbHeader },
            { t->sizes.cbTrailer, SECBUFFER_STREAM_TRAILER, buf + t->sizes.cbHeader + k },
            { 0, SECBUFFER_EMPTY, NULL } };
        SecBufferDesc d = { SECBUFFER_VERSION, 4, b };
        SECURITY_STATUS st = EncryptMessage(&t->ctx, 0, &d, 0);
        if (st != SEC_E_OK) {
            nxh_sock_errtext((int)st, err, NXH_ERRLEN);
            free(buf);
            return NXH_IO_ERR;
        }
        int rc = nxh_raw_write(c->fd, buf, b[0].cbBuffer + b[1].cbBuffer + b[2].cbBuffer, c->timeout_ms, err);
        if (rc != 0) {
            free(buf);
            return rc;
        }
        q += k;
        n -= k;
    }
    free(buf);
    return 0;
}

size_t nxh_tls_pending(NxhConn *c)
{
    return c->tls->plain_len - c->tls->plain_pos;
}

void nxh_tls_free(NxhConn *c)
{
    NxhTls *t = c->tls;
    if (!t) return;
    /* close_notify */
    DWORD type = SCHANNEL_SHUTDOWN;
    SecBuffer sb = { (unsigned long)sizeof type, SECBUFFER_TOKEN, &type };
    SecBufferDesc sd = { SECBUFFER_VERSION, 1, &sb };
    if (ApplyControlToken(&t->ctx, &sd) == SEC_E_OK) {
        SecBuffer ob = { 0, SECBUFFER_TOKEN, NULL };
        SecBufferDesc od = { SECBUFFER_VERSION, 1, &ob };
        DWORD attr = 0;
        SECURITY_STATUS st = InitializeSecurityContextW(&t->cred, &t->ctx, t->target, ISC_FLAGS, 0, 0, NULL, 0, NULL,
                                                        &od, &attr, NULL);
        char tmp[NXH_ERRLEN];
        if (st == SEC_E_OK || st == SEC_I_CONTEXT_EXPIRED) send_token(c, &ob, tmp);
        else if (ob.pvBuffer) FreeContextBuffer(ob.pvBuffer);
    }
    sch_drop(t);
    c->tls = NULL;
}
#endif
