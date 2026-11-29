# Додаткова PKI для tls_evil.sh: проміжний CA з некритичним nameConstraints.
import datetime
from cryptography import x509
from cryptography.x509.oid import NameOID
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
now = datetime.datetime.now(datetime.timezone.utc)
nm = lambda cn: x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, cn)])
def base(subj, key, iss):
    return (x509.CertificateBuilder().subject_name(nm(subj)).issuer_name(nm(iss)).public_key(key.public_key())
        .serial_number(x509.random_serial_number()).not_valid_before(now - datetime.timedelta(days=1))
        .not_valid_after(now + datetime.timedelta(days=30)))
rk = ec.generate_private_key(ec.SECP256R1()); ik = ec.generate_private_key(ec.SECP256R1()); lk = ec.generate_private_key(ec.SECP256R1())
rc = base('NC Root', rk, 'NC Root').add_extension(x509.BasicConstraints(True, None), True).sign(rk, hashes.SHA256())
ic = (base('NC Inter', ik, 'NC Root').add_extension(x509.BasicConstraints(True, 0), True)
      .add_extension(x509.NameConstraints([x509.DNSName('example.org')], None), False).sign(rk, hashes.SHA256()))
lc = (base('leaf', lk, 'NC Inter').add_extension(x509.BasicConstraints(False, None), True)
      .add_extension(x509.SubjectAlternativeName([x509.DNSName('localhost')]), False).sign(ik, hashes.SHA256()))
P = lambda c: c.public_bytes(serialization.Encoding.PEM)
open('ncroot.pem','wb').write(P(rc)); open('nc.leaf','wb').write(P(lc)); open('nc.chain','wb').write(P(ic))
open('nc.key','wb').write(lk.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))
