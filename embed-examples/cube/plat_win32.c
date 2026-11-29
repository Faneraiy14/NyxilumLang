/* Вікно через Win32 GDI: буфер 32 біти -> StretchDIBits. */
#define WIN32_LEAN_AND_MEAN
#include "plat.h"
#include <windows.h>
#include <stdlib.h>

struct Plat {
    HWND hwnd;
    uint32_t *px;
    int w, h;
    int closed;
};

static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    Plat *p = (Plat *)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (m == WM_CLOSE || (m == WM_KEYDOWN && wp == VK_ESCAPE)) {
        if (p) p->closed = 1;
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

static wchar_t *to_wide(const char *utf8)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    wchar_t *w = malloc((size_t)n * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, n);
    return w;
}

Plat *plat_open(int w, int h, const char *title)
{
    HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = L"NyxCubeWindow";
    RegisterClassW(&wc);
    RECT r = { 0, 0, w, h };
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    wchar_t *t = to_wide(title);
    HWND hwnd = CreateWindowW(wc.lpszClassName, t, WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
                              r.right - r.left, r.bottom - r.top, NULL, NULL, inst, NULL);
    free(t);
    if (!hwnd) return NULL;
    Plat *p = calloc(1, sizeof *p);
    p->hwnd = hwnd;
    p->w = w;
    p->h = h;
    p->px = calloc((size_t)w * (size_t)h, 4);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)p);
    return p;
}

int plat_poll(Plat *p)
{
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return !p->closed;
}

uint32_t *plat_pixels(Plat *p) { return p->px; }
int plat_width(const Plat *p) { return p->w; }
int plat_height(const Plat *p) { return p->h; }

void plat_present(Plat *p)
{
    BITMAPINFO bi = { 0 };
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = p->w;
    bi.bmiHeader.biHeight = -p->h;   /* зверху вниз */
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    HDC dc = GetDC(p->hwnd);
    StretchDIBits(dc, 0, 0, p->w, p->h, 0, 0, p->w, p->h, p->px, &bi, DIB_RGB_COLORS, SRCCOPY);
    ReleaseDC(p->hwnd, dc);
}

void plat_title(Plat *p, const char *utf8)
{
    wchar_t *t = to_wide(utf8);
    SetWindowTextW(p->hwnd, t);
    free(t);
}

double plat_time(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
}

void plat_sleep_ms(int ms) { Sleep((DWORD)ms); }

void plat_close(Plat *p)
{
    DestroyWindow(p->hwnd);
    free(p->px);
    free(p);
}
