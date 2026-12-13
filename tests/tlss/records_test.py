#!/usr/bin/env python3
# Сервер TLS 1.3 (lib/sys/tlss.nx) на рівні записів - сирим клієнтом (raw_client.py), після повного рукостискання.
#   python3 tests/tlss/records_test.py ECHO_BINARY   (ECHO_BINARY - зібраний tests/tlss/echo.nx)
# Регресії аудиту 13.12.2026: запис із доповненням до межі 2^14+256 приймається; понад 2^14 відкритого тексту -
# record_overflow (22); KeyUpdate, чергований з 1 байтом даних, - «затоплення», а з даними >= 4 КБ між ними - ні;
# ChangeCipherSpec до ClientHello - відмова. Плюс відомі правильні відмови (KeyUpdate, порожні записи, сповіщення).
import os, sys, socket
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from raw_client import *

S = Srv(os.path.abspath(sys.argv[1]))
passes = fails = 0

def drain():
    while S.line(0.05) is not None:
        pass

def run(fn, finish=True):
    c = Conn(S.port)
    try:
        c.handshake(finish=finish)
        if finish:
            S.line(3)
        fn(c)
    except Exception as e:
        pass
    r = c.recv_all(0.6)
    l = S.line(2)
    c.s.close()
    drain()
    return l, r

def alert(r):
    for x in r:
        if isinstance(x, tuple) and len(x) == 2 and x[1] == 21 and len(x[0]) == 2:
            return x[0][1]
    return None

def data(r):
    return b"".join(x[0] for x in r if isinstance(x, tuple) and len(x) == 2 and x[1] == 23)

def ok(name, cond, info=""):
    global passes, fails
    if cond:
        passes += 1; print("  OK    " + name)
    else:
        fails += 1; print("  ПРОВАЛ " + name + "  " + repr(info)[:300])

def ku(c, req=0):
    c.sendenc(22, u8(24) + u24(1) + u8(req))
    c.cur_c = label(c.cur_c, b"traffic upd", b"", 32); wk, wiv = c.keys(c.cur_c); c.wk = AESGCM(wk); c.wiv = wiv; c.wseq = 0

l, r = run(lambda c: c.sendenc(23, b"x" * 16384, pad=200))
ok("запис 16384 байти + 200 нулів доповнення приймається (RFC 8446 §5.4)", data(r) == b"x" * 16384 and l is None, (l, alert(r)))
l, r = run(lambda c: c.sendenc(23, b"", raw_inner=b"y" * (16640 - 16)))
ok("шифротекст 16640 з відкритим текстом > 2^14 - record_overflow (22)", alert(r) == 22, (l, alert(r)))
l, r = run(lambda c: c.sendenc(23, b"", raw_inner=b"y" * (16641 - 16)))
ok("шифротекст 16641 - record_overflow (22)", alert(r) == 22, (l, alert(r)))
l, r = run(lambda c: c.sendenc(23, b"y" * 16384))
ok("рівно 16384 байти даних", data(r) == b"y" * 16384, (l, alert(r)))

def ku_data(n, size):
    def f(c):
        for i in range(n):
            ku(c)
            c.send(b"a" * size)
        c.send(b"\nok\n")
    return f
l, r = run(ku_data(100, 1))
ok("100 x (KeyUpdate + 1 байт) - затоплення KeyUpdate", l is not None and "KeyUpdate" in l and alert(r) == 10, (l, alert(r)))
l, r = run(ku_data(60, 4096))
ok("60 x (KeyUpdate + 4 КБ даних) - дозволено", l is None and data(r).endswith(b"\nok\n"), (l, alert(r)))
l, r = run(lambda c: [ku(c) for i in range(40)])
ok("40 KeyUpdate поспіль - затоплення", l is not None and "KeyUpdate" in l, l)
l, r = run(lambda c: c.sendenc(22, u8(24) + u24(1) + u8(2)))
ok("KeyUpdate зі значенням 2 - decode_error/illegal_parameter", alert(r) == 47, (l, alert(r)))
l, r = run(lambda c: c.sendenc(23, b"", raw_inner=b"\0" * 10))
ok("запис з одних нулів (без внутрішнього типу) - відмова", alert(r) == 10, (l, alert(r)))
l, r = run(lambda c: [c.sendenc(23, b"") for i in range(65)])
ok("65 порожніх записів поспіль - відмова", l is not None and alert(r) == 10, (l, alert(r)))
l, r = run(lambda c: c.sendenc(22, u8(24) + u24(65533)))
ok("повідомлення рукостискання понад 64 КБ - відмова", alert(r) == 22, (l, alert(r)))

# ChangeCipherSpec до ClientHello
c = Conn(S.port)
c.rawrec(20, b"\x01")
r = c.recv_all(0.6); l = S.line(2); c.s.close(); drain()
got = [x for x in r if isinstance(x, tuple) and x[0] == "plain" and x[1] == 21]
ok("ChangeCipherSpec до ClientHello - unexpected_message", l is not None and got and got[0][2][1] == 10, (l, r))
# і звичайна сумісність: CCS після ClientHello - як і раніше дозволено
def ccs_after_ch(c):
    pass
c = Conn(S.port)
try:
    c.handshake(finish=True)
    l = S.line(3)
    c.send(b"hi\n")
    r = c.recv_all(0.6)
    ok("звичайне з'єднання після всього", data(r) == b"hi\n", (l, r))
except Exception as e:
    ok("звичайне з'єднання після всього", False, e)
c.s.close(); drain()

S.stop()
print("tlss записи: %d OK, %d провалів" % (passes, fails))
sys.exit(1 if fails else 0)
