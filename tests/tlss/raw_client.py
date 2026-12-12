# Сирий клієнт TLS 1.3 (x25519, AES-128-GCM, повне рукостискання з Finished) для перевірки сервера lib/sys/tlss.nx
# на рівні записів. Написав аудитор 13.12.2026; використовує tests/tlss/records_test.py.
import os, socket, struct, hmac, hashlib, subprocess, tempfile, time, queue, threading, sys
from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey, X25519PublicKey
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.hazmat.primitives import serialization

u8=lambda v: struct.pack(">B",v); u16=lambda v: struct.pack(">H",v); u24=lambda v: struct.pack(">I",v)[1:]
def hkdf_ext(salt,ikm): return hmac.new(salt or b"\0"*32,ikm,hashlib.sha256).digest()
def hkdf_exp(prk,info,n):
    out=b"";t=b"";i=1
    while len(out)<n:
        t=hmac.new(prk,t+info+bytes([i]),hashlib.sha256).digest();out+=t;i+=1
    return out[:n]
def label(sec,lab,ctx,n):
    full=b"tls13 "+lab
    return hkdf_exp(sec,u16(n)+u8(len(full))+full+u8(len(ctx))+ctx,n)
H=lambda b: hashlib.sha256(b).digest()
def derive(sec,lab,th): return label(sec,lab,th,32)

def setup_server():
    T=tempfile.mkdtemp()
    P=lambda n: os.path.join(T,n)
    sh=lambda *a: subprocess.run(list(a),capture_output=True)
    sh("openssl","genpkey","-algorithm","EC","-pkeyopt","ec_paramgen_curve:P-256","-out",P("k"))
    sh("openssl","req","-x509","-new","-key",P("k"),"-subj","/CN=localhost","-days","3","-addext","subjectAltName=DNS:localhost","-out",P("c"))
    return P("c"),P("k")

class Srv:
    def __init__(s,echo):
        c,k=setup_server()
        so=socket.socket();so.bind(("127.0.0.1",0));s.port=so.getsockname()[1];so.close()
        s.p=subprocess.Popen([echo,str(s.port),c,k],stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True)
        assert s.p.stdout.readline().strip()=="READY"
        s.q=queue.Queue()
        threading.Thread(target=lambda:[s.q.put(l.strip()) for l in s.p.stdout],daemon=True).start()
    def line(s,t=10):
        try: return s.q.get(timeout=t)
        except queue.Empty: return None
    def stop(s):
        try:
            c=Conn(s.port); c.handshake(); c.send(b"STOP\n"); 
        except Exception as e: pass
        time.sleep(0.3); s.p.kill()

class Conn:
    def __init__(s,port):
        s.s=socket.create_connection(("127.0.0.1",port)); s.s.settimeout(5); s.buf=b""
    def rawrec(s,t,payload,ver=3):
        s.s.sendall(bytes([t,3,ver])+u16(len(payload))+payload)
    def readrec(s):
        while len(s.buf)<5:
            d=s.s.recv(65536)
            if not d: return None
            s.buf+=d
        n=struct.unpack(">H",s.buf[3:5])[0]
        while len(s.buf)<5+n:
            d=s.s.recv(65536)
            if not d: return None
            s.buf+=d
        r=(s.buf[0],s.buf[5:5+n],s.buf[:5]); s.buf=s.buf[5+n:]; return r
    def ch(s,suites=(0x1301,),groups=(0x1d,),sid=None):
        s.priv=X25519PrivateKey.generate()
        pub=s.priv.public_key().public_bytes(serialization.Encoding.Raw,serialization.PublicFormat.Raw)
        sid=os.urandom(32) if sid is None else sid
        ex=b""
        def E(t,b):
            nonlocal ex; ex+=u16(t)+u16(len(b))+b
        E(43,u8(2)+u16(0x0304))
        E(10,u16(2*len(groups))+b"".join(u16(g) for g in groups))
        E(13,u16(2)+u16(0x0403))
        E(51,u16(36)+u16(0x1d)+u16(32)+pub)
        body=u16(0x0303)+os.urandom(32)+u8(len(sid))+sid+u16(2*len(suites))+b"".join(u16(x) for x in suites)+b"\x01\x00"+u16(len(ex))+ex
        m=u8(1)+u24(len(body))+body
        s.tr=m
        s.rawrec(22,m,1)
    def keys(s,sec):
        return label(sec,b"key",b"",16), label(sec,b"iv",b"",12)
    def handshake(s,finish=True,checkonly=False):
        s.ch()
        r=s.readrec(); assert r and r[0]==22,r
        sh=r[1]; s.tr+=sh
        # parse ks
        i=2+32; sl=sh[4+i-0] if False else None
        b=sh[4:]; p=34; sl=b[p]; p+=1+sl+2+1
        el=struct.unpack(">H",b[p:p+2])[0]; p+=2; e=b[p:p+el]; q=0; srvpub=None
        while q<len(e):
            t,l=struct.unpack(">HH",e[q:q+4]); 
            if t==51: srvpub=e[q+8:q+4+l]
            q+=4+l
        shared=s.priv.exchange(X25519PublicKey.from_public_bytes(srvpub))
        early=hkdf_ext(b"\0"*32,b"\0"*32)
        hsec=hkdf_ext(derive(early,b"derived",H(b"")),shared)
        th=H(s.tr)
        s.chs=derive(hsec,b"c hs traffic",th); shs=derive(hsec,b"s hs traffic",th)
        s.hsec=hsec
        rk,riv=s.keys(shs); s.rk=AESGCM(rk); s.riv=riv; s.rseq=0
        s.wk=None
        hsbuf=b""
        while True:
            r=s.readrec()
            if r is None: raise Exception("EOF in flight")
            if r[0]==20: continue
            if r[0]==21: raise Exception("alert %r"%r[1])
            pt=s.dec(r)
            hsbuf+=pt[0]
            if not pt[1]==22: raise Exception("type")
            done=False
            while len(hsbuf)>=4:
                ml=struct.unpack(">I",b"\0"+hsbuf[1:4])[0]
                if len(hsbuf)<4+ml: break
                m=hsbuf[:4+ml]; hsbuf=hsbuf[4+ml:]
                if m[0]==20:
                    sfin_th=H(s.tr); s.tr+=m; done=True
                else: s.tr+=m
            if done: break
        ms=hkdf_ext(derive(hsec,b"derived",H(b"")),b"\0"*32)
        th=H(s.tr)
        s.cap=derive(ms,b"c ap traffic",th); s.sap=derive(ms,b"s ap traffic",th)
        # client finished
        wk,wiv=s.keys(s.chs); s.wk=AESGCM(wk); s.wiv=wiv; s.wseq=0
        fk=label(s.chs,b"finished",b"",32)
        vd=hmac.new(fk,H(s.tr),hashlib.sha256).digest()
        s.fin=u8(20)+u24(32)+vd
        if finish:
            s.sendenc(22,s.fin)
            s.switch()
    def switch(s):
        s.tr+=s.fin
        wk,wiv=s.keys(s.cap); s.wk=AESGCM(wk); s.wiv=wiv; s.wseq=0
        rk,riv=s.keys(s.sap); s.rk=AESGCM(rk); s.riv=riv; s.rseq=0
        s.cur_c=s.cap; s.cur_s=s.sap
    def nonce(s,iv,seq):
        return bytes(a^b for a,b in zip(iv,b"\0"*4+struct.pack(">Q",seq)))
    def dec(s,r):
        pt=s.rk.decrypt(s.nonce(s.riv,s.rseq),r[1],r[2]); s.rseq+=1
        pt=pt.rstrip(b"\0"); return pt[:-1],pt[-1]
    def sendenc(s,t,data,pad=0,raw_inner=None):
        inner=data+bytes([t])+b"\0"*pad if raw_inner is None else raw_inner
        hdr=bytes([23,3,3])+u16(len(inner)+16)
        ct=s.wk.encrypt(s.nonce(s.wiv,s.wseq),inner,hdr); s.wseq+=1
        s.s.sendall(hdr+ct)
    def send(s,d): s.sendenc(23,d)
    def recv_all(s,t=1.0):
        s.s.settimeout(t); out=[]
        try:
            while True:
                r=s.readrec()
                if r is None: out.append("EOF"); break
                if r[0]==23:
                    try: d=s.dec(r); out.append(d)
                    except Exception as e: out.append(("decfail",str(e)))
                else: out.append(("plain",r[0],r[1]))
        except socket.timeout: pass
        except ConnectionResetError: out.append("RST")
        return out
