#!/usr/bin/env python3
"""dnd_test.py - перетягування файлів у вікно і картинка в буфері (nxhost-nx: hostx11.nx, hostclip.nx).
1) XDND v5 на своєму Xvfb: python-xlib грає «джерело перетягування» (файловий менеджер) - XdndEnter/Position/
   Leave/Drop, віддає вибірку XdndSelection (text/uri-list), приймає XdndStatus/XdndFinished; програма (dnd.nx)
   друкує, що отримала: шляхи з пробілами, кирилицею, %20; чужі URI; NUL; не-file:// джерело; вихід за вікно.
2) буфер: xclip кладе image/png у CLIPBOARD -> clipboardGetImage читає й пікселі збігаються; і навпаки -
   clipboardSetImage -> xclip -o віддає той самий PNG-малюнок.
Запуск: python3 tests/window/dnd_test.py /шлях/nx   (нема Xvfb/python-xlib/xclip - відповідна частина пропускається)
"""
import os, subprocess, sys, tempfile, time, shutil, struct, zlib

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

def start_xvfb():
    rfd, wfd = os.pipe()
    xv = subprocess.Popen(["Xvfb", "-displayfd", str(wfd), "-screen", "0", "800x600x24", "-nolisten", "tcp"],
                          pass_fds=(wfd,), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    os.close(wfd)
    num = os.fdopen(os.dup(rfd)).readline().strip()   # увесь рядок: закрити раніше - і Xvfb впаде на записі "\n"
    os.close(rfd)
    # дочекатися, поки сервер справді приймає з'єднання (після попереднього Xvfb той самий номер дисплея)
    try:
        from Xlib import display as _d
        for _ in range(100):
            try:
                _d.Display(":" + num).close()
                break
            except Exception:
                time.sleep(0.05)
    except ImportError:
        pass
    return xv, ":" + num

def png_rgba(w, h, pix):
    raw = b"".join(b"\0" + b"".join(bytes(pix[y * w + x]) for x in range(w)) for y in range(h))
    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) + \
        chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")

def png_decode_rgba(data):
    """минімальний розбір PNG 8 біт RGB/RGBA без черезрядковості (те, що пише nx: фільтри 0-4)"""
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    pos, idat, w = 8, b"", 0
    while pos < len(data):
        n, t = struct.unpack(">I4s", data[pos:pos + 8])
        d = data[pos + 8:pos + 8 + n]
        if t == b"IHDR":
            w, h, depth, ct = struct.unpack(">IIBB", d[:10])
        elif t == b"IDAT":
            idat += d
        pos += 12 + n
    bpp = 4 if ct == 6 else 3
    raw, rows, prev = zlib.decompress(idat), [], bytearray(w * bpp)
    p = 0
    for y in range(h):
        f = raw[p]; line = bytearray(raw[p + 1:p + 1 + w * bpp]); p += 1 + w * bpp
        for i in range(len(line)):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]; c = prev[i - bpp] if i >= bpp else 0
            if f == 1: line[i] = (line[i] + a) & 255
            elif f == 2: line[i] = (line[i] + b) & 255
            elif f == 3: line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                pr = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 255
        rows.append(line); prev = line
    out = []
    for line in rows:
        for x in range(w):
            px = list(line[x * bpp:x * bpp + bpp])
            out.append(tuple(px + ([255] if bpp == 3 else [])))
    return w, h, out

def dnd_part():
    if not shutil.which("Xvfb"):
        print("  dnd: Xvfb нема - пропущено")
        return
    try:
        from Xlib import display, X, Xatom
        from Xlib.protocol import event
    except ImportError:
        print("  dnd: python-xlib нема - пропущено")
        return
    tmp = tempfile.mkdtemp()
    xv, dpy = start_xvfb()
    app = None
    try:
        d = display.Display(dpy)
        root = d.screen().root
        A = d.intern_atom
        src = root.create_window(0, 0, 10, 10, 0, d.screen().root_depth, override_redirect=1)
        e2 = dict(os.environ, DISPLAY=dpy, XAUTHORITY=os.path.join(tmp, "немає"), NX_NO_CACHE="1")
        e2.pop("NX_HEADLESS", None)
        app = subprocess.Popen([NX, os.path.join(HERE, "dnd.nx")], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               text=True, env=e2)
        win = None
        end = time.time() + 20
        while time.time() < end and win is None:
            for c in root.query_tree().children:
                try:
                    nm = c.get_full_property(A("_NET_WM_NAME"), X.AnyPropertyType)
                    if nm is not None and bytes(nm.value) == b"nx-dnd-test":
                        win = c
                except Exception:
                    pass
            time.sleep(0.05)
        check("вікно з'явилося", win is not None, True)
        if win is None:
            return
        time.sleep(0.5)
        aware = win.get_full_property(A("XdndAware"), X.AnyPropertyType)
        check("XdndAware = 5", list(aware.value) if aware else None, [5])
        pos = win.translate_coords(root, 0, 0)
        ox, oy = -pos.x, -pos.y   # положення вікна на екрані

        uri_atom, sel = A("text/uri-list"), A("XdndSelection")
        state = {"data": b"", "types": ["text/uri-list"]}

        def pump(until, timeout=5):
            """слухати події джерела: SelectionRequest - віддати вибірку; повернути перше ClientMessage типу until"""
            t_end = time.time() + timeout
            while time.time() < t_end:
                while d.pending_events():
                    ev = d.next_event()
                    if ev.type == X.SelectionRequest and not state.get("serve", True):
                        continue    # «мовчазне» джерело: запит лишається без відповіді
                    if ev.type == X.SelectionRequest:
                        ok = ev.target == uri_atom and state["data"] is not None
                        if ok:
                            dt = state["data"]
                            for k in range(0, max(len(dt), 1), 60000):
                                ev.requestor.change_property(ev.property, uri_atom, 8, dt[k:k + 60000],
                                                             mode=X.PropModeReplace if k == 0 else X.PropModeAppend)
                        n = event.SelectionNotify(time=ev.time, requestor=ev.requestor, selection=ev.selection,
                                                  target=ev.target, property=ev.property if ok else 0)
                        ev.requestor.send_event(n, event_mask=0)
                        d.flush()
                    elif ev.type == X.ClientMessage and d.get_atom_name(ev.client_type) == until:
                        return list(ev.data[1])
                time.sleep(0.01)
            return None

        def cm(name, data):
            win.send_event(event.ClientMessage(window=win, client_type=A(name), data=(32, data)), event_mask=0)
            d.flush()

        src2 = root.create_window(0, 0, 10, 10, 0, d.screen().root_depth, override_redirect=1)

        def enter(types, s=src):
            ts = [A(t) for t in types] + [0, 0, 0]
            cm("XdndEnter", [s.id, 5 << 24, ts[0], ts[1], ts[2]])

        def position(x, y, s=src):
            cm("XdndPosition", [s.id, 0, ((ox + x) << 16) | (oy + y), 0, A("XdndActionCopy")])
            return pump("XdndStatus")

        src.set_selection_owner(sel, X.CurrentTime)
        d.flush()

        def drag(uris, x=50, y=30, types=("text/uri-list",), drop=True):
            state["data"] = "".join(u + "\r\n" for u in uris).encode()
            enter(types)
            st = position(x, y)
            r = {"status": st}
            if drop:
                cm("XdndDrop", [src.id, 0, X.CurrentTime, 0, 0])
                r["finished"] = pump("XdndFinished")
            return r

        # 1. звичайне перетягування: пробіл, кирилиця, %20, #, схожі на регістр
        r = drag(["file:///tmp/a%20b/%D1%82%D0%B5%D1%81%D1%82.txt", "file://localhost/home/u/My%20Docs/%23x.png",
                  "FILE:///tmp/UPPER", "# коментар", "file:///tmp/%E4%B8%AD%E6%96%87"])
        check("Status: прийнято, copy", r["status"] and (r["status"][1] & 1) == 1 and r["status"][4] == A("XdndActionCopy"), True)
        check("Finished: прийнято", r["finished"] and r["finished"][1] & 1, 1)
        # 2. небезпечне: NUL, чужий вузол, http - у urls, не-URI рядок ігнорується
        r = drag(["file:///tmp/evil%00.txt", "file://remote.example/etc/passwd", "http://example.com/a%20b",
                  "javascript:alert(1)", "просто текст", "file:///tmp/ok", "file:///tmp/bad%zz%4"])
        # 3. вихід за вікно: enter, position, leave
        state["data"] = b""
        enter(["text/uri-list"])
        position(10, 20)
        position(11, 21)
        cm("XdndLeave", [src.id, 0, 0, 0, 0])
        time.sleep(0.2)
        # 4. джерело без text/uri-list: не приймаємо, подій нема
        r = drag(["file:///tmp/text-only"], types=("text/plain", "UTF8_STRING"))
        check("Status: text/plain не приймаємо", r["status"] and r["status"][1] & 1, 0)
        r4 = r
        # 5. вибірка завелика (>1 МБ) - drop ігнорується, але Finished надсилається
        big = ["file:///tmp/" + "x" * 200 + str(i) for i in range(6000)]
        r = drag(big)
        check("Finished: завелика вибірка не прийнята", r["finished"] and r["finished"][1] & 1, 0)
        # 5б. новий Enter посеред перетягування (без Leave): спершу dragleave, далі все приймається
        state["data"] = b""
        enter(["text/uri-list"])
        position(1, 2)
        enter(["text/uri-list"])
        position(3, 4)
        cm("XdndLeave", [src.id, 0, 0, 0, 0])
        time.sleep(0.2)
        # 5в. мовчазне джерело: Drop без відповіді на вибірку; Enter від ІНШОГО джерела приймається одразу
        state["serve"] = False
        enter(["text/uri-list"])
        position(5, 6)
        cm("XdndDrop", [src.id, 0, X.CurrentTime, 0, 0])
        time.sleep(0.3)
        enter(["text/uri-list"], src2)
        r = position(7, 8, src2)
        check("Status від другого джерела при завислому першому", r and r[1] & 1, 1)
        cm("XdndLeave", [src2.id, 0, 0, 0, 0])
        time.sleep(0.2)
        # те саме джерело після тайм-ауту (5 с): нове перетягування приймається
        enter(["text/uri-list"])
        position(9, 9)
        cm("XdndDrop", [src.id, 0, X.CurrentTime, 0, 0])
        time.sleep(5.5)
        state["serve"] = True
        d.flush()
        while d.pending_events():
            d.next_event()
        enter(["text/uri-list"])
        r = position(10, 11)
        check("Status після тайм-ауту мовчазного джерела", r and r[1] & 1, 1)
        cm("XdndLeave", [src.id, 0, 0, 0, 0])
        time.sleep(0.2)
        # 6. кінець
        drag(["file:///tmp/QUIT"])
        out = app.communicate(timeout=20)[0]
        app = None
        want = """ready
dragenter 50 30
dragover 50 30
drop 50 30 paths=4 urls=0
path /tmp/a b/тест.txt
path /home/u/My Docs/#x.png
path /tmp/UPPER
path /tmp/中文
dragenter 50 30
dragover 50 30
drop 50 30 paths=2 urls=2
path /tmp/ok
path /tmp/bad%zz%4
url http://example.com/a%20b
url javascript:alert(1)
dragenter 10 20
dragover 10 20
dragover 11 21
dragleave
dragenter 50 30
dragover 50 30
drop 50 30 paths=1 urls=0
path /tmp/QUIT""".split("\n")
        # у п.5 dragenter+dragover є (позиція прийнята), drop - ні, тому dragleave
        got = out.strip().split("\n")
        # вставити очікувані події п.5 перед QUIT-блоком
        want = want[:-4] + ["dragenter 50 30", "dragover 50 30", "dragleave"] + [
            # 5б
            "dragenter 1 2", "dragover 1 2", "dragleave", "dragenter 3 4", "dragover 3 4", "dragleave",
            # 5в: зависле перше джерело скинуте новим Enter другого (dragleave), далі друге, потім тайм-аут
            "dragenter 5 6", "dragover 5 6", "dragleave", "dragenter 7 8", "dragover 7 8", "dragleave",
            "dragenter 9 9", "dragover 9 9", "dragleave", "dragenter 10 11", "dragover 10 11", "dragleave",
        ] + want[-4:]
        check("події програми", got, want)
    finally:
        if app is not None:
            app.kill()
        xv.terminate()
        xv.wait()
        shutil.rmtree(tmp, ignore_errors=True)

def clip_part():
    if not (shutil.which("Xvfb") and shutil.which("xclip")):
        print("  clip: Xvfb чи xclip нема - пропущено")
        return
    tmp = tempfile.mkdtemp()
    xv, dpy = start_xvfb()
    try:
        env = dict(os.environ, DISPLAY=dpy, XAUTHORITY=os.path.join(tmp, "немає"), NX_NO_CACHE="1")
        env.pop("WAYLAND_DISPLAY", None)
        env.pop("NX_HEADLESS", None)
        W, H = 5, 3
        pix = [((x * 50) % 256, (y * 90) % 256, (x * y * 13) % 256, 255) for y in range(H) for x in range(W)]
        png = png_rgba(W, H, pix)
        pf = os.path.join(tmp, "in.png")
        open(pf, "wb").write(png)
        def get_png():
            # новий власник буфера займає вибірку за мить після виходу nx - кілька спроб
            r = None
            for _ in range(10):
                r = subprocess.run(["xclip", "-selection", "clipboard", "-t", "image/png", "-o"], capture_output=True, env=env, timeout=10)
                if r.stdout[:4] == b"\x89PNG":
                    break
                time.sleep(0.2)
            return r

        def run_nx(mode):
            e = dict(env, CLIP_MODE=mode, IMG_FILE=pf)
            return subprocess.run([NX, os.path.join(HERE, "clip.nx")], capture_output=True, text=True, env=e, timeout=60).stdout.strip().split("\n")
        # нічого в буфері / текст - не картинка
        subprocess.run(["xclip", "-selection", "clipboard", "-i"], input=b"just text", env=env, timeout=10)
        check("текст у буфері: clipboardGetImage -> null", run_nx("get"), ["null"])
        # читання: xclip кладе image/png
        subprocess.run(["xclip", "-selection", "clipboard", "-t", "image/png", "-i", pf], env=env, timeout=10)
        got = run_nx("get")
        want_px = " ".join(str((a << 24) | (r << 16) | (g << 8) | b) for (r, g, b, a) in pix)
        check("читання image/png: розмір", got[0], "SIZE %d %d" % (W, H))
        check("читання image/png: пікселі", got[1] if len(got) > 1 else None, want_px)
        # запис: nx кладе картинку, xclip -o віддає PNG з тими самими пікселями
        subprocess.run(["xclip", "-selection", "clipboard", "-i"], input=b"x", env=env, timeout=10)
        check("запис: clipboardSetImage", run_nx("set"), ["set True"])
        r = get_png()
        try:
            w, h, px = png_decode_rgba(r.stdout)
        except Exception as ex:
            w, h, px = 0, 0, [str(ex)]
        check("запис: PNG з буфера", (w, h, px), (W, H, pix))
        # і ще раз прочитати власним clipboardGetImage
        got = run_nx("get")
        check("запис і читання назад", got[1] if len(got) > 1 else None, want_px)
        # прозорість зберігається
        pix2 = [(10, 20, 30, 128), (200, 100, 50, 0)]
        open(pf, "wb").write(png_rgba(2, 1, pix2))
        check("запис з альфою", run_nx("set"), ["set True"])
        r = get_png()
        check("PNG з альфою", png_decode_rgba(r.stdout)[2], pix2)
    finally:
        subprocess.run(["pkill", "-f", "xclip.*" + dpy], check=False)
        xv.terminate()
        xv.wait()
        shutil.rmtree(tmp, ignore_errors=True)

dnd_part()
clip_part()
print("dnd_test:", "OK" if fails == 0 else "ПРОВАЛІВ %d" % fails)
sys.exit(1 if fails else 0)
