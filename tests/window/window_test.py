#!/usr/bin/env python3
"""window_test.py - вікно без рамки нового nx (lib/window.nx, nxhost-nx: hostx11.nx/hostsurface.nx).
1) без вікна: стан і помилки аргументів;
2) X11 на своєму Xvfb (без вікна на екрані) з підставним менеджером вікон (SubstructureRedirect на корені):
   рамку прибирає _MOTIF_WM_HINTS, справжній клік (XTEST) -> _NET_WM_MOVERESIZE з координатами кліку,
   далі _NET_WM_STATE (розгорнути/відновити), WM_CHANGE_STATE (згорнути), _NET_WM_MOVERESIZE за кут ↘.
Запуск: python3 tests/window/window_test.py /шлях/nx   (без Xvfb чи python-xlib - частина 2 пропускається)
"""
import os, subprocess, sys, tempfile, time, shutil

HERE = os.path.dirname(os.path.abspath(__file__))
NX = sys.argv[1]
fails = 0
bad = []

def check(name, got, want):
    global fails
    if got == want:
        print("  OK", name)
    else:
        fails += 1
        bad.append("%s: маємо %r, чекали %r" % (name, got, want))
        print("  ПРОВАЛ", name, "- маємо", repr(got), "чекали", repr(want))

env = dict(os.environ, NX_HEADLESS="1", NX_NO_CACHE="1")
r = subprocess.run([NX, os.path.join(HERE, "headless.nx")], capture_output=True, text=True, env=env, timeout=60)
check("без вікна: стан і помилки", r.stdout.split(), ["False", "True", "False", "6"])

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
    xv = subprocess.Popen(["Xvfb", "-displayfd", str(wfd), "-screen", "0", "800x600x24", "-nolisten", "tcp"],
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
        # менеджер за EWMH: _NET_SUPPORTING_WM_CHECK на корені, _NET_WM_STATE ставить сам (nx читає його назад)
        chk = root.create_window(0, 0, 1, 1, 0, X.CopyFromParent)
        A = d.intern_atom
        root.change_property(A("_NET_SUPPORTING_WM_CHECK"), A("WINDOW"), 32, [chk.id])
        chk.change_property(A("_NET_SUPPORTING_WM_CHECK"), A("WINDOW"), 32, [chk.id])
        d.sync()
        e2 = dict(os.environ, DISPLAY=dpy, XAUTHORITY=os.path.join(tmp, "немає"), NX_NO_CACHE="1")
        e2.pop("NX_HEADLESS", None)
        app = subprocess.Popen([NX, os.path.join(HERE, "win.nx")], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               text=True, env=e2)
        win = None
        msgs = []
        end = time.time() + 20
        clicked = False
        while time.time() < end:
            while d.pending_events():
                ev = d.next_event()
                if ev.type == X.MapRequest:
                    # «без рамки» має бути відомо ДО показу: інакше GNOME береться робити рамку, і вікно не ловить кліків
                    early = ev.window.get_full_property(d.intern_atom("_MOTIF_WM_HINTS"), X.AnyPropertyType)
                    if win is None:
                        check("без рамки ще до показу", list(early.value) if early else None, [2, 0, 0, 0, 0])
                    ev.window.map()
                    win = ev.window
                    d.sync()
                elif ev.type == X.ClientMessage:
                    fmt, data = ev.data
                    msgs.append([d.get_atom_name(ev.client_type)] + list(data[:5]))
                    if d.get_atom_name(ev.client_type) == "_NET_WM_STATE":
                        vals = [] if data[0] == 0 else [data[1], data[2]]
                        ev.window.change_property(A("_NET_WM_STATE"), A("ATOM"), 32, vals)
                        d.sync()
            if win is not None and not clicked:
                time.sleep(0.5)   # вікно показане й чекає подій
                hints = win.get_full_property(d.intern_atom("_MOTIF_WM_HINTS"), X.AnyPropertyType)
                check("рамку прибрано (_MOTIF_WM_HINTS)", list(hints.value) if hints else None, [2, 0, 0, 0, 0])
                pos = win.translate_coords(root, 0, 0)
                cx, cy = -pos.x + 50, -pos.y + 20
                xtest.fake_input(d, X.MotionNotify, x=cx, y=cy)
                xtest.fake_input(d, X.ButtonPress, 1)
                xtest.fake_input(d, X.ButtonRelease, 1)
                d.sync()
                clicked = (cx, cy)
            if clicked and len(msgs) >= 12:
                break
            time.sleep(0.02)
        out = app.communicate(timeout=20)[0]
        app = None
        check("вивід програми (стан розгортання - з _NET_WM_STATE)", out.split(), ["ready", "move", "False", "max", "True", "restored", "True", "done", "True"])
        if not clicked:
            check("вікно з'явилося", False, True)
            return
        cx, cy = clicked
        v = d.intern_atom("_NET_WM_STATE_MAXIMIZED_VERT")
        h = d.intern_atom("_NET_WM_STATE_MAXIMIZED_HORZ")
        check("повідомлення менеджеру вікон", msgs, [
            ["_NET_WM_MOVERESIZE", cx, cy, 8, 1, 1],
            ["_NET_WM_STATE", 1, v, h, 1, 0],
            ["_NET_WM_STATE", 0, v, h, 1, 0],
            ["WM_CHANGE_STATE", 3, 0, 0, 0, 0],
            ["_NET_WM_MOVERESIZE", cx, cy, 4, 1, 1],
        ] + [["_NET_WM_MOVERESIZE", cx, cy, dd, 1, 1] for dd in [1, 2, 3, 5, 6, 7, 0]])
    finally:
        if app is not None:
            app.kill()
        xv.kill()
        xv.wait()
        shutil.rmtree(tmp, ignore_errors=True)

def first_frame():
    """кадр, показаний перед довгою паузою, не губиться, хоч вікно з'являється лише з ним"""
    if not shutil.which("Xvfb"):
        return
    try:
        from Xlib import X, display
    except ImportError:
        return
    rfd, wfd = os.pipe()
    xv = subprocess.Popen(["Xvfb", "-displayfd", str(wfd), "-screen", "0", "800x600x24", "-nolisten", "tcp"], pass_fds=(wfd,), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    os.close(wfd)
    dn = ":" + os.fdopen(os.dup(rfd)).readline().strip()   # увесь рядок: закрити раніше - і Xvfb впаде на записі "\n"
    os.close(rfd)
    app = None
    try:
        d = display.Display(dn)
        root = d.screen().root
        root.change_attributes(event_mask=X.SubstructureRedirectMask)
        d.sync()
        e = dict(os.environ, DISPLAY=dn, XAUTHORITY="/nonexistent", NX_NO_CACHE="1")
        e.pop("NX_HEADLESS", None)
        app = subprocess.Popen([NX, os.path.join(HERE, "first.nx")], env=e)
        px = None
        end = time.time() + 10
        while time.time() < end and px is None:
            while d.pending_events():
                ev = d.next_event()
                if ev.type == X.MapRequest:
                    time.sleep(0.05)   # менеджер вікон відповідає не миттю
                    ev.window.map()
                    d.sync()
                    # завантажена машина малює не миттю; програма ще 1,5 с спить і подій не читає
                    late = time.time() + 1.2
                    while time.time() < late and px != "0000ff":
                        time.sleep(0.05)
                        px = bytes(ev.window.get_image(50, 50, 1, 1, X.ZPixmap, 0xffffffff).data)[:3].hex()
            time.sleep(0.02)
        check("перший кадр видно без читання подій", px, "0000ff")
    finally:
        if app is not None:
            app.kill()
        xv.kill()
        xv.wait()

x11_part()
first_frame()
print("window_test:", "OK" if fails == 0 else "ПРОВАЛІВ %d: %s" % (fails, "; ".join(bad)))   # одним рядком: CI показує лише останній
sys.exit(1 if fails else 0)
