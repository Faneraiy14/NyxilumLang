#!/usr/bin/env python3
"""tests/notify/notify_test.py NX - lib/notify.nx проти фальшивого сервера сповіщень на приватній сесійній шині
(dbus-run-session; справжнього робочого столу не чіпає). Запуск: python3 tests/notify/notify_test.py шлях/до/nx"""
import os, subprocess, sys, threading
if os.environ.get("NT_INNER") != "1":
    env = dict(os.environ, NT_INNER="1")
    env.pop("DBUS_SESSION_BUS_ADDRESS", None)
    sys.exit(subprocess.run(["dbus-run-session", "--", sys.executable, "-u"] + sys.argv, env=env).returncode)

from gi.repository import Gio, GLib
NX = sys.argv[1]
HERE = os.path.dirname(os.path.abspath(__file__))
XML = """<node><interface name="org.freedesktop.Notifications">
<method name="Notify"><arg type="s" direction="in"/><arg type="u" direction="in"/><arg type="s" direction="in"/>
<arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="as" direction="in"/><arg type="a{sv}" direction="in"/>
<arg type="i" direction="in"/><arg type="u" direction="out"/></method></interface></node>"""
got = []
def call(conn, sender, path, iface, method, params, inv):
    got.append(params.unpack())
    inv.return_value(GLib.Variant("(u)", (40 + len(got),)))
bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
node = Gio.DBusNodeInfo.new_for_xml(XML)
bus.register_object("/org/freedesktop/Notifications", node.interfaces[0], call, None, None)
Gio.bus_own_name_on_connection(bus, "org.freedesktop.Notifications", 0, None, None)
loop = GLib.MainLoop()
out = {}
def run():
    env = dict(os.environ, NX_NO_CACHE="1")
    r = subprocess.run([NX, os.path.join(HERE, "send.nx")], capture_output=True, text=True, timeout=60, env=env)
    out["o"] = r.stdout + r.stderr
    GLib.idle_add(loop.quit)
GLib.timeout_add(300, lambda: (threading.Thread(target=run).start(), False)[1])
GLib.timeout_add(90000, loop.quit)
loop.run()
o = out.get("o", "")
passes = fails = 0
def ok(name, cond, info=""):
    global passes, fails
    if cond: passes += 1; print("  OK    " + name)
    else: fails += 1; print("  ПРОВАЛ " + name + "  " + str(info)[:400])
ok("отримано два виклики Notify", len(got) == 2, (got, o))
if len(got) == 2:
    a = got[0]
    ok("app, summary, body (UTF-8, емодзі, \\n)", a[0] == "Обрій" and a[3] == "Привіт 👋" and a[4] == "Нікіта: перше повідомлення\nдругий рядок", a)
    ok("replaces 0, actions порожні, timeout 5000", a[1] == 0 and a[5] == [] and a[7] == 5000, a)
    ok("hints: urgency = 2 (байт)", a[6].get("urgency") == 2, a[6])
    b = got[1]
    ok("друге: replaces = id першого, порожні hints, timeout -1, типове ім'я програми", b[1] == 41 and b[6] == {} and b[7] == -1 and b[0] == "NyxilumLang", b)
ok("id повернуто програмі", "ID1 41 null" in o and "ID2 42 null" in o, o)
# без шини - null і зрозуміла помилка, не падіння
env = dict(os.environ, DBUS_SESSION_BUS_ADDRESS="unix:path=/nonexistent/bus", XDG_RUNTIME_DIR="/nonexistent", NX_NO_CACHE="1")
r = subprocess.run([NX, os.path.join(HERE, "send.nx")], capture_output=True, text=True, timeout=60, env=env)
ok("без шини: null + текст помилки", "ID1 null D-Bus" in r.stdout, r.stdout + r.stderr)
print("сповіщення (D-Bus): %d OK, %d провалів" % (passes, fails))
sys.exit(1 if fails else 0)
