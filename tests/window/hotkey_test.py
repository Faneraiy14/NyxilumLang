#!/usr/bin/env python3
"""hotkey_test.py - глобальні гарячі клавіші й фокус нового nx (lib/window.nx: surfaceHotkey, surfaceHotkeyOff,
surfaceHotkeys, surfaceFocus, surfaceFocusReturn; nxhost-nx/hostx11.nx).
1) без вікна: номери, нормалізація комбінації, та сама двічі, зняття, помилки аргументів (hotkey_headless.nx);
2) X11 на своєму Xvfb з підставним менеджером вікон: комбінацію, яку вже взяв інший клієнт, не дають (0);
   натискання з будь-яким фокусом приходить подією hotkey (і з CapsLock); surfaceFocus просить менеджер вікон
   (_NET_ACTIVE_WINDOW) і ставить фокус, повертає вікно, де він був; surfaceFocusReturn повертає фокус туди;
   знята комбінація подій не дає і стає вільною для інших програм.
Запуск: python3 tests/window/hotkey_test.py /шлях/nx   (без Xvfb чи python-xlib - частина 2 пропускається)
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
r = subprocess.run([NX, os.path.join(HERE, "hotkey_headless.nx")], capture_output=True, text=True, env=env, timeout=60)
check("без вікна: номери, комбінації, помилки", r.stdout.splitlines(), [
    "1 0", "2 3 4", "1=ctrl+alt+space 2=shift+super+f5 3=f12 4=ctrl+alt+enter", "помилок 9 з 9",
    "True False False", "2=shift+super+f5 3=f12 4=ctrl+alt+enter", "5", "0 False", "True"])

def x11_part():
    if not shutil.which("Xvfb"):
        print("  x11: Xvfb нема - пропущено")
        return
    try:
        from Xlib import display, X, XK, error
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
        A = d.intern_atom
        # інша програма вже взяла Ctrl+Alt+K - nx має отримати 0
        kc_k = d.keysym_to_keycode(XK.string_to_keysym("k"))
        other_d = display.Display(dpy)
        other_d.screen().root.grab_key(kc_k, X.ControlMask | X.Mod1Mask, False, X.GrabModeAsync, X.GrabModeAsync)
        other_d.sync()
        # підставний менеджер вікон
        root.change_attributes(event_mask=X.SubstructureRedirectMask | X.SubstructureNotifyMask)
        chk = root.create_window(0, 0, 1, 1, 0, X.CopyFromParent)
        root.change_property(A("_NET_SUPPORTING_WM_CHECK"), A("WINDOW"), 32, [chk.id])
        chk.change_property(A("_NET_SUPPORTING_WM_CHECK"), A("WINDOW"), 32, [chk.id])
        # вікно «іншої програми» з фокусом
        other = root.create_window(10, 300, 200, 100, 0, X.CopyFromParent)
        other.map()
        d.sync()
        def activate(w):
            root.change_property(A("_NET_ACTIVE_WINDOW"), A("WINDOW"), 32, [w])
            d.set_input_focus(w, X.RevertToParent, X.CurrentTime)
            d.sync()
        e2 = dict(os.environ, DISPLAY=dpy, XAUTHORITY=os.path.join(tmp, "немає"), NX_NO_CACHE="1")
        e2.pop("NX_HEADLESS", None)
        app = subprocess.Popen([NX, os.path.join(HERE, "hotkey.nx")], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               text=True, env=e2)
        lines = []
        def reader():
            for ln in app.stdout:
                lines.append(ln.strip())
        th = threading.Thread(target=reader, daemon=True)
        th.start()
        win = None
        msgs = []
        def pump(until, secs=8):
            nonlocal win
            end = time.time() + secs
            while time.time() < end:
                while d.pending_events():
                    ev = d.next_event()
                    if ev.type == X.MapRequest:
                        ev.window.map()
                        win = ev.window
                        d.sync()
                    elif ev.type == X.ConfigureRequest:
                        ev.window.configure(x=ev.x, y=ev.y, width=ev.width, height=ev.height)
                        d.sync()
                    elif ev.type == X.ClientMessage and ev.client_type == A("_NET_ACTIVE_WINDOW"):
                        fmt, data = ev.data
                        msgs.append([ev.window.id] + list(data[:3]))
                        # як справжній менеджер вікон: запит виконано
                        root.change_property(A("_NET_ACTIVE_WINDOW"), A("WINDOW"), 32, [ev.window.id])
                        d.sync()
                if until():
                    return True
                time.sleep(0.02)
            return False
        def has(prefix):
            return lambda: any(l.startswith(prefix) for l in lines)
        def key(*names):
            codes = [d.keysym_to_keycode(XK.string_to_keysym(n)) for n in names]
            for c in codes:
                xtest.fake_input(d, X.KeyPress, c)
            for c in reversed(codes):
                xtest.fake_input(d, X.KeyRelease, c)
            d.sync()
        pump(lambda: has("ids")() and win is not None)
        check("номери: вільна, зайнята іншою програмою, super+F5", [l for l in lines if l.startswith("ids")], ["ids 1 0 2"])
        pump(lambda: False, 0.5)
        activate(other.id)
        key("Control_L", "Alt_L", "space")
        ok = pump(has("prev"))
        check("ctrl+alt+space з фокусом в іншому вікні - подія", [l for l in lines if l.startswith("hotkey")], ["hotkey 1 ctrl+alt+space"])
        check("surfaceFocus: вікно, де був фокус", [l for l in lines if l.startswith("prev")], ["prev %d" % other.id])
        pump(lambda: False, 0.3)
        check("surfaceFocus: запит менеджеру вікон (джерело 2, поточне вікно)",
              [[m[0] == win.id, m[1], m[3]] for m in msgs], [[True, 2, other.id]])
        check("surfaceFocus: фокус у вікні nx", d.get_input_focus().focus.id, win.id)
        # CapsLock увімкнено - комбінація однаково працює
        key("Caps_Lock")
        key("Control_L", "Alt_L", "space")
        pump(has("off"))
        key("Caps_Lock")
        check("з CapsLock - подія, фокус повернуто", [l for l in lines if l.startswith(("hotkey", "back", "off"))],
              ["hotkey 1 ctrl+alt+space", "hotkey 1 ctrl+alt+space", "back True", "off True"])
        check("surfaceFocusReturn: запит менеджеру вікон", [[m[0], m[1], m[3] == win.id] for m in msgs[1:]], [[other.id, 2, True]])
        check("surfaceFocusReturn: фокус знову в іншому вікні", d.get_input_focus().focus.id, other.id)
        # знята комбінація: подій нема, а інша програма може її взяти
        key("Control_L", "Alt_L", "space")
        pump(lambda: False, 0.5)
        errs = []
        kc_sp = d.keysym_to_keycode(XK.string_to_keysym("space"))
        other_d.screen().root.grab_key(kc_sp, X.ControlMask | X.Mod1Mask, False, X.GrabModeAsync, X.GrabModeAsync,
                                       onerror=lambda e, *a: errs.append(e))
        other_d.sync()
        check("знята комбінація вільна для інших", errs, [])
        key("Super_L", "F5")
        pump(has("end"))
        app.wait(timeout=20)
        th.join(timeout=5)
        app = None
        check("вивід програми", lines, ["ids 1 0 2", "hotkey 1 ctrl+alt+space", "prev %d" % other.id,
                                        "hotkey 1 ctrl+alt+space", "back True", "off True", "hotkey 2 super+f5", "end"])
    finally:
        if app is not None:
            app.kill()
        xv.kill()
        xv.wait()
        shutil.rmtree(tmp, ignore_errors=True)

x11_part()
print("hotkey_test:", "OK" if fails == 0 else "ПРОВАЛІВ %d" % fails)
sys.exit(1 if fails else 0)
