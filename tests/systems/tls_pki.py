# Тестова PKI для tls_cross.sh: корінь RSA, проміжний P-384 (pathLen 0), листи RSA/P-256/P-384/
# Ed25519 і навмисно погані (протермінований, чуже ім'я, без проміжного, чужий підпис, лист як
# видавець), чужий корінь. Генерує Python cryptography - лише в тесті.
import datetime, sys
from cryptography import x509
from cryptography.x509.oid import NameOID, ExtendedKeyUsageOID
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import rsa, ec, ed25519
out = sys.argv[1]
now = datetime.datetime.now(datetime.timezone.utc)
def name(cn): return x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, cn)])
def pem(k): return k.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption())
def cert(subj, key, issuer, ikey, ca, sans=None, h=hashes.SHA256(), nb=None, na=None, pathlen=None, eku=True):
    b = (x509.CertificateBuilder().subject_name(name(subj)).issuer_name(name(issuer)).public_key(key.public_key())
         .serial_number(x509.random_serial_number()).not_valid_before(nb or now - datetime.timedelta(days=1))
         .not_valid_after(na or now + datetime.timedelta(days=30)).add_extension(x509.BasicConstraints(ca, pathlen), True))
    if ca: b = b.add_extension(x509.KeyUsage(False, False, False, False, False, True, True, False, False), True)
    else:
        b = b.add_extension(x509.KeyUsage(True, False, False, False, False, False, False, False, False), True)
        if eku: b = b.add_extension(x509.ExtendedKeyUsage([ExtendedKeyUsageOID.SERVER_AUTH]), False)
    if sans: b = b.add_extension(x509.SubjectAlternativeName([x509.DNSName(s) for s in sans]), False)
    return b.sign(ikey, None if isinstance(ikey, ed25519.Ed25519PrivateKey) else h)
def wr(fn, *cs):
    open(f"{out}/{fn}", 'wb').write(b''.join(c.public_bytes(serialization.Encoding.PEM) for c in cs))
root = rsa.generate_private_key(65537, 2048); rc = cert('Nyx Root', root, 'Nyx Root', root, True)
inter = ec.generate_private_key(ec.SECP384R1()); ic = cert('Nyx Inter', inter, 'Nyx Root', root, True, h=hashes.SHA384(), pathlen=0)
wr('root.pem', rc)
other = rsa.generate_private_key(65537, 2048); oc = cert('Other Root', other, 'Other Root', other, True); wr('other.pem', oc)
kinds = {'rsa': rsa.generate_private_key(65537, 2048), 'p256': ec.generate_private_key(ec.SECP256R1()),
         'p384': ec.generate_private_key(ec.SECP384R1()), 'ed': ed25519.Ed25519PrivateKey.generate()}
for k, key in kinds.items():
    open(f"{out}/{k}.key", 'wb').write(pem(key))
    wr(f"{k}.pem", cert('localhost', key, 'Nyx Inter', inter, False, ['localhost', '*.nyx.test']), ic)
key = kinds['p256']
wr('expired.pem', cert('localhost', key, 'Nyx Inter', inter, False, ['localhost'], nb=now - datetime.timedelta(days=60), na=now - datetime.timedelta(days=1)), ic)
wr('wrongname.pem', cert('localhost', key, 'Nyx Inter', inter, False, ['example.com']), ic)
wr('noeku.pem', cert('localhost', key, 'Nyx Inter', inter, False, ['localhost'], eku=False), ic)
wr('nointer.pem', cert('localhost', key, 'Nyx Inter', inter, False, ['localhost']))
# лист підписано не тим ключем (той самий видавець за ім'ям)
fake = ec.generate_private_key(ec.SECP384R1())
wr('badsig.pem', cert('localhost', key, 'Nyx Inter', fake, False, ['localhost']), ic)
# лист, підписаний прямо листом (не CA)
leafca = cert('Leaf', kinds['rsa'], 'Nyx Inter', inter, False, ['leaf'])
wr('leafissuer.pem', cert('localhost', key, 'Leaf', kinds['rsa'], False, ['localhost']), leafca, ic)
import re
for f in ['rsa', 'p256', 'p384', 'ed', 'expired', 'wrongname', 'noeku', 'nointer', 'badsig', 'leafissuer']:
    bl = re.findall(r'-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----\n', open(f"{out}/{f}.pem").read(), re.S)
    open(f"{out}/{f}.leaf", 'w').write(bl[0]); open(f"{out}/{f}.chain", 'w').write(''.join(bl[1:]))
