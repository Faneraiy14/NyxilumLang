#!/bin/bash
# nxhost-nx: httpDownload(url, шлях, заголовки?, timeoutS?) - тіло одразу у файл (лаунчер на Рамі: jar, JDK).
# Лише господар Nyx (у C/.NET такої функції нема). Локальний сервер python: файл, переадресація, 404, заголовок.
#   NX_NEXT_NX=/tmp/nx/nx bash tests/nxhost/download_test.sh
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
N="${NX_NEXT_NX:-/tmp/proc-out/nx}"
[ -x "$N" ] || { echo "нема $N"; exit 1; }
export NX_NO_CACHE=1 NX_HEADLESS=1 NX_PATH="$ROOT/lib"
WORK="$(mktemp -d)"
trap 'kill $SRV 2>/dev/null; [ -n "$KEEP" ] && echo "$WORK" || rm -rf "$WORK"' EXIT
head -c 3000000 /dev/urandom > "$WORK/big.bin"
printf 'a\0b' > "$WORK/nul.bin"
cat > "$WORK/srv.py" <<'PY'
import http.server, os, sys
D = sys.argv[1]
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        if self.path == "/go":
            self.send_response(302); self.send_header("Location", "/big.bin"); self.end_headers(); return
        if self.path == "/hdr":
            v = (self.headers.get("X-Test") or "").encode()
            self.send_response(200); self.send_header("Content-Length", str(len(v))); self.end_headers(); self.wfile.write(v); return
        p = os.path.join(D, self.path.lstrip("/"))
        if not os.path.isfile(p):
            self.send_response(404); self.send_header("Content-Length", "0"); self.end_headers(); return
        b = open(p, "rb").read()
        self.send_response(200); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
s = http.server.HTTPServer(("127.0.0.1", 0), H)
open(os.path.join(D, "port"), "w").write(str(s.server_address[1]))
s.serve_forever()
PY
python3 "$WORK/srv.py" "$WORK" & SRV=$!
for _ in $(seq 50); do [ -s "$WORK/port" ] && break; sleep 0.1; done
PORT=$(cat "$WORK/port")
cat > "$WORK/t.nx" <<EOF2
extern func httpDownload(url, path, headers, timeoutS)
extern func fileDigest(alg, path)
func yn(v) {
    if v { return "так" }
    return "ні"
}
func main() {
    var b = "http://127.0.0.1:$PORT"
    var r = httpDownload(b + "/go", "$WORK/out/big.bin", null, 30)
    print("redirect: " + toString(r.status) + " " + toString(r.size))
    r = httpDownload(b + "/nul.bin", "$WORK/out/nul.bin", null, 30)
    print("nul: " + toString(r.status) + " " + toString(r.size))
    r = httpDownload(b + "/missing", "$WORK/out/missing.bin", null, 30)
    print("404: " + toString(r.status) + " " + toString(r.size) + " " + yn(fileExists("$WORK/out/missing.bin")))
    var h = newMap()
    mapSet(h, "X-Test", "fl-rama")
    r = httpDownload(b + "/hdr", "$WORK/out/hdr.txt", h, 30)
    print("hdr: " + readFile("$WORK/out/hdr.txt"))
    try {
        httpDownload(b + "/nul.bin", "$WORK/no/such/dir/x", null, 30)
        print("bad dir: без помилки")
    } catch (e) {
        print("bad dir: помилка")
    }
    print("part: " + yn(fileExists("$WORK/out/big.bin.part")))
    // SHA-1 файла потоково (звірка з маніфестами Minecraft) - з sha1sum нижче
    print("sha1: " + fileDigest("SHA-1", "$WORK/out/big.bin"))
    print("sha1-3: " + fileDigest("SHA-1", "$WORK/out/nul.bin"))
}
EOF2
mkdir -p "$WORK/out"
got=$("$N" "$WORK/t.nx" 2>&1)
want="redirect: 200 3000000
nul: 200 3
404: 404 0 ні
hdr: fl-rama
bad dir: помилка
part: ні
sha1: $(sha1sum "$WORK/big.bin" | cut -c1-40)
sha1-3: $(sha1sum "$WORK/nul.bin" | cut -c1-40)"
fail=0
[ "$got" = "$want" ] || { echo "ПРОВАЛ: вивід"; diff <(echo "$want") <(echo "$got"); fail=1; }
cmp -s "$WORK/big.bin" "$WORK/out/big.bin" || { echo "ПРОВАЛ: big.bin не збігся"; fail=1; }
cmp -s "$WORK/nul.bin" "$WORK/out/nul.bin" || { echo "ПРОВАЛ: nul.bin не збігся"; fail=1; }
[ $fail = 0 ] && echo "download_test: OK" || exit 1
