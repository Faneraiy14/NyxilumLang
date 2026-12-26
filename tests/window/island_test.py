#!/usr/bin/env python3
"""island_test.py - вікно-острівець нового nx (lib/window.nx: surfaceSetBounds, surfaceScreenSize, surfaceOnTop,
surfaceSkipTaskbar, surfaceAllDesktops, surfaceRoundCorners, surfacePanel, surfaceSmooth, surfaceAppId, surfaceIcon,
surfaceReserve, surfacePosition, surfaceShape, події focus/blur; nxhost-nx/hostx11.nx).
1) без вікна: стан, розмір через подію resize, помилки аргументів (island_headless.nx);
2) X11 на своєму Xvfb з підставним менеджером вікон: поки менеджер вікна не веде (нема WM_STATE) - стан у
   властивостях _NET_WM_STATE і _NET_WM_DESKTOP, місце й розмір - WM_NORMAL_HINTS і ConfigureRequest, круглі
   кути - форма SHAPE; коли веде - запити ClientMessage _NET_WM_STATE / _NET_WM_DESKTOP, кути знято; далі видимий
   прямокутник surfaceShape - SHAPE зі зсувом (прямі й круглі кути, обрізаний вікном, після resize, знято);
3) вікно з альфою (surfaceSmooth, на Xvfb є «композитор»): поза surfaceShape клік іде вікну під ним (ShapeInput).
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
    "none 0", "top 52", "left 70", "none 0", "3 1", "5",
    "True", "10 4 120.5 30", "-20 900", "True", "True", "4", "True",
    "mousemove 2;mouseleave;mousemove 3;"])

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
    num = os.fdopen(os.dup(rfd)).readline().strip()   # увесь рядок: закрити раніше - і Xvfb впаде на записі "\n"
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
        configs_p2 = None
        msgs_p2 = None
        shapes = {}
        end = time.time() + 30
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
                configs_p2 = configs[-1:]
                msgs_p2 = list(msgs)
                phase = 2
            # видимий прямокутник (surfaceShape): форму читаємо на кожному кроці p3..p7
            if phase == 2:
                for k in ("p3", "p4", "p5", "p6", "p7"):
                    if k not in shapes and any(l.startswith(k) for l in lines):
                        time.sleep(0.2)
                        shapes[k] = sorted((r.x, r.y, r.width, r.height) for r in win.shape_get_rectangles(0).rectangles)
                if "p7" in shapes:
                    break
            time.sleep(0.02)
        app.wait(timeout=20)
        th.join(timeout=5)
        app = None
        check("вивід програми", lines, ["screen 1024 768", "pos 362 8", "p1 300 50", "focus", "blur", "p2 120 30",
                                        "p3", "p4", "p5", "p6 150", "p7"])
        check("крок 2: смугу віддано", strut_after, [0] * 12)
        check("крок 2: знову звичайне вікно", typ_after, ["_NET_WM_WINDOW_TYPE_NORMAL"])
        check("крок 2: WM_CLASS від surfaceAppId", cls_after, ("nx-island", "NX Island"))
        check("крок 2: _NET_WM_ICON 64 і 32 (довжина, розміри, альфа й колір кута, прозорий кут)", icon_after,
              [4 + 64 * 64 + 32 * 32, 64, 64, 32, 32, 255, "0xff0000", 0])
        check("крок 2: запити менеджеру вікон", msgs_p2, [
            ["_NET_WM_STATE", 0, "_NET_WM_STATE_ABOVE", 0, 1, 0],
            ["_NET_WM_STATE", 0, "_NET_WM_STATE_SKIP_TASKBAR", "_NET_WM_STATE_SKIP_PAGER", 1, 0],
            ["_NET_WM_STATE", 0, "_NET_WM_STATE_STICKY", 0, 1, 0],
            ["_NET_WM_DESKTOP", 2, 1, 0, 0, 0],
        ])
        check("крок 2: ConfigureRequest", configs_p2, [(10, 20, 120, 30)])
        check("крок 2: форму знято (один прямокутник на все вікно)", after, [(0, 0, 120, 30)])
        check("surfaceShape: прямі кути - один прямокутник зі зсувом", shapes.get("p3"), [(10, 5, 60, 20)])
        p4 = shapes.get("p4") or []
        def in4(x, y):
            return any(rx <= x < rx + rw and ry <= y < ry + rh for rx, ry, rw, rh in p4)
        check("surfaceShape: круглі кути радіуса 6 у прямокутнику (межі й точки)",
              [min((r[0] for r in p4), default=None), max((r[0] + r[2] for r in p4), default=None),
               min((r[1] for r in p4), default=None), max((r[1] + r[3] for r in p4), default=None),
               [in4(x, y) for x, y in [(10, 5), (13, 5), (14, 5), (65, 5), (66, 5), (10, 11), (9, 15), (69, 15), (70, 15),
                                       (40, 4), (40, 24), (40, 25), (69, 24), (14, 24)]]],
              [10, 70, 5, 25, [False, False, True, True, False, True, False, True, False, False, True, False, False, True]])
        check("surfaceShape: обрізано межами вікна", shapes.get("p5"), [(100, 20, 20, 10)])
        check("surfaceShape: після зміни розміру вікна - знову обрізано", shapes.get("p6"), [(100, 20, 50, 10)])
        check("surfaceShape: знято (усе вікно)", shapes.get("p7"), [(0, 0, 150, 30)])
    finally:
        if app is not None:
            app.kill()
        xv.kill()
        xv.wait()
        shutil.rmtree(tmp, ignore_errors=True)

def argb_part():
    """вікно з альфою: форма для миші (ShapeInput) - видимий прямокутник, клік поза ним дістає вікно під ним"""
    if not shutil.which("Xvfb"):
        return
    try:
        from Xlib import display, X
        from Xlib.ext import xtest
    except ImportError:
        return
    rfd, wfd = os.pipe()
    xv = subprocess.Popen(["Xvfb", "-displayfd", str(wfd), "-screen", "0", "800x600x24", "-nolisten", "tcp"],
                          pass_fds=(wfd,), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    os.close(wfd)
    num = os.fdopen(os.dup(rfd)).readline().strip()   # увесь рядок: закрити раніше - і Xvfb впаде на записі "\n"
    os.close(rfd)
    app = None
    tmp = tempfile.mkdtemp()
    try:
        d = display.Display(":" + num)
        root = d.screen().root
        under = root.create_window(0, 0, 800, 600, 0, X.CopyFromParent, event_mask=X.ButtonPressMask)
        under.map()
        # «композитор»: власник _NET_WM_CM_S0 - тоді nx бере вікно 32 біти з альфою
        under.set_selection_owner(d.intern_atom("_NET_WM_CM_S0"), X.CurrentTime)
        d.sync()
        e = dict(os.environ, DISPLAY=":" + num, NX_NO_CACHE="1", HOME=tmp)
        e.pop("NX_HEADLESS", None)
        e.pop("WAYLAND_DISPLAY", None)
        app = subprocess.Popen([NX, os.path.join(HERE, "island_argb.nx")], stdout=subprocess.PIPE, text=True, env=e)
        lines, got = [], {}
        th = threading.Thread(target=lambda: [lines.append(l.strip()) for l in app.stdout], daemon=True)
        th.start()
        end = time.time() + 40
        while time.time() < end and len(got) < 4:
            for k in ("a1", "a2", "a3", "a4"):
                if k in lines and k not in got:
                    time.sleep(0.2)
                    win = [w for w in root.query_tree().children if w.id != under.id and w.get_attributes().map_state == X.IsViewable
                           and w.get_geometry().depth == 32]
                    if not win:
                        got[k] = "нема вікна з альфою"
                        open(os.path.join(tmp, k), "w").close()
                        continue
                    g = win[0].get_geometry()
                    rects = sorted((r.x, r.y, r.width, r.height) for r in win[0].shape_get_rectangles(2).rectangles)
                    while d.pending_events():
                        d.next_event()
                    # клік у лівий верхній кут вікна (5, 5) і в середину видимого (60, 30)
                    hits = []
                    for px, py in ((5, 5), (60, 30)):
                        xtest.fake_input(d, X.MotionNotify, x=g.x + px, y=g.y + py)
                        xtest.fake_input(d, X.ButtonPress, 1)
                        xtest.fake_input(d, X.ButtonRelease, 1)
                        d.sync()
                        time.sleep(0.1)
                        n = 0
                        while d.pending_events():
                            n += d.next_event().type == X.ButtonPress
                        hits.append(n)
                    got[k] = (g.depth, rects, hits)
                    open(os.path.join(tmp, k), "w").close()
            time.sleep(0.02)
        # тягнення за межі вікна: поки кнопку натиснуто, миша ще «у вікні»; відпустили - пішла
        while time.time() < end and "a5" not in lines:
            time.sleep(0.02)
        for f, a in ((X.MotionNotify, (g.x + 60, g.y + 30)), (X.ButtonPress, 1), (X.MotionNotify, (600, 500))):
            xtest.fake_input(d, f, **(dict(x=a[0], y=a[1]) if f == X.MotionNotify else dict(detail=a)))
            d.sync()
            time.sleep(0.2)
        held = lines[lines.index("a5"):] if "a5" in lines else None
        xtest.fake_input(d, X.ButtonRelease, 1)
        d.sync()
        time.sleep(0.3)
        open(os.path.join(tmp, "a5"), "w").close()
        check("альфа: поки тягнуть за межі вікна, mouseleave нема", held, ["a5"])
        check("альфа: без форми мишу ловить усе вікно", got.get("a1"), (32, [(0, 0, 200, 100)], [0, 0]))
        check("альфа: клік поза видимим прямокутником дістає вікно під ним", got.get("a2"), (32, [(20, 10, 80, 40)], [1, 0]))
        check("альфа: після зміни розміру - обрізано вікном", got.get("a3"), (32, [(20, 10, 70, 40)], [1, 0]))
        check("альфа: форму знято - знову все вікно", got.get("a4"), (32, [(0, 0, 90, 100)], [0, 0]))
        app.wait(timeout=20)
        th.join(timeout=5)
        app = None
        check("альфа: mouseleave - щойно миша пішла з видимого чи з вікна", lines, [
            "a1", "mouseup", "mouseup", "a2", "mouseleave", "mouseup", "a3", "mouseleave", "mouseup",
            "a4", "mouseup", "mouseup", "a5", "mouseup", "mouseleave"])
    finally:
        if app is not None:
            app.kill()
        xv.kill()
        xv.wait()
        shutil.rmtree(tmp, ignore_errors=True)

x11_part()
argb_part()
print("island_test:", "OK" if fails == 0 else "ПРОВАЛІВ %d" % fails)
sys.exit(1 if fails else 0)
