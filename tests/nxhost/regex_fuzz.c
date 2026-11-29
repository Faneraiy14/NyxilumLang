/* Диференційний фазинг regex: nxhost/regex.c (tests/nxhost/regex_fuzz.sh).
 * Читає випадки (regex_fuzz_gen.py) і друкує те саме, що regex_fuzz.cs на
 * .NET: усі збіги з групами, результат заміни або текст помилки шаблону.
 *   regex_fuzz випадки.txt */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../nxhost/regex.h"

/* рядок збігів (друкується лише якщо пошук не впав у ліміт) */
static char *mb;
static size_t mlen, mcap;
static void mput(const char *t)
{
    size_t n = strlen(t);
    if (mlen + n + 1 > mcap) {
        mcap = (mlen + n + 1) * 2;
        mb = realloc(mb, mcap);
    }
    memcpy(mb + mlen, t, n + 1);
    mlen += n;
}

static int32_t dec(const char *h, size_t n, uint16_t *out)
{
    int32_t k = 0;
    for (size_t i = 0; i + 4 <= n; i += 4) {
        char b[5];
        memcpy(b, h + i, 4);
        b[4] = 0;
        out[k++] = (uint16_t)strtol(b, NULL, 16);
    }
    return k;
}

int main(int argc, char **argv)
{
    static char line[1 << 20];
    static uint16_t pat[1 << 18], inp[1 << 18], rep[1 << 18];
    FILE *f = argc == 2 ? fopen(argv[1], "r") : NULL;
    if (!f) { fputs("Використання: regex_fuzz випадки.txt\n", stderr); return 2; }
    while (fgets(line, sizeof line, f)) {
        char *t1 = strchr(line, '\t'), *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        if (!t2) continue;
        char *end = line + strlen(line);
        while (end > line && (end[-1] == '\n' || end[-1] == '\r')) end--;
        int32_t np = dec(line, (size_t)(t1 - line), pat);
        int32_t ni = dec(t1 + 1, (size_t)(t2 - t1 - 1), inp);
        int32_t nr = dec(t2 + 1, (size_t)(end - t2 - 1), rep);
        char *err;
        NxRegex *re = nxre_compile(pat, np, &err);
        if (!re) {
            for (char *c = err; *c; c++) if (*c == '\n') *c = ' ';
            printf("E:%s\n", err);
            free(err);
            continue;
        }
        int32_t G = nxre_groups(re);
        int32_t *caps = malloc(sizeof(int32_t) * 2 * (size_t)G);
        /* збіги - як Regex.Matches: після порожнього збігу - на 1 далі */
        char t[64];
        mlen = 0;
        mput("M:");
        int32_t pos = 0, prevlen = -1;
        int r = 0;
        for (;;) {
            int32_t from = pos;
            if (prevlen == 0) {
                if (pos == ni) break;
                from = pos + 1;
            }
            r = nxre_exec(re, inp, ni, from, pos, caps);
            if (r <= 0) break;
            snprintf(t, sizeof t, "%d,%d", (int)caps[0], (int)(caps[1] - caps[0]));
            mput(t);
            for (int32_t g = 1; g < G; g++) {
                if (caps[2 * g] >= 0) snprintf(t, sizeof t, "[%d,%d]", (int)caps[2 * g], (int)(caps[2 * g + 1] - caps[2 * g]));
                else snprintf(t, sizeof t, "[-]");
                mput(t);
            }
            mput(" ");
            pos = caps[1];
            prevlen = caps[1] - caps[0];
        }
        if (r < 0) {
            puts("TIMEOUT");
        } else {
            uint16_t *o;
            int32_t on;
            char *e2;
            int rr = nxre_replace(re, inp, ni, rep, nr, &o, &on, &e2);
            printf("%s R:", mb);
            if (rr == 0) {
                for (int32_t i = 0; i < on; i++) printf("%04X", o[i]);
                free(o);
            } else if (rr == -2) {
                printf("E:%s", e2);
                free(e2);
            } else printf("TIMEOUT");
            putchar('\n');
        }
        free(caps);
        nxre_free(re);
    }
    fclose(f);
    free(mb);
    return 0;
}
