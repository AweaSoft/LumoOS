import ctypes
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory(prefix='lumo-manual-clock-') as td:
    so = Path(td) / 'clock.so'
    subprocess.run(['cc', '-std=c11', '-O2', '-shared', '-fPIC', '-Wall', '-Wextra', '-Werror', str(root / 'gui/clock_display.c'), '-o', str(so)], check=True)
    lib = ctypes.CDLL(str(so))
    lib.display_clock_seconds.argtypes = [ctypes.c_uint32, ctypes.c_uint32]
    lib.display_clock_seconds.restype = ctypes.c_uint32
    lib.display_clock_adjust.argtypes = [ctypes.c_uint32, ctypes.c_int32]
    lib.display_clock_adjust.restype = ctypes.c_uint32
    lib.display_clock_format.argtypes = [ctypes.c_uint32, ctypes.c_char_p]
    for minute in range(1440):
        off = minute * 60
        for change in (-1440, -60, -1, 0, 1, 60, 1440):
            assert lib.display_clock_adjust(off, change) == (off + change * 60) % 86400
        assert lib.display_clock_adjust(off, -1441) == off
        assert lib.display_clock_adjust(off, 1441) == off
    assert lib.display_clock_adjust(0, -1) == 86340
    assert lib.display_clock_adjust(86340, 1) == 0
    assert lib.display_clock_seconds(23 * 3600 + 59 * 60, 60) == 0
    assert lib.display_clock_seconds(0xffffffff, 0xffffffff) == ((0xffffffff % 86400) * 2) % 86400
    text = ctypes.create_string_buffer(6)
    lib.display_clock_format(23 * 3600 + 59 * 60, text)
    assert text.value == b'23:59'
    print('PASS manual clock adjustments, full-day wrap and bounded inputs')
