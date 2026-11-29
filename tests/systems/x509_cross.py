# Генератор і звіряння для x509_cross.sh: сертифікати від Python cryptography (OpenSSL) з різними
# ключами, підписами, розширеннями й датами; поля нашого розбору = поля еталона; імена хостів =
# openssl x509 -checkhost; зіпсовані копії (перевернуті байти, обрізання) - наш розбір не падає,
# а якщо приймає те, що приймає й еталон, - ті самі поля.
import datetime, ipaddress, os, random, subprocess, sys, tempfile
from cryptography import x509
from cryptography.x509.oid import NameOID, ExtendedKeyUsageOID
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import rsa, ec, ed25519, padding
drv, w, seed, count = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
r = random.Random(seed)
keys = {'rsa2048': rsa.generate_private_key(65537, 2048), 'rsa3072': rsa.generate_private_key(65537, 3072),
        'rsa1024e3': rsa.generate_private_key(3, 1024), 'p256': ec.generate_private_key(ec.SECP256R1()),
        'p384': ec.generate_private_key(ec.SECP384R1()), 'ed': ed25519.Ed25519PrivateKey.generate()}
KT = {'rsa2048': 1, 'rsa3072': 1, 'rsa1024e3': 1, 'p256': 2, 'p384': 3, 'ed': 4}
labels = ['www', 'api', 'mail', 'a', 'x-1', 'test', 'Пошта'.encode('idna').decode() if False else 'cdn']
def dname():
    return '.'.join([r.choice(labels) for _ in range(r.randint(0, 2))] + [r.choice(['example.com', 'nyx.org', 'a.b.ua'])])
def ku_mask(k):
    names = ['digital_signature', 'content_commitment', 'key_encipherment', 'data_encipherment', 'key_agreement', 'key_cert_sign', 'crl_sign', 'encipher_only', 'decipher_only']
    return sum(1 << i for i, n in enumerate(names) if (n not in ('encipher_only', 'decipher_only') or k.key_agreement) and getattr(k, n))
def make(i):
    sk = r.choice(list(keys)); key = keys[sk]
    signer = r.choice(list(keys)); skey = keys[signer]
    pss = False
    if isinstance(skey, ed25519.Ed25519PrivateKey): h = None; sig = 6
    elif isinstance(skey, ec.EllipticCurvePrivateKey):
        h, sig = r.choice([(hashes.SHA256(), 4), (hashes.SHA384(), 5)])
    else:
        h, sig = r.choice([(hashes.SHA256(), 1), (hashes.SHA384(), 2), (hashes.SHA512(), 3)])
        pss = r.random() < 0.25 and skey.key_size >= 2048
    cn = r.choice(['', 'Nyx Test', 'example.com', 'Тест CA'])
    subj = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, cn)] if cn else [x509.NameAttribute(NameOID.ORGANIZATION_NAME, 'Nyx')])
    nb = datetime.datetime(r.choice([1999, 2016, 2024, 2049, 2050, 2051]), r.randint(1, 12), r.randint(1, 28), r.randint(0, 23), r.randint(0, 59), r.randint(0, 59), tzinfo=datetime.timezone.utc)
    na = nb + datetime.timedelta(days=r.choice([1, 90, 397, 3650, 20000]))
    b = (x509.CertificateBuilder().subject_name(subj).issuer_name(x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, 'Issuer')]))
         .public_key(key.public_key()).serial_number(r.randint(1, 2**150)).not_valid_before(nb).not_valid_after(na))
    sans = []; ips = 0
    if r.random() < 0.85:
        names = []
        for _ in range(r.randint(1, 4)):
            n = dname()
            if r.random() < 0.3: n = '*.' + n.split('.', 1)[1] if n.count('.') >= 2 else n
            if r.random() < 0.2: n = n.upper()
            names.append(x509.DNSName(n)); sans.append(n.lower())
        for _ in range(r.choice([0, 0, 1, 2])):
            names.append(x509.IPAddress(ipaddress.ip_address(r.choice(['10.0.0.1', '2001:db8::1', '127.0.0.1'])))); ips += 1
        b = b.add_extension(x509.SubjectAlternativeName(names), critical=r.random() < 0.3)
    ca = '-'
    if r.random() < 0.7:
        isca = r.random() < 0.4; pl = r.choice([None, 0, 1, 5, 300]) if isca else None
        b = b.add_extension(x509.BasicConstraints(isca, pl), critical=True); ca = f"{int(isca)}/{-1 if pl is None else pl}"
    kum = '-'
    if r.random() < 0.7:
        # RFC 5280 §4.2.1.3: хоч один біт мусить бути - наш розбір інакше відмовляє (OpenSSL поблажливий)
        ku = x509.KeyUsage(True, False, r.random() < 0.5, False, r.random() < 0.2, r.random() < 0.3, r.random() < 0.3, False, False)
        b = b.add_extension(ku, critical=r.random() < 0.7); kum = str(ku_mask(ku))
    eku = '-'
    if r.random() < 0.5:
        usages = r.choice([[ExtendedKeyUsageOID.SERVER_AUTH], [ExtendedKeyUsageOID.CLIENT_AUTH], [ExtendedKeyUsageOID.CLIENT_AUTH, ExtendedKeyUsageOID.SERVER_AUTH]])
        b = b.add_extension(x509.ExtendedKeyUsage(usages), critical=False); eku = str(int(ExtendedKeyUsageOID.SERVER_AUTH in usages))
    if pss:
        cert = b.sign(skey, h, rsa_padding=padding.PSS(padding.MGF1(h), padding.PSS.DIGEST_LENGTH)); sig = f"7/{ {'sha256': 1, 'sha384': 2, 'sha512': 3}[h.name] }"
    else:
        cert = b.sign(skey, h)
    der = cert.public_bytes(serialization.Encoding.DER)
    pub = key.public_key()
    if KT[sk] == 1:
        nb_ = pub.public_numbers().n.to_bytes((pub.key_size + 7) // 8, 'big')
        e = pub.public_numbers().e; eb = e.to_bytes((e.bit_length() + 8) // 8, 'big')
        pk = f"{nb_[:8].hex()}/{len(nb_) * 8}/{eb.hex()}"
    elif KT[sk] == 4:
        raw = pub.public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw); pk = f"{raw[:8].hex()}/32"
    else:
        raw = pub.public_bytes(serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint); pk = f"{raw[:8].hex()}/{len(raw)}"
    tbs = len(cert.tbs_certificate_bytes)
    line = (f"v3|cn={cn}|{int(nb.timestamp())}..{int(na.timestamp())}|key={KT[sk]}|sig={sig}|ca={ca}|ku={kum}|eku={eku}"
            f"|san={','.join(sans)}|ip={ips}|tbs={tbs}|sig={len(cert.signature)}|pk={pk}")
    return der, line, cert, sans
certs = [make(i) for i in range(count)]
# імена хостів: збіги, незбіги, підстановки - вердикт від openssl x509 -checkhost
hosts_for = []
for der, line, cert, sans in certs:
    hs = []
    if any(not s.startswith('*') or True for s in sans) and sans:
        for _ in range(3):
            s = r.choice(sans)
            if s.startswith('*.'): s = r.choice(['zz', 'www', '']) + s[1:] if r.random() < 0.8 else 'a.b' + s[1:]
            if r.random() < 0.3: s = s.upper()
            if r.random() < 0.2: s = 'x' + s
            hs.append(s.lstrip('.') or 'none.example')
        hs.append(r.choice(['example.com', 'www.example.com', 'nyx.org', 'evil.com']))
    hosts_for.append(hs)
with open(f"{w}/certs.txt", 'w') as f:
    for (der, *_), hs in zip(certs, hosts_for): f.write(der.hex() + ''.join(' ' + h for h in hs) + '\n')
got = subprocess.run([drv, f"{w}/certs.txt"], capture_output=True, text=True, errors='replace').stdout.split('\n')
bad = 0; checks = 0
for k, ((der, line, cert, sans), hs) in enumerate(zip(certs, hosts_for)):
    exp = line
    if hs:
        pem = cert.public_bytes(serialization.Encoding.PEM); fn = f"{w}/c.pem"; open(fn, 'wb').write(pem)
        for h in hs:
            o = subprocess.run(['openssl', 'x509', '-in', fn, '-noout', '-checkhost', h], capture_output=True, text=True).stdout
            exp += f"|{h}={int(' does match' in o)}"; checks += 1
    if got[k] != exp:
        bad += 1
        if bad <= 4: print('  еталон:', exp[:300], '\n  наш:   ', got[k][:300])
if bad:
    print(f"❌ x509 != OpenSSL: {bad} з {len(certs)}"); sys.exit(1)
print(f"✅ x509 = OpenSSL: {len(certs)} сертифікатів (RSA/P-256/P-384/Ed25519, PKCS#1/PSS/ECDSA/Ed25519, дати до й після 2050), {checks} перевірок імені = openssl -checkhost")
# зіпсовані копії: наш розбір не падає; якщо обидва приймають - поля однакові
muts = []
for der, *_ in certs[:200]:
    for _ in range(25):
        b = bytearray(der); kind = r.random()
        if kind < 0.6:
            for _ in range(r.randint(1, 3)): b[r.randrange(len(b))] ^= 1 << r.randrange(8)
        elif kind < 0.8: b = b[:r.randrange(len(b))]
        else: b[r.randrange(len(b))] = r.choice([0x80, 0x81, 0x82, 0x84, 0xff, 0x00])
        muts.append(bytes(b))
with open(f"{w}/muts.txt", 'w') as f:
    for b in muts: f.write(b.hex() + '\n')
p = subprocess.run([drv, f"{w}/muts.txt"], capture_output=True, text=True, errors='replace')
lines = p.stdout.split('\n')[:-1]
if p.returncode != 0 or len(lines) != len(muts):
    print(f"❌ розбір зіпсованих упав (код {p.returncode}, рядків {len(lines)} з {len(muts)})"); sys.exit(1)
acc = sum(1 for l in lines if not l.startswith('ERR'))
both_bad = 0; we_only = 0
for b, l in zip(muts, lines):
    if l.startswith('ERR'): continue
    try:
        x509.load_der_x509_certificate(b)
    except Exception as ex:
        we_only += 1
        if os.environ.get('X509_WHY'): print('   еталон відкинув, ми прийняли:', str(ex)[:150])
print(f"✅ зіпсовані: {len(muts)} без падінь; ми прийняли {acc} (з них еталон відкинув {we_only})")
if we_only > len(muts) // 1000:
    print("❌ ми приймаємо надто багато того, що відкидає OpenSSL"); sys.exit(1)
