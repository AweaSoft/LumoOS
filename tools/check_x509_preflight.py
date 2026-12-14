import ctypes
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parent.parent

def run(args, cwd, check=True):
    return subprocess.run(args, cwd=cwd, check=check, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

def der_item(data, offset=0):
    start = offset
    tag = data[offset]
    offset += 1
    size = data[offset]
    offset += 1
    if size & 128:
        count = size & 127
        size = int.from_bytes(data[offset:offset + count], 'big')
        offset += count
    end = offset + size
    return tag, data[offset:end], end, data[start:end]

def wrap(tag, content):
    size = len(content)
    if size < 128:
        length = bytes([size])
    else:
        encoded = size.to_bytes((size.bit_length() + 7) // 8, 'big')
        length = bytes([128 | len(encoded)]) + encoded
    return bytes([tag]) + length + content

def duplicate_extension(cert):
    tag, outer, end, raw = der_item(cert)
    assert tag == 0x30 and end == len(cert)
    tag, tbs, end, raw = der_item(outer)
    assert tag == 0x30
    rest = outer[end:]
    offset = 0
    new_tbs = b''
    found = False
    while offset < len(tbs):
        tag, content, end, raw = der_item(tbs, offset)
        if tag == 0xa3:
            seqtag, extensions, ext_end, ext_raw = der_item(content)
            assert seqtag == 0x30 and ext_end == len(content)
            ext_tag, ext_content, ext_end, first = der_item(extensions)
            assert ext_tag == 0x30
            raw = wrap(0xa3, wrap(0x30, extensions + first))
            found = True
        new_tbs += raw
        offset = end
    assert found
    return wrap(0x30, wrap(0x30, new_tbs) + rest)


def issue(directory, name, extensions):
    path = Path(directory)
    (path / (name + '.ext')).write_text(extensions)
    run(['openssl', 'x509', '-req', '-in', 'leaf.csr', '-CA', 'ca.pem', '-CAkey', 'ca.key', '-CAcreateserial', '-out', name + '.pem', '-days', '2', '-sha256', '-extfile', name + '.ext'], directory)
    run(['openssl', 'x509', '-in', name + '.pem', '-outform', 'DER', '-out', name + '.der'], directory)
    return (path / (name + '.der')).read_bytes()

with tempfile.TemporaryDirectory(prefix='lumo-x509-preflight-') as td:
    so = Path(td) / 'policy.so'
    subprocess.run(['cc', '-std=c11', '-O2', '-fPIC', '-shared', '-Wall', '-Wextra', '-Werror', str(root / 'net/x509_policy.c'), str(root / 'net/isrg_root_x1.c'), '-o', str(so)], check=True)
    lib = ctypes.CDLL(str(so))
    P = ctypes.POINTER(ctypes.c_uint8)
    lib.x509_policy_preflight.argtypes = [P, ctypes.c_uint32, ctypes.c_uint8]
    lib.x509_policy_preflight.restype = ctypes.c_int32
    def check(data, leaf):
        buf = (ctypes.c_uint8 * max(len(data), 1)).from_buffer_copy(data or b'\0')
        return lib.x509_policy_preflight(buf, len(data), leaf)
    run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-keyout', 'ca.key', '-out', 'ca.pem', '-sha256', '-days', '10', '-subj', '/CN=Lumo test CA', '-addext', 'basicConstraints=critical,CA:TRUE', '-addext', 'keyUsage=critical,keyCertSign,cRLSign'], td)
    run(['openssl', 'req', '-newkey', 'rsa:2048', '-nodes', '-keyout', 'leaf.key', '-out', 'leaf.csr', '-subj', '/CN=test.invalid'], td)
    base = 'basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\nsubjectAltName=DNS:test.invalid\n'
    good = issue(td, 'good', base + 'extendedKeyUsage=serverAuth\n')
    no_eku = issue(td, 'no-eku', base)
    both = issue(td, 'both', base + 'extendedKeyUsage=clientAuth,serverAuth\n')
    client = issue(td, 'client', base + 'extendedKeyUsage=clientAuth\n')
    no_san = issue(td, 'no-san', 'basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\nextendedKeyUsage=serverAuth\n')
    unknown = issue(td, 'unknown', base + '1.2.3.4=DER:05:00\n')
    staple = issue(td, 'staple', base + '1.3.6.1.5.5.7.1.24=DER:30:03:02:01:05\n')
    ca_constraints = issue(td, 'constraints', 'basicConstraints=critical,CA:TRUE\nkeyUsage=critical,keyCertSign,cRLSign\nnameConstraints=permitted;DNS:.allowed.invalid\n')
    critical_constraints = issue(td, 'critical-constraints', 'basicConstraints=critical,CA:TRUE\nkeyUsage=critical,keyCertSign,cRLSign\nnameConstraints=critical,permitted;DNS:.allowed.invalid\n')
    assert run(['openssl', 'verify', '-CAfile', 'ca.pem', '-purpose', 'sslserver', '-verify_hostname', 'test.invalid', 'good.pem'], td, False).returncode == 0
    assert run(['openssl', 'verify', '-CAfile', 'ca.pem', '-purpose', 'sslserver', '-verify_hostname', 'test.invalid', 'client.pem'], td, False).returncode != 0
    assert check(good, 1) == 0
    assert check(no_eku, 1) == 0
    assert check(both, 1) == 0
    assert check(client, 1) == -4
    assert check(no_san, 1) == -5
    assert check(unknown, 1) == -2
    assert check(staple, 1) == -2
    assert check(ca_constraints, 0) == -3
    assert check(critical_constraints, 0) == -3
    assert check(duplicate_extension(good), 1) == -1
    root_length = ctypes.c_uint32.in_dll(lib, 'isrg_root_x1_der_len').value
    root_der = bytes((ctypes.c_uint8 * root_length).in_dll(lib, 'isrg_root_x1_der'))
    assert check(root_der, 0) == 0
    assert check(root_der, 1) == -4
    print('PASS preflight: serverAuth, clientAuth, SAN, duplicates, unknown and name constraints')
    assert all(check(good[:i], 1) != 0 for i in range(len(good)))
    assert check(good + b'\x00', 1) != 0
    assert check(b'', 1) == -1
    assert check(good, 2) == -1
    for i in range(512):
        sample = os.urandom(i % 128 + 1)
        assert check(sample, i % 2) in (-1, -2, -3, -4, -5)
    print('PASS preflight: truncation, trailing bytes and random malformed inputs')
    altered = good[:-1] + bytes([good[-1] ^ 1])
    assert check(altered, 1) == 0
    (Path(td) / 'bad-signature.der').write_bytes(altered)
    run(['openssl', 'x509', '-inform', 'DER', '-in', 'bad-signature.der', '-out', 'bad-signature.pem'], td)
    assert run(['openssl', 'verify', '-CAfile', 'ca.pem', '-purpose', 'sslserver', '-verify_hostname', 'test.invalid', 'bad-signature.pem'], td, False).returncode != 0
    print('PASS warning: preflight alone does not validate signatures or trust')
