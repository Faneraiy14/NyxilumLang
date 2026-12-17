# Проба: скільки байтів неблокувальний send() приймає на loopback, поки клієнт НЕ читає (SO_RCVBUF 64 КБ)
import socket, sys, time
N = 20 * 1000 * 1000
data = b"x" * N
def run(chunk, label, rcvbuf=65536, sndbuf=None):
    ls = socket.socket(); ls.bind(("127.0.0.1", 0)); ls.listen(1)
    c = socket.socket()
    if rcvbuf: c.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, rcvbuf)
    c.connect(ls.getsockname())
    s, _ = ls.accept()
    if sndbuf is not None: s.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, sndbuf)
    s.setblocking(False)
    off = 0; calls = 0; t0 = time.time()
    while off < N and time.time() - t0 < 3:
        try:
            r = s.send(data[off:off + chunk]); calls += 1
            if r <= 0: break
            off += r
        except BlockingIOError:
            time.sleep(0.05)
            try:
                r = s.send(data[off:off + chunk]); calls += 1; off += r
            except BlockingIOError:
                break
    print("%-34s прийнято %9d байтів за %d викликів (SO_SNDBUF=%d, SO_RCVBUF клієнта=%d)" % (
        label, off, calls, s.getsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF), c.getsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF)), flush=True)
    s.close(); c.close(); ls.close()
print(sys.platform, sys.version)
run(N, "один send на все (як nx зараз)")
run(65536, "порції по 64 КБ")
run(262144, "порції по 256 КБ")
run(N, "один send, без SO_RCVBUF", rcvbuf=None)
run(65536, "64 КБ, без SO_RCVBUF", rcvbuf=None)
