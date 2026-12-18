/* Той самий nxp_run, що в nyxvm.wasm, але зібраний звичайним cc - еталон для test/compare.js:
 *   native_main файл.nx [макс_інструкцій [макс_пам'яті]] < stdin */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int nxp_run(const char *src, size_t len, double max_insn, double max_mem);

int main(int argc, char **argv)
{
    if (argc < 2) { fputs("native_main файл.nx [інструкцій [пам'яті]]\n", stderr); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 2; }
    char *buf = NULL;
    size_t len = 0, cap = 0, n;
    char tmp[65536];
    while ((n = fread(tmp, 1, sizeof tmp, f)) > 0) {
        if (len + n + 1 > cap) { cap = (len + n + 1) * 2; buf = realloc(buf, cap); }
        memcpy(buf + len, tmp, n);
        len += n;
    }
    fclose(f);
    if (!buf) buf = calloc(1, 1);
    return nxp_run(buf, len, argc > 2 ? atof(argv[2]) : 0, argc > 3 ? atof(argv[3]) : 0);
}
