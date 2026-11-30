#include <stdio.h>
#include <stdint.h>
int64_t nx_d12(int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t);
int64_t nx_narrow(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int8_t, uint16_t, int16_t, _Bool, uint32_t);
double nx_mixed(int64_t i1, double x1, int32_t i2, double x2, double x3, int64_t i3, double x4, double x5, int64_t i4, double x6,
                int64_t i5, double x7, int64_t i6, double x8, int64_t i7, float x9, double x10);
int64_t nx_call_c10(void *);
int64_t nx_call_cmix(void *, int64_t);
int64_t nx_call_calign(void *);

static int64_t c10(int64_t a, int64_t b, int64_t c, int64_t d, int64_t e, int64_t f, int64_t g, int64_t h, int64_t i, int64_t j) {
    return ((((((((a * 10 + b) * 10 + c) * 10 + d) * 10 + e) * 10 + f) * 10 + g) * 10 + h) * 10 + i) * 10 + j;
}
static int64_t cmix(int64_t i1, double x1, int64_t i2, double x2, int64_t i3, double x3, int64_t i4, double x4, int64_t i5, double x5,
                    int64_t i6, double x6, int64_t i7, double x7, double x8, double x9, int64_t i8) {
    double s = x1 + x2 * 2 + x3 * 4 + x4 * 8 + x5 * 16 + x6 * 32 + x7 * 64 + x8 * 128 + x9 * 256;
    return (int64_t)(s * 2) * 100000000 + i1 + i2 * 2 + i3 * 3 + i4 * 4 + i5 * 5 + i6 * 6 + i7 * 7 + i8 * 8;
}
/* стек вирівняно на 16 перед call: тоді в C rbp (після push rbp) кратний 16; повертає 1, якщо так */
static int64_t calign(int64_t a, int64_t b, int64_t c, int64_t d, int64_t e, int64_t f, int64_t g, int64_t h, int64_t i) {
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; (void)i;
    return ((uintptr_t)__builtin_frame_address(0) & 15) == 0;
}

int main(void) {
    int fails = 0;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL %s\n", m); fails++; } } while (0)
    CHECK(nx_d12(1, 2, 3, 4, 5, 6, 7, 8, 9, 0, 1, 2) == 123456789012LL, "12 цілих з C");
    CHECK(nx_narrow(1, 2, 3, 4, 5, 6, -7, 65535, -3, 1, 4000000000u) == 21 - 7000 + 65535 - 300000 + 4000000000LL + 1000000000000LL, "вузькі на стеку з C");
    CHECK(nx_narrow(0, 0, 0, 0, 0, 0, 127, 1, 32767, 0, 0) == 127000 + 1 + 3276700000LL, "вузькі на стеку з C (2)");
    double want = 3 + 5 * 2.0 + 7 * 4.0 + 11 * 8.0 + 13 * 16.0 + 17 * 32.0 + 19 * 64.0
                + 0.5 + 1.25 * 2 + 2.5 * 4 + 3.75 * 8 + 4.5 * 16 + 5.25 * 32 + 6.5 * 64 + 7.75 * 128 + 0.375 * 256 + 9.125 * 512;
    CHECK(nx_mixed(3, 0.5, 5, 1.25, 2.5, 7, 3.75, 4.5, 11, 5.25, 13, 6.5, 17, 7.75, 19, 0.375f, 9.125) == want, "змішані цілі й дробові з C");
    CHECK(nx_call_c10((void *)c10) == 1234567890LL, "callptr у C: 10 цілих");
    CHECK(nx_call_cmix((void *)cmix, 100) == cmix(100, 0.5, 101, 1.5, 102, 2.5, 103, 3.5, 104, 4.5, 105, 5.5, 106, 6.5, 7.5, 8.5, 107), "callptr у C: змішані");
    CHECK(nx_call_calign((void *)calign) == 111, "callptr у C: вирівнювання стека");
    printf(fails ? "C-зшивка (понад 6 аргументів): %d помилок\n" : "C-зшивка (понад 6 аргументів): OK%.0d\n", fails);
    return fails != 0;
}
