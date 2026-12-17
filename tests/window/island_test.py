#!/usr/bin/env python3
"""island_test.py - вікно-острівець нового nx (lib/window.nx: surfaceSetBounds, surfaceScreenSize, surfaceOnTop,
surfaceSkipTaskbar, surfaceAllDesktops, surfaceRoundCorners, surfacePanel, surfaceSmooth, surfaceAppId, surfaceIcon,
surfaceReserve, surfacePosition, події focus/blur; nxhost-nx/hostx11.nx).
1) без вікна: стан, розмір через подію resize, помилки аргументів (island_headless.nx);
2) X11 на своєму Xvfb з підставним менеджером вікон: поки менеджер вікна не веде (нема WM_STATE) - стан у
   властивостях _NET_WM_STATE і _NET_WM_DESKTOP, місце й розмір - WM_NORMAL_HINTS і ConfigureRequest, круглі
   кути - форма SHAPE; коли веде - запити ClientMessage _NET_WM_STATE / _NET_WM_DESKTOP, кути знято.
Запуск: python3 tests/window/island_test.py /шлях/nx   (без Xvfb чи python-xlib - частина 2 пропускається)
"""
import os, subprocess, sys, tempfile, time, shutil, threading

HERE = os.path.dirname(os.path.abspath(__file__))
NX = sys.argv[1]
fails = 0

def check(name, got, want):
    global fails
    if got == want:
        print("  OK", name)
    else:
        fails += 1
        print("  ПРОВАЛ", name, "- маємо", repr(got), "чекали", repr(want))

env = dict(os.environ, NX_HEADLESS="1", NX_NO_CACHE="1")
r = subprocess.run([NX, os.path.join(HERE, "island_headless.nx")], capture_output=True, text=True, env=env, timeout=60)
check("без вікна: стан, resize, помилки", r.stdout.splitlines(), [
    "1920x1080", "False False False 0", "False", "True", "760 8 True True True 20", "200x40", "resize 400x120", "400x120",
    "True", "False 0", "11", "400x120", "400x120", "3 1 1 1920x1080", "False True True", "3",
    "none 0", "top 52", "left 70", "none 0", "3 1", "5"])

def x11_part():
    if not shutil.which("Xvfb"):
        print("  x11: Xvfb нема - пропущено")
        return
    try:
        from Xlib import display, X
        from Xlib.ext import xtest
    except ImportError:
        print("  x11: python-xlib нема - пропущено")
        return
    tmp = tempfile.mkdtemp()
    rfd, wfd = os.pipe()
    xv = subprocess.Popen(["Xvfb", "-displayfd", str(wfd), "-screen", "0", "1024x768x24", "-nolisten", "tcp"],
                          pass_fds=(wfd,), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    os.close(wfd)
    num = os.read(rfd, 32).decode().strip()
    os.close(rfd)
    app = None
    try:
        dpy = ":" + num
        d = display.Display(dpy)
        root = d.screen().root
        root.change_attributes(event_mask=X.SubstructureRedirectMask | X.SubstructureNotifyMask)
        A = d.intern_atom
        chk = root.create_window(0, 0, 1, 1, 0, X.CopyFromParent)
        root.change_property(A("_NET_SUPPORTING_WM_CHECK"), A("WINDOW"), 32, [chk.id])
        chk.change_property(A("_NET_SUPPORTING_WM_CHECK"), A("WINDOW"), 32, [chk.id])
        root.change_property(A("_NET_CURRENT_DESKTOP"), A("CARDINAL"), 32, [2])
        d.sync()
        e2 = dict(os.environ, DISPLAY=dpy, XAUTHORITY=os.path.join(tmp, "немає"), NX_NO_CACHE="1")
        e2.pop("NX_HEADLESS", None)
        app = subprocess.Popen([NX, os.path.join(HERE, "island.nx")], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               text=True, env=e2)
        lines = []
        def reader():
            for ln in app.stdout:
                lines.append(ln.strip())
        th = threading.Thread(target=reader, daemon=True)
        th.start()
        win = None
        msgs = []
        configs = []
        phase = 0
        after = None
        typ_after = None
        strut_after = None
        cls_after = None
        icon_after = None
        end = time.time() + 25
        def atoms(prop):
            p = win.get_full_property(A(prop), X.AnyPropertyType)
            return sorted(d.get_atom_name(a) for a in p.value) if p else None
        while time.time() < end:
            while d.pending_events():
                ev = d.next_event()
                if ev.type == X.MapRequest:
                    ev.window.map()
                    win = ev.window
                    d.sync()
                elif ev.type == X.ConfigureRequest:
                    configs.append((ev.x, ev.y, ev.width, ev.height))
                    ev.window.configure(x=ev.x, y=ev.y, width=ev.width, height=ev.height)
                    d.sync()
                elif ev.type == X.ClientMessage:
                    fmt, data = ev.data
                    name = d.get_atom_name(ev.client_type)
                    vals = [d.get_atom_name(v) if 0 < v < 1000000 and name == "_NET_WM_STATE" and i in (1, 2) else v for i, v in enumerate(data[:5])]
                    msgs.append([name] + vals)
            if phase == 0 and any(l.startswith("p1") for l in lines) and win is not None:
                phase = 1
                check("розмір екрана", lines[0], "screen 1024 768")
                check("крок 1: розмір після ConfigureRequest", [l for l in lines if l.startswith("p1")], ["p1 300 50"])
                check("крок 1: ConfigureRequest (по центру вгорі)", configs[-1:], [(362, 8, 300, 50)])
                check("крок 1: _NET_WM_STATE у властивості", atoms("_NET_WM_STATE"), sorted([
                    "_NET_WM_STATE_ABOVE", "_NET_WM_STATE_SKIP_TASKBAR", "_NET_WM_STATE_SKIP_PAGER", "_NET_WM_STATE_STICKY"]))
                check("крок 1: вікно-панель", atoms("_NET_WM_WINDOW_TYPE"), ["_NET_WM_WINDOW_TYPE_DOCK"])
                check("крок 1: місце вікна на екрані", [l for l in lines if l.startswith("pos")], ["pos 362 8"])
                sp = win.get_full_property(A("_NET_WM_STRUT_PARTIAL"), X.AnyPropertyType)
                check("крок 1: смуга вгорі на всю ширину (_NET_WM_STRUT_PARTIAL)", list(sp.value) if sp else None,
                      [0, 0, 66, 0, 0, 0, 0, 0, 0, 1023, 0, 0])
                so = win.get_full_property(A("_NET_WM_STRUT"), X.AnyPropertyType)
                check("крок 1: смуга вгорі (_NET_WM_STRUT)", list(so.value) if so else None, [0, 0, 66, 0])
                check("крок 1: WM_CLASS із заголовка", win.get_wm_class(), ("nx-island-test", "nx-island-test"))
                desk = win.get_full_property(A("_NET_WM_DESKTOP"), X.AnyPropertyType)
                check("крок 1: _NET_WM_DESKTOP у властивості", list(desk.value) if desk else None, [0xFFFFFFFF])
                hints = win.get_full_property(A("WM_NORMAL_HINTS"), X.AnyPropertyType)
                check("крок 1: WM_NORMAL_HINTS (USPosition|USSize|PPosition|PSize, місце, розмір)",
                      list(hints.value[:5]) if hints else None, [15, 362, 8, 300, 50])
                rects = win.shape_get_rectangles(0).rectangles
                def inside(x, y):
                    return any(r.x <= x < r.x + r.width and r.y <= y < r.y + r.height for r in rects)
                pts = [(0, 0), (299, 0), (0, 49), (299, 49), (1, 1), (0, 5), (1, 5), (150, 0), (150, 49), (0, 25), (299, 25), (150, 25)]
                check("крок 1: форма SHAPE - кути зрізано радіусом 10", [inside(x, y) for x, y in pts],
                      [False, False, False, False, False, False, True, True, True, True, True, True])
                # менеджер вікон «бере» вікно (WM_STATE) - далі лише запити ClientMessage
                win.change_property(A("WM_STATE"), A("WM_STATE"), 32, [1, 0])
                d.sync()
                msgs.clear()
                # фокус вікну і назад кореневому: програма друкує focus і blur
                d.set_input_focus(win, X.RevertToParent, X.CurrentTime)
                d.sync()
                time.sleep(0.3)
                d.set_input_focus(root, X.RevertToParent, X.CurrentTime)
                d.sync()
                time.sleep(0.3)
                pos = win.translate_coords(root, 0, 0)
                xtest.fake_input(d, X.MotionNotify, x=-pos.x + 20, y=-pos.y + 20)
                xtest.fake_input(d, X.ButtonPress, 1)
                xtest.fake_input(d, X.ButtonRelease, 1)
                d.sync()
            if phase == 1 and any(l.startswith("p2") for l in lines):
                time.sleep(0.2)
                after = sorted((r.x, r.y, r.width, r.height) for r in win.shape_get_rectangles(0).rectangles)
                typ_after = atoms("_NET_WM_WINDOW_TYPE")
                sp = win.get_full_property(A("_NET_WM_STRUT_PARTIAL"), X.AnyPropertyType)
                strut_after = list(sp.value) if sp else None
                cls_after = win.get_wm_class()
                ic = win.get_full_property(A("_NET_WM_ICON"), X.AnyPropertyType)
                icon_after = None
                if ic:
                    v = list(ic.value)
                    icon_after = [len(v), v[0], v[1], v[2 + 64 * 64], v[3 + 64 * 64], v[2] >> 24, hex(v[2] & 0xffffff), v[2 + 64 * 63 + 63] >> 24]
                while d.pending_events():
                    ev = d.next_event()
                    if ev.type == X.ClientMessage:
                        fmt, data = ev.data
                        msgs.append([d.get_atom_name(ev.client_type)] + list(data[:5]))
                break
            time.sleep(0.02)
        app.wait(timeout=20)
        th.join(timeout=5)
        app = None
        check("вивід програми", lines, ["screen 1024 768", "pos 362 8", "p1 300 50", "focus", "blur", "p2 120 30"])
        check("крок 2: смугу віддано", strut_after, [0] * 12)
        check("крок 2: знову звичайне вікно", typ_after, ["_NET_WM_WINDOW_TYPE_NORMAL"])
        check("крок 2: WM_CLASS від surfaceAppId", cls_after, ("nx-island", "NX Island"))
        check("крок 2: _NET_WM_ICON 64 і 32 (довжина, розміри, альфа й колір кута, прозорий кут)", icon_after,
              [4 + 64 * 64 + 32 * 32, 64, 64, 32, 32, 255, "0xff0000", 0])
        check("крок 2: запити менеджеру вікон", msgs, [
            ["_NET_WM_STATE", 0, "_NET_WM_STATE_ABOVE", 0, 1, 0],
            ["_NET_WM_STATE", 0, "_NET_WM_STATE_SKIP_TASKBAR", "_NET_WM_STATE_SKIP_PAGER", 1, 0],
            ["_NET_WM_STATE", 0, "_NET_WM_STATE_STICKY", 0, 1, 0],
            ["_NET_WM_DESKTOP", 2, 1, 0, 0, 0],
        ])
        check("крок 2: ConfigureRequest", configs[-1:], [(10, 20, 120, 30)])
        check("крок 2: форму знято (один прямокутник на все вікно)", after, [(0, 0, 120, 30)])
    finally:
        if app is not None:
            app.kill()
        xv.kill()
        xv.wait()
        shutil.rmtree(tmp, ignore_errors=True)

x11_part()
print("island_test:", "OK" if fails == 0 else "ПРОВАЛІВ %d" % fails)
sys.exit(1 if fails else 0)
