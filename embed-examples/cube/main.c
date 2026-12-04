/* Приклад вбудовування nyxvm (EMBED_ROADMAP.md, Фаза E4): програма на C
 * відкриває вікно, а скрипт на NyxilumLang (кубик.nx) щокадру малює в ньому
 * обертовий куб через C-функції та об'єкт «Вікно».
 *
 *   cube [--frames N] [--ppm кадр.ppm] кубик.nxb
 *
 * --frames N - вийти після N кадрів (для CI); --ppm - зберегти останній
 * кадр. Код виходу: 0 - куб намальовано, 1 - помилка.
 *
 * Гаряче перезавантаження (Фаза E7): поки вікно відкрите, програма
 * стежить за вмістом файлу .nxb; новий байткод (nx build --bytecode ...) підхоплює
 * за чверть секунди без перезапуску, кут і лічильник кадрів (var state)
 * не скидаються. Зіпсований файл - працює стара версія. */
#include "nyxvm.h"
#include "plat.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Plat *g_plat;
static double g_t0;
static NyxClass *window_cls;

/* ---------- extern-функції (модуль api/вікно.nx) ---------- */
static int f_title(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)argc; (void)ret; (void)ud;
    plat_title(g_plat, nyx_to_string(vm, argv[0]));
    return NYX_OK;
}

static int f_time(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)vm; (void)argc; (void)argv; (void)ud;
    *ret = nyx_number(plat_time() - g_t0);
    return NYX_OK;
}

/* Підпис файлу для стеження - хеш вмісту (FNV-1a) і розмір: час зміни
 * файлової системи буває з точністю до секунди, а байткод - кілька КБ,
 * тож прочитати його 4 рази на секунду нічого не коштує. */
static int file_sig(const char *path, unsigned long long *hash, long long *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    unsigned long long h = 1469598103934665603ULL;
    long long n = 0;
    int c;
    while ((c = fgetc(f)) != EOF) { h = (h ^ (unsigned char)c) * 1099511628211ULL; n++; }
    fclose(f);
    *hash = h;
    *size = n;
    return 1;
}

/* ---------- методи об'єкта «Вікно» (argv[0] - саме вікно) ---------- */
static Plat *self_plat(NyxVal v) { return nyx_object_ptr(v, window_cls); }

static int m_width(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)vm; (void)argc; (void)ud;
    *ret = nyx_number(plat_width(self_plat(argv[0])));
    return NYX_OK;
}

static int m_height(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)vm; (void)argc; (void)ud;
    *ret = nyx_number(plat_height(self_plat(argv[0])));
    return NYX_OK;
}

static int m_clear(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)argc; (void)ret; (void)ud;
    if (!nyx_is_number(argv[1])) return nyx_raise(vm, "очистити(колір): колір - число 0xRRGGBB");
    Plat *p = self_plat(argv[0]);
    uint32_t c = (uint32_t)nyx_to_number(argv[1]);
    uint32_t *px = plat_pixels(p);
    size_t n = (size_t)plat_width(p) * (size_t)plat_height(p);
    for (size_t i = 0; i < n; i++) px[i] = c;
    return NYX_OK;
}

static int m_line(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, void *ud)
{
    (void)argc; (void)ret; (void)ud;
    for (int i = 1; i <= 5; i++)
        if (!nyx_is_number(argv[i])) return nyx_raise(vm, "лінія(x1, y1, x2, y2, колір): потрібні числа");
    Plat *p = self_plat(argv[0]);
    int x0 = (int)lround(nyx_to_number(argv[1])), y0 = (int)lround(nyx_to_number(argv[2]));
    int x1 = (int)lround(nyx_to_number(argv[3])), y1 = (int)lround(nyx_to_number(argv[4]));
    uint32_t c = (uint32_t)nyx_to_number(argv[5]);
    int w = plat_width(p), h = plat_height(p);
    uint32_t *px = plat_pixels(p);
    /* Брезенгем */
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (int guard = 0; guard < 100000; guard++) {
        if (x0 >= 0 && x0 < w && y0 >= 0 && y0 < h) px[(size_t)y0 * (size_t)w + (size_t)x0] = c;
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
    return NYX_OK;
}

static void save_ppm(Plat *p, const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) return;
    int w = plat_width(p), h = plat_height(p);
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    const uint32_t *px = plat_pixels(p);
    for (int i = 0; i < w * h; i++) {
        unsigned char rgb[3] = { (unsigned char)(px[i] >> 16), (unsigned char)(px[i] >> 8), (unsigned char)px[i] };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    int max_frames = 0;
    const char *ppm = NULL, *nxb = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) max_frames = atoi(argv[++i]);
        else if (strcmp(argv[i], "--ppm") == 0 && i + 1 < argc) ppm = argv[++i];
        else nxb = argv[i];
    }
    if (!nxb) { fprintf(stderr, "використання: cube [--frames N] [--ppm файл] кубик.nxb\n"); return 1; }

    NyxVM *vm = nyx_new();
    /* пісочниця (E6): дозволів на файли/stdin/exit не даємо (за замовчуванням
     * їх нема); скрипт, що завис чи роздув пам'ять, зупиниться з помилкою,
     * а вікно житиме далі. 5 млн інструкцій на кадр - з великим запасом. */
    nyx_set_limits(vm, 5000000, (size_t)64 << 20);
    /* реєстрація - до завантаження: nyx_load_* звіряє extern-функції */
    nyx_register(vm, "заголовок", 1, f_title, NULL);
    nyx_register(vm, "час", 0, f_time, NULL);
    window_cls = nyx_class_new(vm, "Вікно", NULL, NULL);
    nyx_class_method(window_cls, "ширина", 0, m_width, NULL);
    nyx_class_method(window_cls, "висота", 0, m_height, NULL);
    nyx_class_method(window_cls, "очистити", 1, m_clear, NULL);
    nyx_class_method(window_cls, "лінія", 5, m_line, NULL);
    if (nyx_load_file(vm, nxb) != NYX_OK) {
        fprintf(stderr, "скрипт не завантажився: %s\n", nyx_error(vm));
        nyx_free(vm);
        return 1;
    }

    g_plat = plat_open(640, 480, "Кубик на NyxilumLang");
    if (!g_plat) { fprintf(stderr, "не вдалося відкрити вікно\n"); nyx_free(vm); return 1; }
    g_t0 = plat_time();

    if (nyx_run(vm) != NYX_OK) {
        fprintf(stderr, "помилка скрипта: %s\n", nyx_error(vm));
        plat_close(g_plat);
        nyx_free(vm);
        return 1;
    }
    /* вікно - об'єкт програми в скрипті; закріплене, бо C тримає його між кадрами */
    NyxVal win = nyx_object(vm, window_cls, g_plat);
    int pin = nyx_pin(vm, win);

    int frames = 0, script_ok = 1;
    double last = plat_time(), last_check = last;
    unsigned long long seen_hash = 0;
    long long seen_size = 0;
    file_sig(nxb, &seen_hash, &seen_size);
    while (plat_poll(g_plat)) {
        double now = plat_time(), dt = now - last;
        last = now;
        NyxVal args[2] = { nyx_pinned(vm, pin), nyx_number(max_frames ? 1.0 / 60.0 : dt) };
        if (script_ok && nyx_call(vm, "кадр", 2, args, NULL) != NYX_OK) {
            /* помилка скрипта не валить програму: показуємо й живемо далі */
            fprintf(stderr, "помилка в кадр(): %s\n", nyx_error(vm));
            plat_title(g_plat, "помилка скрипта - див. термінал");
            script_ok = 0;
        }
        plat_present(g_plat);
        frames++;
        /* стеження за скриптом: раз на чверть секунди */
        unsigned long long hs;
        long long sz;
        if (now - last_check >= 0.25 && file_sig(nxb, &hs, &sz)) {
            last_check = now;
            if (hs != seen_hash || sz != seen_size) {
                seen_hash = hs;
                seen_size = sz;
                if (nyx_reload_file(vm, nxb) == NYX_OK) {
                    printf("[%.2f с] скрипт перезавантажено\n", now - g_t0);
                    script_ok = 1;   /* виправлений скрипт оживає */
                } else {
                    fprintf(stderr, "[%.2f с] новий скрипт не завантажився, працює старий: %s\n", now - g_t0, nyx_error(vm));
                }
                fflush(stdout);
            }
        }
        if (max_frames && frames >= max_frames) break;
        /* залишок кадру (~16 мс) - збирачу частинами, решта - сон */
        double spent = plat_time() - now;
        if (spent < 0.012) nyx_gc_step(vm, 1000);
        spent = plat_time() - now;
        if (spent < 0.016) plat_sleep_ms((int)((0.016 - spent) * 1000));
    }

    /* перевірка для CI: намальовано щось, окрім фону */
    const uint32_t *px = plat_pixels(g_plat);
    long drawn = 0;
    for (int i = 0; i < plat_width(g_plat) * plat_height(g_plat); i++) drawn += px[i] != px[0];
    if (ppm) save_ppm(g_plat, ppm);
    NyxGcInfo gi;
    nyx_gc_info(vm, &gi);
    printf("кадрів: %d, пікселів куба: %ld, купа: %zu Б, макс. пауза збирача: %.1f мкс\n",
           frames, drawn, gi.bytes, gi.max_pause_us);

    nyx_unpin(vm, pin);
    nyx_free(vm);
    plat_close(g_plat);
    return (script_ok && drawn > 500) ? 0 : 1;
}
