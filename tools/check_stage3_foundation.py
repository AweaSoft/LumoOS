import ctypes
import datetime
import hashlib
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parent.parent

class Snapshot(ctypes.Structure):
    _fields_ = [(field, ctypes.c_uint8) for field in ('second', 'minute', 'hour', 'day', 'month', 'year', 'status_b', 'status_d')]

class Utc(ctypes.Structure):
    _fields_ = [('year', ctypes.c_uint16)] + [(field, ctypes.c_uint8) for field in ('month', 'day', 'hour', 'minute', 'second')]

with tempfile.TemporaryDirectory(prefix='lumo-stage3-check-') as td:
    libpath = Path(td) / 'test.so'
    subprocess.run(['cc', '-std=c11', '-O2', '-fPIC', '-shared', '-Wall', '-Wextra', '-Werror', '-o', str(libpath), str(root / 'drivers/rtc_calendar.c'), str(root / 'net/isrg_root_x1.c')], check=True)
    lib = ctypes.CDLL(str(libpath))
    lib.rtc_decode_snapshot.argtypes = [ctypes.POINTER(Snapshot), ctypes.POINTER(Utc)]
    lib.rtc_to_calendar.argtypes = [ctypes.POINTER(Utc), ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]
    out = Utc()
    snapshot = Snapshot(0x59, 0x58, 0x23, 0x29, 0x02, 0x24, 0x02, 0x80)
    assert lib.rtc_decode_snapshot(ctypes.byref(snapshot), ctypes.byref(out)) == 0
    assert (out.year, out.month, out.day, out.hour, out.minute, out.second) == (2024, 2, 29, 23, 58, 59)
    snapshot.status_b = 0x06
    snapshot.year, snapshot.month, snapshot.day, snapshot.hour, snapshot.minute, snapshot.second = 26, 12, 11, 23, 59, 58
    assert lib.rtc_decode_snapshot(ctypes.byref(snapshot), ctypes.byref(out)) == 0
    assert (out.year, out.month, out.day, out.hour, out.minute, out.second) == (2026, 12, 11, 23, 59, 58)
    snapshot = Snapshot(0, 0, 0x12, 1, 1, 0x26, 0, 0x80)
    assert lib.rtc_decode_snapshot(ctypes.byref(snapshot), ctypes.byref(out)) == 0 and out.hour == 0
    snapshot.hour = 0x92
    assert lib.rtc_decode_snapshot(ctypes.byref(snapshot), ctypes.byref(out)) == 0 and out.hour == 12
    snapshot.status_d = 0
    assert lib.rtc_decode_snapshot(ctypes.byref(snapshot), ctypes.byref(out)) == -1
    snapshot.status_d, snapshot.status_b = 0x80, 0x80
    assert lib.rtc_decode_snapshot(ctypes.byref(snapshot), ctypes.byref(out)) == -1
    snapshot.status_b, snapshot.hour, snapshot.month = 0x02, 0x10, 0x1a
    assert lib.rtc_decode_snapshot(ctypes.byref(snapshot), ctypes.byref(out)) == -1
    snapshot.month, snapshot.day, snapshot.year = 0x02, 0x29, 0x25
    assert lib.rtc_decode_snapshot(ctypes.byref(snapshot), ctypes.byref(out)) == -1
    assert lib.rtc_decode_snapshot(None, ctypes.byref(out)) == -1
    print('PASS RTC binary, BCD, 12/24-hour, leap dates and invalid states')
    days, seconds = ctypes.c_uint32(), ctypes.c_uint32()
    for year in range(2000, 2100):
        for month in range(1, 13):
            for day in (1, 15, 28):
                utc = Utc(year, month, day, 23, 59, 59)
                assert lib.rtc_to_calendar(ctypes.byref(utc), ctypes.byref(days), ctypes.byref(seconds)) == 0
                assert days.value == datetime.date(year, month, day).toordinal() + 365
                assert seconds.value == 86399
    assert lib.rtc_to_calendar(ctypes.byref(Utc(2099, 2, 29, 0, 0, 0)), ctypes.byref(days), ctypes.byref(seconds)) == -1
    assert lib.rtc_to_calendar(ctypes.byref(Utc(2100, 1, 1, 0, 0, 0)), ctypes.byref(days), ctypes.byref(seconds)) == -1
    print('PASS Gregorian day conversion against Python datetime')
    length = ctypes.c_uint32.in_dll(lib, 'isrg_root_x1_der_len').value
    cert = bytes((ctypes.c_uint8 * length).in_dll(lib, 'isrg_root_x1_der'))
    assert length == 1391
    assert hashlib.sha256(cert).hexdigest() == '96bcec06264976f37460779acf28c5a7cfe8a3c0aae11a8ffcee05c0bddf08c6'
    derpath = Path(td) / 'root.der'
    derpath.write_bytes(cert)
    result = subprocess.check_output(['openssl', 'x509', '-inform', 'DER', '-in', str(derpath), '-noout', '-subject', '-issuer', '-dates'], text=True)
    assert 'ISRG Root X1' in result
    pempath = Path(td) / 'root.pem'
    subprocess.run(['openssl', 'x509', '-inform', 'DER', '-in', str(derpath), '-out', str(pempath)], check=True)
    subprocess.run(['openssl', 'verify', '-check_ss_sig', '-attime', '1767225600', '-CAfile', str(pempath), str(pempath)], check=True, stdout=subprocess.DEVNULL)
    kernel = root / 'kernel.bin'
    if kernel.exists():
        assert kernel.read_bytes().count(cert) == 1
        print('PASS root DER is present in built kernel')
    run = (root / 'run.sh').read_text()
    assert '-rtc base=utc' in run and '-rtc base=localtime' not in run
    print('PASS QEMU configuration selects UTC')
    print('PASS embedded ISRG Root X1 DER, fingerprint and OpenSSL self-signature')
