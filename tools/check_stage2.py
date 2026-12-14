import ctypes
import hashlib
import hmac
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parent.parent
B = ctypes.c_ubyte
P = ctypes.POINTER(B)

def array(data):
    return (B * len(data)).from_buffer_copy(data)

def prf_ref(key, label, seed, length):
    joined = label + seed
    a = hmac.new(key, joined, hashlib.sha256).digest()
    out = b''
    while len(out) < length:
        out += hmac.new(key, a + joined, hashlib.sha256).digest()
        a = hmac.new(key, a, hashlib.sha256).digest()
    return out[:length]

with tempfile.TemporaryDirectory(prefix='lumo-stage2-test-') as td:
    td = Path(td)
    libpath = td / 'test.so'
    subprocess.run(['cc', '-std=c11', '-O2', '-fPIC', '-shared', '-Wall', '-Wextra', '-Werror', '-o', str(libpath), str(root / 'net/x25519.c'), str(root / 'net/prf.c'), str(root / 'net/sha256.c'), str(root / 'tools/stage2_rng_stub.c')], check=True)
    lib = ctypes.CDLL(str(libpath))
    lib.x25519_public.argtypes = [P, P]
    lib.x25519_shared.argtypes = [P, P, P]
    lib.x25519_keypair.argtypes = [P, P]
    lib.tls12_prf_sha256.argtypes = [P, ctypes.c_uint32, P, ctypes.c_uint32, P, ctypes.c_uint32, P, ctypes.c_uint32]
    alice = bytes.fromhex('77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a')
    bob = bytes.fromhex('5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb')
    ap = bytes.fromhex('8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a')
    bp = bytes.fromhex('de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f')
    shared = bytes.fromhex('4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742')
    out = (B * 32)()
    assert lib.x25519_public(out, array(alice)) == 0 and bytes(out) == ap
    assert lib.x25519_public(out, array(bob)) == 0 and bytes(out) == bp
    assert lib.x25519_shared(out, array(alice), array(bp)) == 0 and bytes(out) == shared
    assert lib.x25519_shared(out, array(bob), array(ap)) == 0 and bytes(out) == shared
    assert lib.x25519_shared(out, array(alice), array(bytes(32))) == -1 and bytes(out) == bytes(32)
    print('PASS RFC 7748 X25519 and zero shared secret')
    for i in range(20):
        key, peer_secret = os.urandom(32), os.urandom(32)
        (td / 'key.der').write_bytes(bytes.fromhex('302e020100300506032b656e04220420') + key)
        (td / 'peerkey.der').write_bytes(bytes.fromhex('302e020100300506032b656e04220420') + peer_secret)
        peer_der = subprocess.check_output(['openssl', 'pkey', '-inform', 'DER', '-in', str(td / 'peerkey.der'), '-pubout', '-outform', 'DER'], stderr=subprocess.DEVNULL)
        peer = peer_der[-32:]
        (td / 'peer.der').write_bytes(peer_der)
        expected = subprocess.check_output(['openssl', 'pkeyutl', '-derive', '-inkey', str(td / 'key.der'), '-keyform', 'DER', '-peerkey', str(td / 'peer.der'), '-peerform', 'DER'], stderr=subprocess.DEVNULL)
        assert lib.x25519_shared(out, array(key), array(peer)) == 0 and bytes(out) == expected
    print('PASS 20 X25519 comparisons with OpenSSL')
    for klen in (0, 1, 32, 64, 65, 128):
        for n in (0, 1, 12, 32, 33, 100, 4096):
            key, label, seed = os.urandom(klen), b'master secret', os.urandom(64)
            output = (B * max(n, 1))()
            assert lib.tls12_prf_sha256(array(key), klen, array(label), len(label), array(seed), len(seed), output, n) == 0
            assert bytes(output)[:n] == prf_ref(key, label, seed, n)
    assert lib.tls12_prf_sha256(None, 1, None, 0, None, 0, out, 32) == -1
    assert lib.tls12_prf_sha256(None, 0, None, 0, None, 0, None, 0) == 0
    assert lib.tls12_prf_sha256(None, 0, None, 0, None, 0, out, 4097) == -1
    print('PASS TLS 1.2 PRF-SHA256 against Python HMAC')
    flag = ctypes.c_int.in_dll(lib, 'stage2_random_error')
    secret = (B * 32)()
    flag.value = 0
    assert lib.x25519_keypair(out, secret) == 0
    assert bytes(secret) == bytes(range(1, 33))
    assert lib.x25519_public(array(bytearray(32)), secret) == 0
    flag.value = 1
    for i in range(32): out[i] = secret[i] = 0xA5
    assert lib.x25519_keypair(out, secret) == -1
    assert bytes(out) == bytes(secret) == bytes(32)
    print('PASS keypair RNG failure and buffer clearing')
