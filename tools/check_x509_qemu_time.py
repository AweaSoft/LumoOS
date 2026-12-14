import ctypes
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parent.parent
bear = root / 'third_party/bearssl'
fixtures = root / 'tools/fixtures/x509'
U8 = ctypes.c_uint8
P8 = ctypes.POINTER(U8)

class UTC(ctypes.Structure):
    _fields_ = [('year', ctypes.c_uint16)] + [(name, U8) for name in ('month', 'day', 'hour', 'minute', 'second')]

class Certificate(ctypes.Structure):
    _fields_ = [('der', P8), ('length', ctypes.c_uint32)]

class PublicKey(ctypes.Structure):
    _fields_ = [('type', ctypes.c_uint32), ('curve', ctypes.c_uint32), ('first_length', ctypes.c_uint32), ('second_length', ctypes.c_uint32), ('first', U8 * 512), ('second', U8 * 16)]

def build_lib(directory, mode):
    output = Path(directory) / ('time-' + mode + '.so')
    cmd = ['cc', '-shared', '-fPIC', '-std=c99', '-Os', '-ffreestanding', '-fno-builtin', '-DBR_USE_UNIX_TIME=0', '-DBR_USE_WIN32_TIME=0', '-DBR_USE_URANDOM=0', '-DBR_USE_GETENTROPY=0', '-I' + str(bear / 'inc'), '-I' + str(bear / 'src')]
    if mode != 'default':
        cmd.append('-DLUMO_TRUST_QEMU_RTC=' + mode)
    cmd += [str(root / path) for path in ('net/x509_qemu_time.c', 'net/x509_verify.c', 'net/x509_policy.c', 'net/x509_anchor.c', 'net/sha256.c', 'drivers/rtc_calendar.c', 'tools/x509_rtc_stub.c')]
    cmd += [str(bear / x) for x in (bear / 'files.list').read_text().splitlines() if x]
    cmd += ['-o', str(output)]
    subprocess.run(cmd, check=True)
    lib = ctypes.CDLL(str(output))
    lib.x509_verify_server_qemu_rtc.argtypes = [ctypes.c_char_p, ctypes.POINTER(Certificate), ctypes.c_uint32, ctypes.POINTER(PublicKey), ctypes.POINTER(ctypes.c_int32)]
    lib.x509_verify_server_qemu_rtc.restype = ctypes.c_int32
    return lib

def verify(lib, hostname=b'letsencrypt.org'):
    key = PublicKey()
    ctypes.memset(ctypes.byref(key), 0xa5, ctypes.sizeof(key))
    detail = ctypes.c_int32(-999)
    result = lib.x509_verify_server_qemu_rtc(hostname, chain, 4, ctypes.byref(key), ctypes.byref(detail))
    if result:
        assert bytes(key) == bytes(ctypes.sizeof(key)), ('output not wiped', result)
    return result, detail.value, key

buffers = [(U8 * len(data)).from_buffer_copy(data) for data in [(fixtures / ('isrg-chain-%d.der' % i)).read_bytes() for i in range(4)]]
chain = (Certificate * 4)(*(Certificate(ctypes.cast(data, P8), len(data)) for data in buffers))

with tempfile.TemporaryDirectory(prefix='lumo-x509-time-') as directory:
    for mode in ('default', '0'):
        lib = build_lib(directory, mode)
        calls = ctypes.c_uint32.in_dll(lib, 'test_rtc_calls')
        assert verify(lib)[0:2] == (-2, 0)
        assert calls.value == 0
        assert lib.x509_verify_server_qemu_rtc(b'letsencrypt.org', chain, 4, None, None) == -1
        print('PASS disabled policy ' + mode + ': fail closed without reading RTC')
    lib = build_lib(directory, '1')
    utc = UTC.in_dll(lib, 'test_rtc_value')
    calls = ctypes.c_uint32.in_dll(lib, 'test_rtc_calls')
    status = ctypes.c_int32.in_dll(lib, 'test_rtc_status')
    result, detail, key = verify(lib)
    assert (result, detail, key.type, key.curve) == (0, 0, 2, 23)
    assert calls.value == 1
    assert verify(lib, b'wrong.letsencrypt.org')[0:2] == (-5, 56)
    utc.year, utc.month, utc.day = 2026, 12, 7
    utc.hour, utc.minute, utc.second = 18, 53, 15
    assert verify(lib)[0:2] == (-5, 54)
    utc.year, utc.month, utc.day = 2027, 3, 7
    utc.hour, utc.minute, utc.second = 18, 53, 16
    assert verify(lib)[0:2] == (-5, 54)
    utc.year, utc.month, utc.day = 2026, 2, 30
    assert verify(lib)[0:2] == (-3, 0)
    status.value = -1
    assert verify(lib)[0:2] == (-8, 0)
    before = calls.value
    assert lib.x509_verify_server_qemu_rtc(b'letsencrypt.org', chain, 4, None, None) == -1
    assert calls.value == before
    print('PASS trusted policy: real chain, wrong hostname, expiry, invalid clock and RTC read failure')
