// ті самі п'ять задач, що в bench.nx (C; як C++ - той самий файл через g++)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

static int64_t now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000LL + t.tv_nsec; }

static int64_t fib(int64_t n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

static int64_t sieve(int64_t n) {
    uint8_t *s = (uint8_t *)malloc(n + 1);
    memset(s, 1, n + 1); s[0] = s[1] = 0;
    for (int64_t i = 2; i * i <= n; i++)
        if (s[i]) for (int64_t j = i * i; j <= n; j += i) s[j] = 0;
    int64_t c = 0;
    for (int64_t k = 0; k <= n; k++) c += s[k];
    free(s);
    return c;
}

static int64_t mandel(int64_t size, int64_t maxit) {
    int64_t inside = 0;
    for (int64_t y = 0; y < size; y++) {
        double ci = 2.0 * (double)y / (double)size - 1.0;
        for (int64_t x = 0; x < size; x++) {
            double cr = 2.5 * (double)x / (double)size - 2.0, zr = 0, zi = 0;
            int64_t it = 0;
            while (it < maxit && zr * zr + zi * zi <= 4.0) {
                double t = zr * zr - zi * zi + cr;
                zi = 2.0 * zr * zi + ci; zr = t; it++;
            }
            if (it == maxit) inside++;
        }
    }
    return inside;
}

static uint64_t fnv(int64_t rounds) {
    int64_t n = 1048576;
    uint8_t *b = (uint8_t *)malloc(n);
    for (int64_t i = 0; i < n; i++) b[i] = (uint8_t)((i * 7 + 3) & 255);
    uint64_t h = 14695981039346656037ULL;
    for (int64_t r = 0; r < rounds; r++)
        for (int64_t i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211ULL;
    free(b);
    return h;
}

static void qs(int64_t *a, int64_t lo, int64_t hi) {
    int64_t l = lo, h = hi;
    while (l < h) {
        int64_t p = a[(l + h) / 2], i = l, j = h;
        while (i <= j) {
            while (a[i] < p) i++;
            while (a[j] > p) j--;
            if (i <= j) { int64_t t = a[i]; a[i] = a[j]; a[j] = t; i++; j--; }
        }
        if (j - l < h - i) { qs(a, l, j); l = i; } else { qs(a, i, h); h = j; }
    }
}

static int64_t sortb(int64_t n) {
    int64_t *a = (int64_t *)malloc(n * 8);
    uint64_t x = 88172645463325252ULL;
    for (int64_t i = 0; i < n; i++) { x = x * 6364136223846793005ULL + 1442695040888963407ULL; a[i] = (int64_t)(x >> 20); }
    qs(a, 0, n - 1);
    int64_t c = 0;
    for (int64_t i = 0; i < n; i += 9973) c ^= a[i] + i;
    for (int64_t k = 1; k < n; k++) if (a[k - 1] > a[k]) c = -1;
    free(a);
    return c;
}

#define ROW(name, t0) printf("%s мс %lld\n", name, (long long)((now() - (t0)) / 1000000))

int main(void) {
    int64_t t = now();
    printf("fib(35) = %lld\n", (long long)fib(35)); ROW("fib", t);
    t = now(); printf("sieve(50M) = %lld\n", (long long)sieve(50000000)); ROW("sieve", t);
    t = now(); printf("mandel(1200) = %lld\n", (long long)mandel(1200, 200)); ROW("mandel", t);
    t = now(); printf("fnv(200 МБ) = %llu\n", (unsigned long long)fnv(200)); ROW("fnv", t);
    t = now(); printf("sort(5M) = %lld\n", (long long)sortb(5000000)); ROW("sort", t);
    return 0;
}
