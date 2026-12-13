# sys/dns проти ворожого DNS-сервера (прохід 12.12): петлі стиснення, вихід за межі, хибні лічильники,
# петлі CNAME, чуже питання, мітки з крапкою/нулем - помилка, а не падіння, зависання чи хибна адреса.
# Запуск: python3 tests/systems/dns_evil.py ШЛЯХ_ДО_dns_server_q
import socket, struct, subprocess, sys, threading
Q = sys.argv[1]
sk = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sk.bind(("127.0.0.1", 0))
PORT = sk.getsockname()[1]
mode = {"m": None}

def enc(name):
    return b"".join(bytes([len(l)]) + l for l in name.encode().split(b".") if l) + b"\0"

def rr(name_bytes, typ, data, cls=1):
    return name_bytes + struct.pack(">HHIH", typ, cls, 60, len(data)) + data

def answer(q):
    qid = q[:2]
    qname_end = q.index(b"\0", 12) + 1
    qsec = q[12:qname_end + 4]
    qname = q[12:qname_end]
    hdr = lambda qd, an, rc=0: qid + struct.pack(">BBHHHH", 0x81, 0x80 | rc, qd, an, 0, 0)
    a = struct.pack(">BBBB", 10, 9, 8, 7)
    m = mode["m"]
    if m == "ok":
        return hdr(1, 1) + qsec + rr(b"\xc0\x0c", 1, a)
    if m == "cname_ok":
        return hdr(1, 2) + qsec + rr(b"\xc0\x0c", 5, enc("b.test")) + rr(enc("b.test"), 1, a)
    if m == "ptr_loop":          # вказівник сам на себе
        return hdr(1, 1) + qsec + rr(b"\xc0" + bytes([12 + len(qsec)]), 1, a)
    if m == "ptr_out":           # вказівник за межі
        return hdr(1, 1) + qsec + rr(b"\xff\xff", 1, a)
    if m == "an_huge":           # 65535 відповідей, а є одна
        return hdr(1, 65535) + qsec + rr(b"\xc0\x0c", 1, a)
    if m == "rdlen_out":
        return hdr(1, 1) + qsec + b"\xc0\x0c" + struct.pack(">HHIH", 1, 1, 60, 5000) + a
    if m == "cname_loop":        # ім'я -> b -> ім'я -> ...
        return hdr(1, 2) + qsec + rr(b"\xc0\x0c", 5, enc("b.test")) + rr(enc("b.test"), 5, qname)
    if m == "wrong_q":           # питання не те (підробка «на авось»)
        return hdr(1, 1) + enc("other.test") + b"\0\1\0\1" + rr(enc("other.test"), 1, a)
    if m == "no_q":
        return hdr(0, 1) + rr(qname, 1, a)
    if m == "nx_no_q":           # «нема імені» без питання - підробка, що зупинила б пошук
        return hdr(0, 0, 3)
    if m == "nx_ok":
        return hdr(1, 0, 3) + qsec
    if m == "fake_then_real":    # спершу підробка з чужим питанням, потім справжня
        mode["then"] = hdr(1, 1) + qsec + rr(b"\xc0\x0c", 1, a)
        return hdr(1, 1) + enc("evil.test") + b"\0\1\0\1" + rr(enc("evil.test"), 1, struct.pack(">BBBB", 6, 6, 6, 6))
    if m == "zero_label":        # нульовий байт усередині мітки
        return hdr(1, 1) + qsec + rr(b"\x06x\0test\0", 1, a)
    if m == "dot_label":         # одна мітка "x.test" замість x і test - текстом те саме ім'я
        return hdr(1, 1) + b"\x06x.test\0" + b"\0\1\0\1" + rr(b"\xc0\x0c", 1, a)
    if m == "dot_answer":        # відповідь на ім'я з міткою "x.test" (одна мітка з крапкою)
        return hdr(1, 1) + qsec + rr(b"\x06x.test\0", 1, a)
    if m == "long_name":         # 300 байтів міток
        return hdr(1, 1) + qsec + rr((b"\x3f" + b"a" * 63) * 5 + b"\0", 1, a)
    if m == "wrong_id":
        return bytes([q[0] ^ 1, q[1]]) + hdr(1, 1)[2:] + qsec + rr(b"\xc0\x0c", 1, a)
    if m == "truncated":
        return (hdr(1, 1) + qsec + rr(b"\xc0\x0c", 1, a))[:-3]
    return b""

def serve():
    while True:
        q, addr_ = sk.recvfrom(4096)
        r = answer(q)
        if r:
            sk.sendto(r, addr_)
            t = mode.pop("then", None)
            if t:
                sk.sendto(t, addr_)

threading.Thread(target=serve, daemon=True).start()
fails = 0
def case(m, name, want_ip):
    global fails
    mode["m"] = m
    try:
        out = subprocess.run([Q, str(PORT), name], capture_output=True, text=True, timeout=10)
        got = out.stdout.strip()
        if want_ip == "any":   # лише без падіння й зависання (перший правильний запис - можна взяти)
            ok = out.returncode in (0, 1) and got != ""
        else:
            ok = (got == want_ip) if want_ip[0].isdigit() else (out.returncode == 1 and want_ip in got)
        detail = got
        if out.returncode < 0:
            ok = False
            detail = "сигнал %d" % -out.returncode
    except subprocess.TimeoutExpired:
        ok, detail = False, "зависло"
    print(("  OK    " if ok else "  ПРОВАЛ ") + m + " -> " + detail)
    if not ok:
        fails += 1

case("ok", "x.test", "10.9.8.7")
case("cname_ok", "x.test", "10.9.8.7")
case("an_huge", "x.test", "any")
case("fake_then_real", "x.test", "10.9.8.7")
case("nx_ok", "x.test", "ім'я не знайдено")
BAD = "хибна відповідь"
TMO = "не відповів"
for m, want in [("ptr_loop", BAD), ("ptr_out", BAD), ("rdlen_out", BAD), ("cname_loop", "ім'я не знайдено"),
                ("wrong_q", TMO), ("no_q", TMO), ("nx_no_q", TMO), ("dot_label", TMO), ("dot_answer", BAD),
                ("zero_label", BAD), ("long_name", BAD), ("wrong_id", TMO), ("truncated", BAD)]:
    case(m, "x.test", want)
print("dns_evil: %s" % ("усе" if fails == 0 else "%d провалів" % fails))
sys.exit(1 if fails else 0)
