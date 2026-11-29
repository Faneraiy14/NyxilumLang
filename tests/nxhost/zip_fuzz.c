/* zip_fuzz.c - libFuzzer для nx-next (H3.2): розпакування deflate/deflate64,
 * стиснення (круг стиснути -> розпакувати має повернути той самий вхід) і
 * читання архіву ZIP (центральний каталог, ZIP64, локальні заголовки,
 * розпакування записів). Шукає падіння, вихід за межі, зависання.
 *
 * Збирання й запуск - zip_fuzz.sh (clang -fsanitize=fuzzer,address,undefined
 * разом з nxhost/deflate.c, db_zip_io.c, util.c і ядром nyxvm). Перший байт входу вибирає режим. */
#include "../../nxhost/zip.c"
#include <unistd.h>

typedef struct { const uint8_t *p; size_t n, pos; } Src;
typedef struct { unsigned char *b; size_t n, cap; } Sink;
typedef struct { Src s; Sink k; } IO;   /* один контекст на обидва колбеки */
static long f_read(void *c, unsigned char *b, size_t cap)
{
    Src *s = &((IO *)c)->s;
    size_t k = s->n - s->pos;
    if (k > cap) k = cap;
    if (k > 7) k = 7 + (s->pos % 5);   /* дрібні порції - межі буфера */
    if (k > s->n - s->pos) k = s->n - s->pos;
    memcpy(b, s->p + s->pos, k);
    s->pos += k;
    return (long)k;
}
static int f_write(void *c, const unsigned char *p, size_t n)
{
    Sink *s = &((IO *)c)->k;
    if (s->n + n > s->cap) {
        if (s->n + n > (16u << 20)) return 1;   /* досить */
        s->cap = (s->n + n) * 2;
        s->b = realloc(s->b, s->cap);
    }
    memcpy(s->b + s->n, p, n);
    s->n += n;
    return 0;
}

static char g_dir[256];

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1) return 0;
    int mode = data[0] % 4;
    data++;
    size--;
    if (mode <= 1) {
        IO io = { { data, size, 0 }, { NULL, 0, 0 } };
        deflate_inflate(mode, f_read, f_write, &io);
        free(io.k.b);
    } else if (mode == 2) {
        IO c = { { data, size, 0 }, { NULL, 0, 0 } };
        if (deflate_compress(f_read, f_write, &c) != 0) abort();
        IO d = { { c.k.b, c.k.n, 0 }, { NULL, 0, 0 } };
        if (deflate_inflate(0, f_read, f_write, &d) != INF_OK) abort();
        if (d.k.n != size || (size && memcmp(d.k.b, data, size) != 0)) abort();
        free(c.k.b);
        free(d.k.b);
    } else {
        if (!g_dir[0]) snprintf(g_dir, sizeof g_dir, "%s/zip_fuzz_%d", getenv("ZIP_FUZZ_TMP") ? getenv("ZIP_FUZZ_TMP") : "/tmp", (int)getpid());
        char *e = nxh_mkdirs(g_dir);
        free(e);
        char zp[300], op[300];
        snprintf(zp, sizeof zp, "%s/in.zip", g_dir);
        snprintf(op, sizeof op, "%s/out.bin", g_dir);
        FILE *f = fopen(zp, "wb");
        fwrite(data, 1, size, f);
        fclose(f);
        char *err = NULL;
        ZArch *a = zip_open(zp, &err);
        free(err);
        if (a) {
            for (size_t i = 0; i < a->n && i < 8; i++) {
                ZEnt *z = &a->e[i];
                if (z->usize > (8u << 20) && z->method != 0) continue;
                (void)ent_is_dir(z);
                char *x = extract_to_file(a, z, op);
                free(x);
            }
            zarch_free(a);
        }
    }
    return 0;
}
