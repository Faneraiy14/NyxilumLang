#!/usr/bin/env python3
# Ворожий сервер БД (аудит 13.12): довжини повідомлень з чужого сервера не мають ставати розміром виділення пам'яті.
#   python3 tests/nxhost/db_evil.py NX
# Під ulimit -v (1.5 ГБ): старий tcpReceive виділяв n байтів наперед (postgres - до 2 ГБ одним заголовком) і падав;
# тепер буфер росте з даними, а lib/postgres.nx відкидає довжини < 4 і > 1 ГБ.
import os, socket, struct, subprocess, sys, tempfile, threading, resource

NX = os.path.abspath(sys.argv[1])
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
cases = [("0x7ffffff0", struct.pack(">I", 0x7ffffff0), "довжина повідомлення"),
         ("3", struct.pack(">I", 3), "довжина повідомлення"),
         ("1 ГБ (понад maxMessage 64 МБ)", struct.pack(">I", 1 << 30) + b"abcdef", "maxMessage"),
         ("64 МБ і обрив", struct.pack(">I", 64 << 20) + b"abcdef", "з'єднання закрито"),
         ("SCRAM i=10000000", b"scram", "ітерацій"),
         ("безкінечні Notice", b"flood", "забагато повідомлень"),
         ("tcpReceive(2 млрд), 6 байтів і обрив", b"abcdef", "з'єднання закрито")]
l = socket.socket(); l.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); l.bind(("127.0.0.1", 0)); l.listen(8)
port = l.getsockname()[1]

def serve():
    for name, ln, _ in cases:
        c, _ = l.accept()
        try:
            c.settimeout(5)
            if name.startswith("tcpReceive"):
                c.sendall(ln)
            elif ln == b"scram":
                c.recv(4096)
                mech = b"SCRAM-SHA-256\0\0"
                c.sendall(b"R" + struct.pack(">II", 8 + len(mech), 10) + mech)
                d = c.recv(4096)                      # SASLInitialResponse: ... n,,n=,r=NONCE
                nonce = d[d.index(b"r=") + 2:].split(b",")[0]
                sf = b"r=" + nonce + b"srv,s=c2FsdA==,i=10000000"
                c.sendall(b"R" + struct.pack(">II", 8 + len(sf), 11) + sf)
                c.recv(4096)
            elif ln == b"flood":
                c.recv(4096)
                one = b"N" + struct.pack(">I", 5) + b"\0"
                try:
                    for _ in range(200):
                        c.sendall(one * 100)
                except OSError:
                    pass
            else:
                c.recv(4096)       # StartupMessage
                c.sendall(b"R" + ln)
        except OSError:
            pass
        c.close()
threading.Thread(target=serve, daemon=True).start()

T = tempfile.mkdtemp()
prog = os.path.join(T, "evil.nx")
open(prog, "w").write('import "postgres"\nvar i = 0\nwhile i < %d {\n    try {\n        pgConnect("postgres://u:p@127.0.0.1:%d/db")\n'
                      '        print("ПІДКЛЮЧИВСЯ")\n    } catch (e) {\n        print("ВІДМОВА " + toString(e))\n    }\n    i = i + 1\n}\n'
                      'try {\n    var s = tcpConnect("127.0.0.1", %d)\n    tcpReceive(s, 2000000000)\n    print("ПРОЧИТАВ")\n} catch (e) {\n'
                      '    print("ВІДМОВА " + toString(e))\n}\n' % (len(cases) - 1, port, port))

def lim():
    resource.setrlimit(resource.RLIMIT_AS, (1536 << 20, 1536 << 20))
r = subprocess.run([NX, prog], capture_output=True, text=True, timeout=60, preexec_fn=lim,
                   env=dict(os.environ, NX_NO_CACHE="1", NX_PATH=os.path.join(ROOT, "lib")))
lines = r.stdout.strip().split("\n")
fails = 0
for i, (name, _, want) in enumerate(cases):
    got = lines[i] if i < len(lines) else "(нема: код %d, %s)" % (r.returncode, r.stderr.strip()[-200:])
    good = got.startswith("ВІДМОВА") and want in got
    fails += not good
    print("  %s postgres, довжина %s: %s" % ("OK    " if good else "ПРОВАЛ", name, got[:120]))
# regex (аудит 13.12): стек відкатів обмежено 16 млн записів - (?:a|b)*c на 40 млн символів дає помилку
# «забагато кроків», а не гігабайти (раніше ~1 ГБ стека + подвоєння realloc - падіння під ulimit)
rx = os.path.join(T, "rx.nx")
open(rx, "w").write('var s = repeat("ab", 20000000)\ntry {\n    print(regexTest(s, "(?:a|b)*c"))\n} catch (e) {\n    print("ВІДМОВА " + toString(e))\n}\n')
r = subprocess.run([NX, rx], capture_output=True, text=True, timeout=300, preexec_fn=lim,
                   env=dict(os.environ, NX_NO_CACHE="1", NX_PATH=os.path.join(ROOT, "lib")))
got = r.stdout.strip() or "(нема: код %d, %s)" % (r.returncode, r.stderr.strip()[-200:])
good = got.startswith("ВІДМОВА") and "кроків" in got
fails += not good
print("  %s regex (?:a|b)*c на 40 млн символів під ulimit: %s" % ("OK    " if good else "ПРОВАЛ", got[:120]))
# ?maxMessage= перевіряється до підключення (аудит 13.12): хибне значення - зрозуміла помилка, без сокета
mm = os.path.join(T, "mm.nx")
open(mm, "w").write('import "postgres"\ntry {\n    pgConnect("postgres://u@127.0.0.1:1/db?maxMessage=abc")\n} catch (e) {\n    print(toString(e))\n}\n')
r = subprocess.run([NX, mm], capture_output=True, text=True, timeout=60, env=dict(os.environ, NX_NO_CACHE="1", NX_PATH=os.path.join(ROOT, "lib")))
good = "maxMessage" in r.stdout and "1024" in r.stdout
fails += not good
print("  %s ?maxMessage=abc - помилка до підключення: %s" % ("OK    " if good else "ПРОВАЛ", (r.stdout + r.stderr).strip()[:120]))
# lib/url.nx (аудит 13.12): IPv6 у дужках, "=" у значенні параметра, неправильне %XX лишається як є
uu = os.path.join(T, "url.nx")
open(uu, "w").write('import "url"\nvar c = dbParseUrl("postgres://u:p%zz%40@[::1]:6543/db?options=-c search_path=app", 5432, "x")\n'
                    'print(mapGet(c, "host") + "|" + toString(mapGet(c, "port")) + "|" + mapGet(c, "password") + "|" + mapGet(c, "options") + "|" + mapGet(c, "database"))\n')
r = subprocess.run([NX, uu], capture_output=True, text=True, timeout=60, env=dict(os.environ, NX_NO_CACHE="1", NX_PATH=os.path.join(ROOT, "lib")))
want = "::1|6543|p%zz@|-c search_path=app|db"
good = r.stdout.strip() == want
fails += not good
print("  %s dbParseUrl: %s" % ("OK    " if good else "ПРОВАЛ", (r.stdout + r.stderr).strip()[:160]))
print("db_evil: %d OK, %d провалів" % (len(cases) + 3 - fails, fails))
sys.exit(1 if fails else 0)
