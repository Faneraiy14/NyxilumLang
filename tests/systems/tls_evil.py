# Зловмисний сервер TLS 1.3 для tls_evil.sh (написав ШІ-аудитор у сесії 30.11.2026): руками зібрані
# повідомлення й записи з порушеннями протоколу; крипто - Python cryptography (лише в тесті).
# Зловмисний сервер TLS 1.3 (TLS_AES_128_GCM_SHA256, X25519, лист P-256) для аудиту sys/tls.
# python3 evil.py port scenario certdir [extra]
import socket, sys, struct, hashlib, hmac, os
from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey, X25519PublicKey
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography import x509

port, scen, cdir = int(sys.argv[1]), sys.argv[2], sys.argv[3]
extra = sys.argv[4] if len(sys.argv) > 4 else ''
H = hashlib.sha256
HL = 32

def hkdf_extract(salt, ikm): return hmac.new(salt, ikm, H).digest()
def hkdf_expand(prk, info, l):
    out, t, i = b'', b'', 1
    while len(out) < l:
        t = hmac.new(prk, t + info + bytes([i]), H).digest(); out += t; i += 1
    return out[:l]
def expand_label(sec, label, ctx, l):
    lab = b'tls13 ' + label
    return hkdf_expand(sec, struct.pack('>H', l) + bytes([len(lab)]) + lab + bytes([len(ctx)]) + ctx, l)
def derive(sec, label, th): return expand_label(sec, label, th, HL)

def hsmsg(t, body): return bytes([t]) + struct.pack('>I', len(body))[1:] + body
def rec(t, body, ver=b'\x03\x03'): return bytes([t]) + ver + struct.pack('>H', len(body)) + body

class Keys:
    def __init__(self, sec):
        self.sec = sec
        self.k = AESGCM(expand_label(sec, b'key', b'', 16)); self.iv = expand_label(sec, b'iv', b'', 12); self.seq = 0
    def nonce(self):
        n = bytearray(self.iv)
        for i in range(8): n[11 - i] ^= (self.seq >> (8 * i)) & 255
        self.seq += 1
        return bytes(n)
    def seal(self, typ, data, pad=0):
        inner = data + bytes([typ]) + b'\x00' * pad
        hdr = b'\x17\x03\x03' + struct.pack('>H', len(inner) + 16)
        return hdr + self.k.encrypt(self.nonce(), inner, hdr)
    def open(self, r):
        hdr = r[:5]; return self.k.decrypt(self.nonce(), r[5:], hdr)

def recvn(s, n):
    b = b''
    while len(b) < n:
        c = s.recv(n - len(b))
        if not c: raise EOFError
        b += c
    return b
def recvrec(s):
    h = recvn(s, 5); return h, recvn(s, struct.unpack('>H', h[3:5])[0])

def parse_ch(body):
    sid = body[35:35 + body[34]]
    p = 35 + body[34]; cl = struct.unpack('>H', body[p:p+2])[0]; p += 2 + cl
    p += 1 + body[p]
    el = struct.unpack('>H', body[p:p+2])[0]; p += 2; end = p + el
    pub = None; sni = None
    while p < end:
        et, ln = struct.unpack('>HH', body[p:p+4]); d = body[p+4:p+4+ln]
        if et == 51:
            # шукаємо частку x25519 (29) серед кількох (клієнт шле ще X25519MLKEM768)
            k = 2
            while k + 4 <= len(d):
                g, kl = struct.unpack('>HH', d[k:k+4])
                if g == 29: pub = d[k+4:k+4+kl]
                k += 4 + kl
        if et == 0: sni = d[5:]
        p += 4 + ln
    return sid, pub, sni

leafname = extra if extra else 'p256'
leaf_der = x509.load_pem_x509_certificate(open(f'{cdir}/{leafname}.leaf', 'rb').read()).public_bytes(serialization.Encoding.DER)
chain = []
try:
    for blk in open(f'{cdir}/{leafname}.chain', 'rb').read().split(b'-----END CERTIFICATE-----')[:-1]:
        chain.append(x509.load_pem_x509_certificate(blk + b'-----END CERTIFICATE-----\n').public_bytes(serialization.Encoding.DER))
except FileNotFoundError: pass
keyfile = f'{cdir}/{leafname}.key' if os.path.exists(f'{cdir}/{leafname}.key') else f'{cdir}/p256.key'
skey = serialization.load_pem_private_key(open(keyfile, 'rb').read(), None)

ls = socket.socket(); ls.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
ls.bind(('127.0.0.1', port)); ls.listen(1)
# порт 0 - вільний від ОС (12.12: випадковий порт інколи був зайнятий - клієнт стукав не туди, тест мигав)
print('READY', ls.getsockname()[1], flush=True)
c, _ = ls.accept()
log = lambda *a: print('[srv]', *a, flush=True)

h, chrec = recvrec(c)
chmsg = chrec
sid, cpub, sni = parse_ch(chmsg[4:])
log('SNI', sni)

if scen == 'plain_close':
    # одразу після ClientHello - відкрите сповіщення close_notify
    c.sendall(rec(21, b'\x01\x00'))
    c.settimeout(3)
    try:
        while True:
            h, b = recvrec(c); log('GOT record type', h[0], 'len', len(b), 'data', b[:80])
    except Exception as e: log('end', e)
    sys.exit(0)

tr = H()
if scen.startswith('hrr'):
    HRR_RANDOM = bytes.fromhex('cf21ad74e59a6111be1d8c021e65b891c2a211167abb8c5e079e09e2c8a8339c')
    ex = struct.pack('>HHH', 43, 2, 0x0304)
    if scen == 'hrr_same': ex += struct.pack('>HHH', 51, 2, 29)
    # гібрид X25519MLKEM768 (08.12.2026, сценарії аудиту): HRR просить надіслану групу 4588;
    # HRR на secp256r1, а ServerHello потім обирає 4588 / 29
    if scen == 'hrr_4588': ex += struct.pack('>HHH', 51, 2, 4588)
    if scen in ('hrr23_sh4588', 'hrr23_sh29'): ex += struct.pack('>HHH', 51, 2, 23)
    hb = b'\x03\x03' + HRR_RANDOM + bytes([32]) + sid + b'\x13\x01\x00' + struct.pack('>H', len(ex)) + ex
    hrr = hsmsg(2, hb)
    tr.update(b'\xfe\x00\x00\x20' + H(chmsg).digest()); tr.update(hrr)
    c.sendall(rec(22, hrr))
    while True:
        h, chmsg = recvrec(c)
        if h[0] != 20: break
    sid2, cpub2, _ = parse_ch(chmsg[4:])
    log('CH2 same pub:', cpub2 == cpub)
    cpub = cpub2
tr.update(chmsg)
srv = X25519PrivateKey.generate()
spub = srv.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
shared = srv.exchange(X25519PublicKey.from_public_bytes(cpub or spub))
exts = struct.pack('>HHH', 43, 2, 0x0304) + struct.pack('>HHHH', 51, 36, 29, 32) + spub
# погані частки X25519MLKEM768 (ct ML-KEM 1088 || x25519 32): коротка (32), 1119/1121, нульова
# x25519-частина, довільний шифротекст (клієнт не падає, ключі просто не збігаються -> bad_record_mac;
# цей сервер ML-KEM не вміє, тож успішний гібрид перевіряє tls_cross.sh проти OpenSSL)
if scen in ('sh4588_short', 'hrr23_sh29'):
    exts = struct.pack('>HHH', 43, 2, 0x0304) + struct.pack('>HHHH', 51, 36, 4588 if scen == 'sh4588_short' else 29, 32) + spub
if scen in ('sh4588_zero', 'sh4588_rand', 'hrr23_sh4588', 'sh4588_len1119', 'sh4588_len1121'):
    body = os.urandom(1088) + (bytes(32) if scen == 'sh4588_zero' else spub)
    if scen == 'sh4588_len1119': body = body[:-1]
    if scen == 'sh4588_len1121': body = body + b'\x00'
    exts = struct.pack('>HHH', 43, 2, 0x0304) + struct.pack('>HHHH', 51, 4 + len(body), 4588, len(body)) + body
shbody = b'\x03\x03' + os.urandom(32) + bytes([32]) + sid + b'\x13\x01\x00' + struct.pack('>H', len(exts)) + exts
shm = hsmsg(2, shbody)
tr.update(shm)
c.sendall(rec(22, shm))
c.sendall(rec(20, b'\x01'))

early = hkdf_extract(b'\x00' * HL, b'\x00' * HL)
hsec = hkdf_extract(derive(early, b'derived', H(b'').digest()), shared)
th = tr.copy().digest()
chs = derive(hsec, b'c hs traffic', th); shs = derive(hsec, b's hs traffic', th)
wk = Keys(shs); rk = Keys(chs)

ee = hsmsg(8, b'\x00\x00'); tr.update(ee)
c.sendall(wk.seal(22, ee))
if scen == 'enc_close_after_ee':
    c.sendall(wk.seal(21, b'\x01\x00'))
    c.settimeout(3)
    try:
        while True:
            h, b = recvrec(c); log('GOT record type', h[0], 'len', len(b), 'data', b[:80])
    except Exception as e: log('end', e)
    sys.exit(0)

certlist = b''
for d in [leaf_der] + chain:
    certlist += struct.pack('>I', len(d))[1:] + d + b'\x00\x00'
cm = hsmsg(11, b'\x00' + struct.pack('>I', len(certlist))[1:] + certlist); tr.update(cm)
c.sendall(wk.seal(22, cm))
th = tr.copy().digest()
tosign = b' ' * 64 + b'TLS 1.3, server CertificateVerify\x00' + th
if isinstance(skey, ec.EllipticCurvePrivateKey):
    sig = skey.sign(tosign, ec.ECDSA(hashes.SHA256())); scheme = 0x0403
else:
    from cryptography.hazmat.primitives.asymmetric import padding
    sig = skey.sign(tosign, padding.PSS(padding.MGF1(hashes.SHA256()), 32), hashes.SHA256()); scheme = 0x0804
cv = hsmsg(15, struct.pack('>HH', scheme, len(sig)) + sig); tr.update(cv)
c.sendall(wk.seal(22, cv))
th = tr.copy().digest()
fk = expand_label(shs, b'finished', b'', HL)
fin = hsmsg(20, hmac.new(fk, th, H).digest()); tr.update(fin)
c.sendall(wk.seal(22, fin))
th = tr.copy().digest()
ms = hkdf_extract(derive(hsec, b'derived', H(b'').digest()), b'\x00' * HL)
cap = derive(ms, b'c ap traffic', th); sap = derive(ms, b's ap traffic', th)

# клієнт: CCS + Finished
while True:
    h, b = recvrec(c)
    if h[0] == 20: continue
    pt = rk.open(h + b); log('client hs msg type', pt[0]); break
ak = Keys(sap); rak = Keys(cap)
# запит клієнта
h, b = recvrec(c); pt = rak.open(h + b); log('client app', pt[:40])

if scen == 'ccs_after':
    c.sendall(rec(20, b'\x01'))
    c.sendall(ak.seal(23, b'HTTP/1.0 200 OK\r\n\r\nafter-CCS-accepted'))
    c.sendall(ak.seal(21, b'\x01\x00'))
elif scen == 'keyupdate_flood':
    n = int(os.environ.get('KU_N', '200000'))
    sec = sap; k = ak
    buf = []
    for i in range(n):
        buf.append(k.seal(22, hsmsg(24, b'\x00')))
        sec = expand_label(sec, b'traffic upd', b'', HL); k = Keys(sec)
        if len(buf) >= 5000: c.sendall(b''.join(buf)); buf = []
    c.sendall(b''.join(buf))
    c.sendall(k.seal(23, b'HTTP/1.0 200 OK\r\n\r\nflood-done'))
    c.sendall(k.seal(21, b'\x01\x00'))
elif scen == 'empty_flood':
    n = int(os.environ.get('KU_N', '100000'))
    c.sendall(b''.join(ak.seal(23, b'') for _ in range(n)))
    c.sendall(ak.seal(23, b'HTTP/1.0 200 OK\r\n\r\nempty-done'))
    c.sendall(ak.seal(21, b'\x01\x00'))
elif scen == 'bigpad':
    # 16000 байтів даних + 600 нулів підкладки: TLSInnerPlaintext > 2^14+1 (має бути record_overflow)
    c.sendall(ak.seal(23, b'HTTP/1.0 200 OK\r\n\r\n' + b'A' * 15980, pad=600))
    c.sendall(ak.seal(21, b'\x01\x00'))
elif scen == 'ku_bad':
    c.sendall(ak.seal(22, hsmsg(24, b'\x07')))
    sec = expand_label(sap, b'traffic upd', b'', HL); k = Keys(sec)
    c.sendall(k.seal(23, b'HTTP/1.0 200 OK\r\n\r\nku-req-7-accepted'))
    c.sendall(k.seal(21, b'\x01\x00'))
else:
    c.sendall(ak.seal(23, b'HTTP/1.0 200 OK\r\n\r\nhello'))
    c.sendall(ak.seal(21, b'\x01\x00'))
c.settimeout(3)
try:
    while True:
        h, b = recvrec(c); log('GOT', h[0], len(b))
except Exception as e: log('end', e)
