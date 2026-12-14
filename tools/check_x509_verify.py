import ctypes
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parent.parent
fixtures = root / 'tools/fixtures/x509'
bear = root / 'third_party/bearssl'
sources = [bear / line for line in (bear / 'files.list').read_text().splitlines() if line]
U8 = ctypes.c_uint8
P8 = ctypes.POINTER(U8)

class UTC(ctypes.Structure):
    _fields_ = [('year', ctypes.c_uint16)] + [(name, U8) for name in ('month', 'day', 'hour', 'minute', 'second')]

class Certificate(ctypes.Structure):
    _fields_ = [('der', P8), ('length', ctypes.c_uint32)]

class PublicKey(ctypes.Structure):
    _fields_ = [('type', ctypes.c_uint32), ('curve', ctypes.c_uint32), ('first_length', ctypes.c_uint32), ('second_length', ctypes.c_uint32), ('first', U8 * 512), ('second', U8 * 16)]

class Rsa(ctypes.Structure):
    _fields_ = [('n', P8), ('nlen', ctypes.c_size_t), ('e', P8), ('elen', ctypes.c_size_t)]

class Ec(ctypes.Structure):
    _fields_ = [('curve', ctypes.c_int), ('q', P8), ('qlen', ctypes.c_size_t)]

class KeyUnion(ctypes.Union):
    _fields_ = [('rsa', Rsa), ('ec', Ec)]

class BearKey(ctypes.Structure):
    _fields_ = [('key_type', U8), ('key', KeyUnion)]

class Name(ctypes.Structure):
    _fields_ = [('data', P8), ('length', ctypes.c_size_t)]

class Anchor(ctypes.Structure):
    _fields_ = [('dn', Name), ('flags', ctypes.c_uint), ('key', BearKey)]

def item(data, start=0):
    tag = data[start]
    pos = start + 1
    length = data[pos]
    pos += 1
    if length & 128:
        size = length & 127
        length = int.from_bytes(data[pos:pos + size], 'big')
        pos += size
    end = pos + length
    assert end <= len(data)
    return tag, data[pos:end], end, data[start:end]

def anchor_parts(cert):
    tag, outer, end, raw = item(cert)
    assert tag == 0x30 and end == len(cert)
    tag, tbs, end, raw = item(outer)
    assert tag == 0x30
    parts = []
    pos = 0
    while pos < len(tbs):
        tag, body, end, raw = item(tbs, pos)
        parts.append((tag, body, raw))
        pos = end
    if parts[0][0] == 0xa0:
        parts = parts[1:]
    assert len(parts) >= 6 and parts[4][0] == parts[5][0] == 0x30
    subject = parts[4][2]
    spki = parts[5][1]
    tag, alg, end, raw = item(spki)
    assert tag == 0x30
    tag, bits, end, raw = item(spki, end)
    assert tag == 0x03 and bits[0] == 0 and end == len(spki)
    tag, rsa, end, raw = item(bits[1:])
    assert tag == 0x30 and end == len(bits) - 1
    tag, modulus, end, raw = item(rsa)
    assert tag == 0x02
    tag, exponent, end, raw = item(rsa, end)
    assert tag == 0x02 and end == len(rsa)
    return subject, modulus.lstrip(b'\0'), exponent.lstrip(b'\0')

def array_c(name, data):
    return 'static const unsigned char ' + name + '[] = {' + ','.join(str(x) for x in data) + '};\n'

def build_lib(directory, test_anchor):
    output = Path(directory) / ('test.so' if test_anchor else 'production.so')
    extra = []
    flags = []
    if test_anchor:
        subject, modulus, exponent = anchor_parts((fixtures / 'test-root.der').read_bytes())
        body = '#include "bearssl.h"\n' + array_c('dn', subject) + array_c('modulus', modulus) + array_c('exponent', exponent)
        body += 'const br_x509_trust_anchor lumo_x509_anchors[1] = {{{(unsigned char *)dn,sizeof dn},BR_X509_TA_CA,{BR_KEYTYPE_RSA,{.rsa={(unsigned char *)modulus,sizeof modulus,(unsigned char *)exponent,sizeof exponent}}}}};\nconst uint32_t lumo_x509_anchor_count = 1;\n'
        anchor = Path(directory) / 'test_anchor.c'
        anchor.write_text(body)
        extra = [str(anchor)]
        flags = ['-DLUMO_X509_TEST_ANCHOR']
    cmd = ['cc', '-shared', '-fPIC', '-std=c99', '-Os', '-ffreestanding', '-fno-builtin', '-DBR_USE_UNIX_TIME=0', '-DBR_USE_WIN32_TIME=0', '-DBR_USE_URANDOM=0', '-DBR_USE_GETENTROPY=0', '-I' + str(bear / 'inc'), '-I' + str(bear / 'src')]
    cmd += flags + [str(root / x) for x in ('net/x509_verify.c', 'net/x509_policy.c', 'net/x509_anchor.c', 'net/sha256.c', 'drivers/rtc_calendar.c')]
    cmd += extra + [str(x) for x in sources] + ['-o', str(output)]
    subprocess.run(cmd, check=True)
    lib = ctypes.CDLL(str(output))
    lib.x509_verify_server.argtypes = [ctypes.c_char_p, ctypes.POINTER(Certificate), ctypes.c_uint32, ctypes.POINTER(UTC), ctypes.c_uint32, ctypes.POINTER(PublicKey), ctypes.POINTER(ctypes.c_int32)]
    lib.x509_verify_server.restype = ctypes.c_int32
    return lib

def verify(lib, hostname, cert_bytes, utc, confirmed=1):
    buffers = [(U8 * len(data)).from_buffer_copy(data) for data in cert_bytes]
    chain = (Certificate * len(buffers))(*(Certificate(ctypes.cast(data, P8), len(data)) for data in buffers))
    key = PublicKey()
    ctypes.memset(ctypes.byref(key), 0xa5, ctypes.sizeof(key))
    detail = ctypes.c_int32(-999)
    result = lib.x509_verify_server(hostname, chain, len(chain), ctypes.byref(utc), confirmed, ctypes.byref(key), ctypes.byref(detail))
    if result:
        assert bytes(key) == bytes(ctypes.sizeof(key)), ('output not cleared', result)
    return result, detail.value, key

with tempfile.TemporaryDirectory(prefix='lumo-x509-verify-') as td:
    production = build_lib(td, False)
    test = build_lib(td, True)
    root_length = 1391
    root_der = (root / 'net/isrg_root_x1.c').read_text()
    import re
    root_der = bytes(int(x, 16) for x in re.findall(r'0x([0-9a-fA-F]{2})', root_der))
    assert len(root_der) == root_length
    subject, modulus, exponent = anchor_parts(root_der)
    anchor = Anchor.in_dll(production, 'lumo_x509_anchors')
    assert anchor.flags == 1 and anchor.key.key_type == 1
    assert ctypes.string_at(anchor.dn.data, anchor.dn.length) == subject
    assert ctypes.string_at(anchor.key.key.rsa.n, anchor.key.key.rsa.nlen) == modulus
    assert ctypes.string_at(anchor.key.key.rsa.e, anchor.key.key.rsa.elen) == exponent
    print('PASS compiled ISRG anchor matches embedded DER subject and RSA key')
    import hashlib
    assert ctypes.c_uint32.in_dll(production, 'lumo_x509_anchor_count').value == 5
    anchors = (Anchor * 5).in_dll(production, 'lumo_x509_anchors')
    roots = [
        ('digicert-global-root-g2.pem', 'cb3ccbb76031e5e0138f8dd39a23f9de47ffc35e43c1144cea27d46a5ab1cb5f'),
        ('gts-root-r1.pem', 'd947432abde7b7fa90fc2e6b59101b1280e0e1c7e4e40fa3c6887fff57a7f4cf'),
        ('usertrust-rsa.pem', 'e793c9b02fd8aa13e21c31228accb08119643b749c898964b1746d46c3d4cbd2'),
        ('globalsign-root-ca.pem', 'ebd41040e4bb3ec742c9e381d31ef2a41a48b6685c96e7cef3c1df6cd4331c99'),
    ]
    for index, (name, fingerprint) in enumerate(roots, 1):
        path = root / 'tools/fixtures/roots' / name
        der = subprocess.check_output(['openssl', 'x509', '-in', str(path), '-outform', 'DER'])
        assert hashlib.sha256(der).hexdigest() == fingerprint
        assert subprocess.run(['openssl', 'verify', '-check_ss_sig', '-attime', '1797091200', '-no-CApath', '-no-CAstore', '-CAfile', str(path), str(path)], capture_output=True).returncode == 0
        dn, n, e = anchor_parts(der)
        a = anchors[index]
        assert a.flags == 1 and a.key.key_type == 1
        assert ctypes.string_at(a.dn.data, a.dn.length) == dn
        assert ctypes.string_at(a.key.key.rsa.n, a.key.key.rsa.nlen) == n
        assert ctypes.string_at(a.key.key.rsa.e, a.key.key.rsa.elen) == e
    print('PASS all 5 compiled roots match pinned DER fingerprints and RSA keys')
    netlify = [subprocess.check_output(['openssl','x509','-in',str(fixtures / name),'-outform','DER']) for name in ('netlify-leaf.pem','netlify-intermediate.pem')]
    assert verify(production, b'aweasoft-server.netlify.app', netlify, UTC(2026, 12, 12, 12, 0, 0))[0] == 0
    assert verify(production, b'wrong.example', netlify, UTC(2026, 12, 12, 12, 0, 0))[0] != 0
    assert verify(production, b'aweasoft-server.netlify.app', netlify[:1], UTC(2026, 12, 12, 12, 0, 0))[0] != 0
    print('PASS Netlify DigiCert chain, wrong hostname and incomplete chain')
    chain = [(fixtures / ('isrg-chain-%d.der' % i)).read_bytes() for i in range(4)]
    when = UTC(2026, 12, 12, 12, 0, 0)
    result, detail, key = verify(production, b'letsencrypt.org', chain, when)
    assert result == 0 and detail == 0 and key.type == 2 and key.curve == 23 and key.first_length == 65, (result, detail, key.type, key.curve, key.first_length)
    print('PASS real Let\'s Encrypt chain to built-in ISRG Root X1 with ECDSA leaf')
    assert verify(production, b'wrong.letsencrypt.org', chain, when)[0:2] == (-5, 56)
    assert verify(production, b'letsencrypt.org', chain, when, 0)[0] == -2
    assert verify(production, b'letsencrypt.org', chain, UTC(2026, 2, 30, 12, 0, 0))[0] == -3
    assert verify(production, b'letsencrypt.org', chain, UTC(2035, 6, 5, 0, 0, 0))[0] == -3
    assert verify(production, b'letsencrypt.org', chain, UTC(2026, 12, 7, 18, 53, 15))[0:2] == (-5, 54)
    assert verify(production, b'letsencrypt.org', chain, UTC(2027, 3, 7, 18, 53, 16))[0:2] == (-5, 54)
    assert verify(production, b'letsencrypt.org', chain, UTC(2026, 12, 7, 18, 53, 16))[0] == 0
    assert verify(production, b'letsencrypt.org', chain, UTC(2027, 3, 7, 18, 53, 15))[0] == 0
    assert verify(production, b'letsencrypt.org', chain[:3], when)[0] == -5
    for pos in (0, 1, 2, 3):
        bad = chain.copy()
        bad[pos] = bad[pos][:-1] + bytes([bad[pos][-1] ^ 1])
        assert verify(production, b'letsencrypt.org', bad, when)[0] == -5
    assert verify(production, b'127.0.0.1', chain, when)[0] == -1
    assert verify(production, b'', chain, when)[0] == -1
    print('PASS wrong host, missing chain, signatures, validity boundaries and unconfirmed time')
    def cert(name):
        return (fixtures / ('test-' + name + '.der')).read_bytes()
    now = UTC(2026, 12, 13, 12, 0, 0)
    result, detail, key = verify(test, b'test.invalid', [cert('good')], now)
    assert result == 0 and key.type == 1 and key.first_length == 256 and key.second_length == 3, (result, detail)
    assert bytes(key.second[:3]) == b'\x01\x00\x01'
    assert verify(production, b'test.invalid', [cert('good')], now)[0] == -5
    assert verify(test, b'test.invalid', [cert('client')], now)[0:2] == (-4, -4)
    assert verify(test, b'test.invalid', [cert('nosan')], now)[0:2] == (-4, -5)
    assert verify(test, b'test.invalid', [cert('unknown')], now)[0:2] == (-4, -2)
    assert verify(test, b'test.invalid', [cert('staple')], now)[0:2] == (-4, -2)
    assert verify(test, b'test.invalid', [cert('noncaleaf'), cert('nonca')], now)[0] == -5
    assert verify(test, b'test.invalid', [cert('good')] * 9, now)[0] == -1
    assert verify(test, b'test.invalid', [b'x' * 16385], now)[0] == -1
    assert verify(test, b'test.invalid', [cert('good')], UTC(2026, 12, 12, 13, 47, 31))[0:2] == (-5, 54)
    assert verify(test, b'test.invalid', [cert('constrained'), cert('inter')], now)[0:2] == (-4, -3)
    assert verify(test, b'test.invalid', [cert('keyx')], now)[0:2] == (-4, -4)
    assert verify(test, b'test.invalid', [cert('nonrep')], now)[0:2] == (-4, -4)
    assert verify(test, b'test.invalid', [cert('weak')], now)[0:2] == (-5, 60)
    assert verify(test, b'test.invalid', [cert('sha1')], now)[0] == -5
    assert verify(test, b'test.invalid', [cert('good')], UTC(2026, 12, 16, 0, 0, 0))[0:2] == (-5, 54)
    assert verify(test, b'test.invalid', [cert('good')[:-1]], now)[0] == -4
    print('PASS test-only RSA anchor: key extraction and fail-closed negative cases')
