/* nxhost/deflate.h - стиснення deflate (RFC 1951) і розпакування deflate та
 * deflate64 без сторонніх бібліотек, плюс CRC-32 формату ZIP. Потокові:
 * вхід тягнеться колбеком read, вихід віддається колбеком write, тож розмір
 * файлу не обмежений пам'яттю. Використовує nxhost/zip.c. */
#ifndef NXHOST_DEFLATE_H
#define NXHOST_DEFLATE_H

#include <stddef.h>
#include <stdint.h>

/* CRC-32 (поліном 0xEDB88320, як у ZIP/zlib): crc = 0 на початку,
 * далі crc = zip_crc32(crc, дані, n) частинами. */
uint32_t zip_crc32(uint32_t crc, const void *data, size_t n);

/* read: до cap байтів у buf, повертає кількість; 0 - вхід скінчився,
 *       <0 - помилка читання.
 * write: n байтів виходу; 0 - далі, 1 - досить (вихід більше не
 *        потрібен), <0 - помилка запису. */
typedef long (*deflate_read_fn)(void *ctx, unsigned char *buf, size_t cap);
typedef int (*deflate_write_fn)(void *ctx, const unsigned char *data, size_t n);

/* Результати deflate_inflate. */
enum {
    INF_OK = 0,      /* дійшли до останнього блоку */
    INF_EOF = 1,     /* вхід скінчився раніше (обрізаний потік) */
    INF_STOP = 2,    /* write сказав «досить» */
    INF_DATA = 3,    /* зіпсовані дані */
    INF_IO = 4,      /* помилка read/write */
    INF_MEM = 5
};

/* Розпакувати сирий потік deflate (deflate64 != 0 - Deflate64, метод 9
 * ZIP: вікно 64 КБ, довжини до 65538). */
int deflate_inflate(int deflate64, deflate_read_fn rd, deflate_write_fn wr, void *ctx);
/* те саме; used (якщо не NULL) - скільки байтів входу з'їв потік: далі починається хвіст (gzip) */
int deflate_inflate_used(int deflate64, deflate_read_fn rd, deflate_write_fn wr, void *ctx, size_t *used);

/* Стиснути весь вхід у сирий потік deflate. 0 - гаразд, <0 - помилка
 * read/write чи пам'яті. */
int deflate_compress(deflate_read_fn rd, deflate_write_fn wr, void *ctx);

#endif
