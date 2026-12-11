#!/usr/bin/env python3
"""tests/tray/tray_test.py NX - lib/tray.nx (StatusNotifierItem + dbusmenu) і lib/dbus.nx проти фальшивої панелі на
приватній сесійній шині (dbus-run-session; справжнього робочого столу не чіпає)."""
import os, subprocess, sys, threading, time
if os.environ.get("NT_INNER") != "1":
    env = dict(os.environ, NT_INNER="1")
    env.pop("DBUS_SESSION_BUS_ADDRESS", None)
    sys.exit(subprocess.run(["dbus-run-session", "--", sys.executable, "-u"] + sys.argv, env=env).returncode)

from gi.repository import Gio, GLib
NX = sys.argv[1]
HERE = os.path.dirname(os.path.abspath(__file__))
ENV = dict(os.environ, NX_NO_CACHE="1")
passes = fails = 0
def ok(name, cond, info=""):
    global passes, fails
    if cond: passes += 1; print("  OK    " + name)
    else: fails += 1; print("  ПРОВАЛ " + name + "  " + str(info)[:600])

bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
def call(dest, path, iface, method, sig=None, args=None, rtype=None):
    v = GLib.Variant(sig, args) if sig else None
    r = bus.call_sync(dest, path, iface, method, v, GLib.VariantType(rtype) if rtype else None, 0, 5000, None)
    return r.unpack() if r is not None else None

# ---- 1. без панелі: null і зрозуміла помилка ----
r = subprocess.run([NX, os.path.join(HERE, "item.nx")], capture_output=True, text=True, timeout=60, env=ENV)
ok("без StatusNotifierWatcher: null + пояснення", "NULL трея нема" in r.stdout and "AppIndicator" in r.stdout, r.stdout + r.stderr)

# ---- 2. lib/dbus.nx: луна з різними типами ----
p = subprocess.Popen([NX, os.path.join(HERE, "echo.nx")], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=ENV)
t0 = time.time()
while time.time() - t0 < 30:
    names = call("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "ListNames", rtype="(as)")[0]
    if "test.Echo" in names: break
    time.sleep(0.1)
cases = [
    ("(s)", ("Привіт 👋 рядок",)),
    ("(iu)", (-2147483648, 4294967295)),
    ("(xt)", (-9007199254740991, 9007199254740991)),
    ("(nqy)", (-32768, 65535, 255)),
    ("(bb)", (True, False)),
    ("(ay)", (b"\x00\x01\xff",)),
    ("(as)", ([],)),
    ("(a{si})", ({"один": 1, "два": -2},)),
    ("(a{is})", ({7: "сім", -1: "мінус"},)),
    ("(a(iiay))", ([(2, 1, b"\x01\x02\x03\x04\x05\x06\x07\x08")],)),
    ("(y(ia{ss}as)x)", (9, (5, {"k": "v"}, ["a", "", "в"]), 3)),
    ("(aax)", ([[1, -2], [], [3]],)),
    ("(og)", ("/a/b_c", "a{sv}(ii)")),
]
for sig, args in cases:
    try:
        got = call("test.Echo", "/", "test.Echo", "Echo", sig, args, sig)
        if sig == "(ay)": got = (bytes(got[0]),)
        if sig == "(a(iiay))": got = ([(a, b, bytes(c)) for a, b, c in got[0]],)
        ok("луна " + sig, got == args, (got, args))
    except Exception as e:
        ok("луна " + sig, False, e)
try:
    got = call("test.Echo", "/", "test.Echo", "Variant", "(a{ss})", ({"x": "y"},), "(v)")
    ok("відповідь з варіантом v(a{ss})", got == ({"x": "y"},), got)
except Exception as e:
    ok("відповідь з варіантом", False, e)
try:
    call("test.Echo", "/", "test.Echo", "Nope")
    ok("помилка D-Bus від сервера", False, "без винятку")
except GLib.Error as e:
    ok("помилка D-Bus від сервера", "test.Error.Nope" in str(e) and "нема Nope" in str(e), str(e))
call("test.Echo", "/", "test.Echo", "Quit")
out = p.communicate(timeout=30)[0]
ok("сервер луни: ім'я зайняте і вихід", "NAME 1" in out and "BYE" in out, out)

import struct, zlib, tempfile
def png2x2():
    raw = b"\x00" + bytes([255, 0, 0, 255, 0, 255, 0, 128]) + b"\x00" + bytes([0, 0, 255, 255, 1, 2, 3, 0])
    def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 2, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")
PNG = os.path.join(tempfile.mkdtemp(), "i.png")
open(PNG, "wb").write(png2x2())

# ---- 3. трей: фальшива панель ----
WXML = """<node><interface name="org.kde.StatusNotifierWatcher">
<method name="RegisterStatusNotifierItem"><arg type="s" direction="in"/></method>
<property name="IsStatusNotifierHostRegistered" type="b" access="read"/></interface></node>"""
reg = []
def wcall(conn, sender, path, iface, method, params, inv):
    reg.append((sender, params.unpack()[0]))
    inv.return_value(None)
def wget(conn, sender, path, iface, prop): return GLib.Variant("b", True)
node = Gio.DBusNodeInfo.new_for_xml(WXML)
bus.register_object("/StatusNotifierWatcher", node.interfaces[0], wcall, wget, None)
Gio.bus_own_name_on_connection(bus, "org.kde.StatusNotifierWatcher", 0, None, None)
sigs = []
def onsig(conn, sender, path, iface, member, params): sigs.append((path, iface, member, params.unpack()))
bus.signal_subscribe(None, None, None, None, None, 0, onsig)
loop = GLib.MainLoop()
res = {}
def scenario():
    try:
        p = subprocess.Popen([NX, os.path.join(HERE, "item.nx")], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=ENV)
        t0 = time.time()
        while not reg and time.time() - t0 < 30: time.sleep(0.05)
        res["reg"] = list(reg)
        if not reg:
            p.kill(); res["out"] = p.communicate()[0]; return
        sender, name = reg[0]
        res["name"] = name
        dest = name if name.startswith("org.kde.") else sender
        SNI = "org.kde.StatusNotifierItem"
        res["all"] = call(dest, "/StatusNotifierItem", "org.freedesktop.DBus.Properties", "GetAll", "(s)", (SNI,), "(a{sv})")[0]
        res["title"] = call(dest, "/StatusNotifierItem", "org.freedesktop.DBus.Properties", "Get", "(ss)", (SNI, "Title"), "(v)")[0]
        try:
            call(dest, "/StatusNotifierItem", "org.freedesktop.DBus.Properties", "Get", "(ss)", (SNI, "Nope"), "(v)"); res["badprop"] = "без помилки"
        except GLib.Error as e: res["badprop"] = str(e)
        res["intro"] = call(dest, "/StatusNotifierItem", "org.freedesktop.DBus.Introspectable", "Introspect", rtype="(s)")[0]
        call(dest, "/StatusNotifierItem", SNI, "Activate", "(ii)", (10, 20))
        call(dest, "/StatusNotifierItem", SNI, "Scroll", "(is)", (3, "Vertical"))
        call(dest, "/StatusNotifierItem", SNI, "SecondaryActivate", "(ii)", (1, 2))
        try:
            call(dest, "/StatusNotifierItem", SNI, "Bogus"); res["unk"] = "без помилки"
        except GLib.Error as e: res["unk"] = str(e)
        M = "com.canonical.dbusmenu"
        res["layout"] = call(dest, "/MenuBar", M, "GetLayout", "(iias)", (0, -1, []), "(u(ia{sv}av))")
        res["mver"] = call(dest, "/MenuBar", "org.freedesktop.DBus.Properties", "Get", "(ss)", (M, "Version"), "(v)")[0]
        res["group"] = call(dest, "/MenuBar", M, "GetGroupProperties", "(aias)", ([1, 3], []), "(a(ia{sv}))")[0]
        res["ats"] = call(dest, "/MenuBar", M, "AboutToShow", "(i)", (0,), "(b)")[0]
        # клік по вимкненому (3), роздільнику (2), підменю (5) - без подій; потім "Про програму" (6) і "Відкрити" (1)
        for num in (3, 2, 5, 6, 1):
            call(dest, "/MenuBar", M, "Event", "(isvu)", (num, "clicked", GLib.Variant("s", ""), 0))
        try:
            call(dest, "/MenuBar", M, "Event", "(isvu)", (1, "clicked", GLib.Variant("d", 1.5), 0)); res["dbl"] = "без помилки"
        except GLib.Error as e: res["dbl"] = str(e)
        try:
            call(dest, "/nope", "org.freedesktop.DBus.Introspectable", "Introspect", rtype="(s)"); res["intro2"] = "без помилки"
        except GLib.Error as e: res["intro2"] = str(e)
        res["eg"] = call(dest, "/MenuBar", M, "EventGroup", "(a(isvu))", ([(99, "clicked", GLib.Variant("i", 0), 0)],), "(ai)")[0]
        t0 = time.time()
        while time.time() - t0 < 10 and not any(s[2] == "NewStatus" for s in sigs): time.sleep(0.05)
        res["all2"] = call(dest, "/StatusNotifierItem", "org.freedesktop.DBus.Properties", "GetAll", "(s)", (SNI,), "(a{sv})")[0]
        call(dest, "/MenuBar", M, "Event", "(isvu)", (7, "clicked", GLib.Variant("s", ""), 0))
        res["out"] = p.communicate(timeout=30)[0]
        names = call("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "ListNames", rtype="(as)")[0]
        res["gone"] = name not in names
    except Exception as e:
        res["exc"] = repr(e)
    finally:
        GLib.idle_add(loop.quit)
threading.Thread(target=scenario).start()
GLib.timeout_add(120000, loop.quit)
loop.run()
ok("без винятків у сценарії", "exc" not in res, res.get("exc"))
out = res.get("out", "")
ok("значок зареєструвався в панелі", len(res.get("reg", [])) == 1 and res.get("name", "").startswith("org.kde.StatusNotifierItem-"), (res.get("reg"), out))
a = res.get("all", {})
ok("властивості: Id, Title, Status, IconName, Menu, Category", a.get("Id") == "obriy-test" and a.get("Title") == "Обрій" and a.get("Status") == "Active"
   and a.get("IconName") == "mail-unread" and a.get("Menu") == "/MenuBar" and a.get("Category") == "ApplicationStatus" and a.get("ItemIsMenu") is False, a)
ok("ToolTip (sa(iiay)ss)", a.get("ToolTip") == ("mail-unread", [], "Обрій", "немає нових"), a.get("ToolTip"))
ok("Get Title", res.get("title") == "Обрій", res.get("title"))
ok("Get невідомої властивості - помилка UnknownProperty", "UnknownProperty" in res.get("badprop", ""), res.get("badprop"))
ok("Introspect - XML з інтерфейсом", "org.kde.StatusNotifierItem" in res.get("intro", ""), res.get("intro", "")[:200])
ok("невідомий метод - помилка UnknownMethod", "UnknownMethod" in res.get("unk", ""), res.get("unk"))
L = res.get("layout")
try:
    rev, (rid, rprops, kids) = L
    labels = [k[1].get("label") for k in kids]
    ok("підпис з _ подвоєно (dbusmenu: _ - мнемоніка)", labels[5] == "my__file & co", labels[5])
    types = [k[1].get("type") for k in kids]
    ok("GetLayout: корінь 0 з 6 дітьми", rid == 0 and rprops.get("children-display") == "submenu" and len(kids) == 6, L)
    ok("GetLayout: підписи, роздільник, вимкнений, прапорець", labels[0] == "Відкрити" and types[1] == "separator" and kids[2][1].get("enabled") is False
       and kids[3][1].get("toggle-type") == "checkmark" and kids[3][1].get("toggle-state") == 1, kids)
    ok("GetLayout: підменю з дитиною", kids[4][1].get("children-display") == "submenu" and len(kids[4][2]) == 1 and kids[4][2][0][1].get("label") == "Про програму 👋", kids[4])
except Exception as e:
    ok("GetLayout розібрано", False, (e, L))
ok("dbusmenu Version 3", res.get("mver") == 3, res.get("mver"))
g = res.get("group", [])
ok("GetGroupProperties [1, 3]", len(g) == 2 and g[0][0] == 1 and g[0][1].get("label") == "Відкрити" and g[1][1].get("enabled") is False, g)
ok("AboutToShow -> false", res.get("ats") is False, res.get("ats"))
ok("тип d у виклику - InvalidArgs, трей живий", "InvalidArgs" in res.get("dbl", ""), res.get("dbl"))
ok("Introspect невідомого шляху - помилка", "UnknownMethod" in res.get("intro2", ""), res.get("intro2"))
ok("EventGroup: невідомий id у списку помилок", res.get("eg") == [99], res.get("eg"))
evs = [l[3:] for l in out.splitlines() if l.startswith("EV ")]
ok("події: activate(10,20), scroll, secondary, about, open, quit", len(evs) == 6 and "activate" in evs[0] and "x: 10" in evs[0] and "y: 20" in evs[0]
   and "scroll" in evs[1] and "delta: 3" in evs[1] and "vertical" in evs[1] and "secondary" in evs[2]
   and "id: about" in evs[3] and "id: open" in evs[4] and "id: quit" in evs[5], evs)
ok("traySet: сигнали NewToolTip і NewStatus(NeedsAttention)", any(s[2] == "NewToolTip" for s in sigs)
   and any(s[2] == "NewStatus" and s[3] == ("NeedsAttention",) for s in sigs), [s[2] for s in sigs])
a2 = res.get("all2", {})
ok("traySet: нові ToolTip і Status", a2.get("Status") == "NeedsAttention" and a2.get("ToolTip", (0, 0, 0, ""))[3] == "3 нові", a2)
ok("trayClose: вихід і ім'я звільнено", "BYE" in out and res.get("gone") is True, (out, res.get("gone")))
# ---- 4. значок-картинка: IconPixmap ARGB у мережевому порядку ----
res2 = {}
def scen2():
    try:
        reg.clear()
        p = subprocess.Popen([NX, os.path.join(HERE, "item.nx")], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=dict(ENV, TRAY_PNG=PNG))
        t0 = time.time()
        while not reg and time.time() - t0 < 30: time.sleep(0.05)
        if reg:
            dest = reg[0][1]
            res2["all"] = call(dest, "/StatusNotifierItem", "org.freedesktop.DBus.Properties", "GetAll", "(s)", ("org.kde.StatusNotifierItem",), "(a{sv})")[0]
            call(dest, "/MenuBar", "com.canonical.dbusmenu", "Event", "(isvu)", (7, "clicked", GLib.Variant("s", ""), 0))
        res2["out"] = p.communicate(timeout=30)[0]
    except Exception as e:
        res2["exc"] = repr(e)
    finally:
        GLib.idle_add(loop.quit)
threading.Thread(target=scen2).start()
loop.run()
a3 = res2.get("all", {})
pm = a3.get("IconPixmap")
ok("IconPixmap з картинки: 2x2, ARGB", a3.get("IconName") == "" and pm is not None and len(pm) == 1 and pm[0][0] == 2 and pm[0][1] == 2
   and bytes(pm[0][2]) == bytes([255, 255, 0, 0, 128, 0, 255, 0, 255, 0, 0, 255, 0, 1, 2, 3]), (a3, res2))

# аудит 5.6: нульовий байт у підписі/назві, GetGroupProperties з 200 000 id, трей без меню
res3 = {}
def scen3():
    try:
        M = "com.canonical.dbusmenu"
        for mode in ("nul", "nomenu"):
            reg.clear()
            p = subprocess.Popen([NX, os.path.join(HERE, "item.nx")], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=dict(ENV, TRAY_MODE=mode))
            t0 = time.time()
            while not reg and time.time() - t0 < 30: time.sleep(0.05)
            if not reg:
                p.kill(); res3[mode + "out"] = p.communicate()[0]; continue
            dest = reg[0][1]
            res3[mode + "layout"] = call(dest, "/MenuBar", M, "GetLayout", "(iias)", (0, -1, []), "(u(ia{sv}av))")
            res3[mode + "title"] = call(dest, "/StatusNotifierItem", "org.freedesktop.DBus.Properties", "Get", "(ss)", ("org.kde.StatusNotifierItem", "Title"), "(v)")[0]
            if mode == "nul":
                t1 = time.time()
                res3["group"] = call(dest, "/MenuBar", M, "GetGroupProperties", "(aias)", ([1] * 4000, []), "(a(ia{sv}))")[0]
                try:
                    call(dest, "/MenuBar", M, "GetGroupProperties", "(aias)", ([1] * 200000, []), "(a(ia{sv}))"); res3["big"] = "без помилки"
                except GLib.Error as e: res3["big"] = str(e)
                res3["groupT"] = time.time() - t1
                call(dest, "/MenuBar", M, "Event", "(isvu)", (7, "clicked", GLib.Variant("s", ""), 0))
            else:
                call(dest, "/StatusNotifierItem", "org.kde.StatusNotifierItem", "SecondaryActivate", "(ii)", (1, 2))
            res3[mode + "out"] = p.communicate(timeout=30)[0]
    except Exception as e:
        res3["exc"] = repr(e)
    finally:
        GLib.idle_add(loop.quit)
threading.Thread(target=scen3).start()
loop.run()
ok("аудит: без винятків", "exc" not in res3, res3.get("exc"))
try:
    k0 = res3["nullayout"][1][2][0][1]
    ok("нульовий байт у підписі і назві прибрано, трей живий", k0.get("label") == "Відкрити" and res3.get("nultitle") == "Обрій" and "BYE" in res3.get("nulout", ""), (k0, res3.get("nultitle"), res3.get("nulout")))
except Exception as e:
    ok("нульовий байт у підписі і назві прибрано, трей живий", False, (e, res3))
ok("GetGroupProperties: 4000 однакових id - один запис; 200 000 - LimitsExceeded, швидко (%.1f с)" % res3.get("groupT", 99),
   len(res3.get("group", [])) == 1 and "LimitsExceeded" in res3.get("big", "") and res3.get("groupT", 99) < 5, (res3.get("groupT"), res3.get("big")))
try:
    L = res3["nomenulayout"][1]
    ok("трей без меню: GetLayout(0) - порожній корінь", L[0] == 0 and L[2] == [] and "BYE" in res3.get("nomenuout", ""), (L, res3.get("nomenuout")))
except Exception as e:
    ok("трей без меню: GetLayout(0) - порожній корінь", False, (e, res3))

print("трей і D-Bus: %d OK, %d провалів" % (passes, fails))
sys.exit(1 if fails else 0)
