#!/bin/bash
# nxhost-nx: print у канал (не термінал) скидається перед функціями, що чекають (12.12, прохання Обрію):
# рядок до sleep / tcpReceive має дійти до батька ДО кінця очікування, а не після виходу процесу.
# (sleep, httpServe, процеси й потоки скидали й раніше; мережа клієнта - tcpReceive, httpGet, ws... - ні)
#   NX_NEXT_NX=/tmp/hn/nx bash tests/nxhost/flush_test.sh
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
N="${NX_NEXT_NX:-/tmp/hn/nx}"
[ -x "$N" ] || { echo "нема $N"; exit 1; }
export NX_NO_CACHE=1 NX_HEADLESS=1 NX_PATH="$ROOT/lib"
WORK="$(mktemp -d)"; trap 'rm -rf "$WORK"' EXIT
cat > "$WORK/sleep.nx" <<'NX'
print("перший")
sleep(3000)
print("другий")
NX
cat > "$WORK/tcp.nx" <<'NX'
var c = tcpConnect("127.0.0.1", toInt(scriptArgs()[0]))
print("перший")
print(tcpReceive(c, 6))
NX
python3 - "$N" "$WORK" <<'PY'
import subprocess, sys, time, select, socket, threading
nx, work = sys.argv[1], sys.argv[2]
srv = socket.socket(); srv.bind(("127.0.0.1", 0)); srv.listen(1)
def late():   # відповідає лише через 3 с
    c, _ = srv.accept(); time.sleep(3); c.sendall(b"second"); time.sleep(0.5); c.close()
fails = 0
for name, args in [("sleep", []), ("tcpReceive", [str(srv.getsockname()[1])])]:
    if name == "tcpReceive":
        threading.Thread(target=late, daemon=True).start()
    p = subprocess.Popen([nx, f"{work}/{name.replace('Receive', '').lower()}.nx"] + args, stdout=subprocess.PIPE)
    t0 = time.time()
    r, _, _ = select.select([p.stdout], [], [], 2.0)
    first = p.stdout.readline().decode().strip() if r else ""
    dt = time.time() - t0
    rest = p.communicate(timeout=20)[0]
    ok = first == "перший" and dt < 2.0 and rest.strip() != b"" and p.returncode == 0
    fails += not ok
    print(("✅" if ok else "❌") + f" {name}: перший рядок за {dt:.2f} с (очікування 3 с), далі {rest!r}, код {p.returncode}")
print("flush: " + ("усе" if fails == 0 else f"{fails} провалів"))
sys.exit(1 if fails else 0)
PY
