# Додаткова PKI для tls_evil.sh: корінь і листи для IP (iPAddress SAN, IP у dNSName, шаблон *.0.0.1).
import datetime, ipaddress
from cryptography import x509
from cryptography.x509.oid import NameOID, ExtendedKeyUsageOID
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
now = datetime.datetime.now(datetime.timezone.utc)
nm = lambda cn: x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, cn)])
rk = ec.generate_private_key(ec.SECP256R1())
def mk(subj, key, iss, ikey, ca, sans=None):
    b = (x509.CertificateBuilder().subject_name(nm(subj)).issuer_name(nm(iss)).public_key(key.public_key())
         .serial_number(x509.random_serial_number()).not_valid_before(now - datetime.timedelta(days=1))
         .not_valid_after(now + datetime.timedelta(days=30)).add_extension(x509.BasicConstraints(ca, None), True))
    if sans: b = b.add_extension(x509.SubjectAlternativeName(sans), False)
    return b.sign(ikey, hashes.SHA256())
rc = mk('Audit Root', rk, 'Audit Root', rk, True)
open('aroot.pem', 'wb').write(rc.public_bytes(serialization.Encoding.PEM))
lk = ec.generate_private_key(ec.SECP256R1())
kp = lk.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption())
for name, sans in [('ipwild', [x509.DNSName('*.0.0.1')]), ('ipdns', [x509.DNSName('127.0.0.1')]),
                   ('ipsan', [x509.IPAddress(ipaddress.ip_address('127.0.0.1'))])]:
    open(name + '.leaf', 'wb').write(mk('x', lk, 'Audit Root', rk, False, sans).public_bytes(serialization.Encoding.PEM))
    open(name + '.key', 'wb').write(kp)
