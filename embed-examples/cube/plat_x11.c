/* Вікно через Xlib: буфер 32 біти -> XPutImage. */
#define _POSIX_C_SOURCE 200809L
#include "plat.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct Plat {
    Display *d;
    Window win;
    GC gc;
    XImage *img;
    uint32_t *px;
    int w, h;
    Atom wm_delete;
};

Plat *plat_open(int w, int h, const char *title)
{
    Display *d = XOpenDisplay(NULL);
    if (!d) return NULL;
    int scr = DefaultScreen(d);
    Plat *p = calloc(1, sizeof *p);
    p->d = d;
    p->w = w;
    p->h = h;
    p->win = XCreateSimpleWindow(d, RootWindow(d, scr), 0, 0, (unsigned)w, (unsigned)h, 0,
                                 BlackPixel(d, scr), BlackPixel(d, scr));
    XSelectInput(d, p->win, ExposureMask | KeyPressMask | StructureNotifyMask);
    p->wm_delete = XInternAtom(d, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(d, p->win, &p->wm_delete, 1);
    p->gc = XCreateGC(d, p->win, 0, NULL);
    p->px = calloc((size_t)w * (size_t)h, 4);
    p->img = XCreateImage(d, DefaultVisual(d, scr), (unsigned)DefaultDepth(d, scr), ZPixmap, 0,
                          (char *)p->px, (unsigned)w, (unsigned)h, 32, 0);
    plat_title(p, title);
    XMapWindow(d, p->win);
    XFlush(d);
    return p;
}

int plat_poll(Plat *p)
{
    while (XPending(p->d)) {
        XEvent e;
        XNextEvent(p->d, &e);
        if (e.type == ClientMessage && (Atom)e.xclient.data.l[0] == p->wm_delete) return 0;
        if (e.type == KeyPress && XLookupKeysym(&e.xkey, 0) == XK_Escape) return 0;
    }
    return 1;
}

uint32_t *plat_pixels(Plat *p) { return p->px; }
int plat_width(const Plat *p) { return p->w; }
int plat_height(const Plat *p) { return p->h; }

void plat_present(Plat *p)
{
    XPutImage(p->d, p->win, p->gc, p->img, 0, 0, 0, 0, (unsigned)p->w, (unsigned)p->h);
    XFlush(p->d);
}

void plat_title(Plat *p, const char *utf8)
{
    Atom name = XInternAtom(p->d, "_NET_WM_NAME", False);
    Atom u8 = XInternAtom(p->d, "UTF8_STRING", False);
    XChangeProperty(p->d, p->win, name, u8, 8, PropModeReplace, (const unsigned char *)utf8, (int)strlen(utf8));
    XStoreName(p->d, p->win, utf8);
}

double plat_time(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

void plat_sleep_ms(int ms)
{
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}

void plat_close(Plat *p)
{
    p->img->data = NULL;   /* буфер наш - звільняємо самі */
    XDestroyImage(p->img);
    free(p->px);
    XFreeGC(p->d, p->gc);
    XDestroyWindow(p->d, p->win);
    XCloseDisplay(p->d);
    free(p);
}
