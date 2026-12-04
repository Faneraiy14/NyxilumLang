/* Найпростіше вікно з буфером пікселів: X11 (plat_x11.c) або Win32
 * (plat_win32.c). Частина прикладу, не nyxvm. */
#ifndef PLAT_H
#define PLAT_H
#include <stdint.h>

typedef struct Plat Plat;

Plat *plat_open(int w, int h, const char *title);   /* NULL - не вдалося */
int plat_poll(Plat *p);                             /* 0 - вікно закрили */
uint32_t *plat_pixels(Plat *p);                     /* 0xRRGGBB, рядок за рядком */
int plat_width(const Plat *p);
int plat_height(const Plat *p);
void plat_present(Plat *p);
void plat_title(Plat *p, const char *utf8);
double plat_time(void);                             /* секунди, монотонно */
void plat_sleep_ms(int ms);
void plat_close(Plat *p);
#endif
