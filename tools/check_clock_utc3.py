import ctypes
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory(prefix='lumo-clock-test-') as td:
    libpath = Path(td) / 'clock.so'
    subprocess.run(['cc', '-std=c11', '-O2', '-shared', '-fPIC', '-Wall', '-Wextra', '-Werror', str(root / 'gui/clock_display.c'), '-o', str(libpath)], check=True)
    lib = ctypes.CDLL(str(libpath))
    lib.display_clock_seconds.argtypes = [ctypes.c_uint32, ctypes.c_uint32]
    lib.display_clock_seconds.restype = ctypes.c_uint32
    lib.display_clock_format.argtypes = [ctypes.c_uint32, ctypes.c_char_p]
    text = ctypes.create_string_buffer(6)
    for minute in range(24 * 60):
        seconds = minute * 60
        local = lib.display_clock_seconds(seconds, 10800)
        lib.display_clock_format(local, text)
        expected = '%02d:%02d' % ((minute // 60 + 3) % 24, minute % 60)
        assert text.value.decode() == expected
    print('PASS desktop clock default UTC+3 for all minutes and day rollover')
    header = (root / 'gui/clock_display.h').read_text()
    gui = (root / 'gui/gui.c').read_text()
    assert '#define DISPLAY_CLOCK_DEFAULT_OFFSET 10800U' in header
    assert 'clock_display_offset = DISPLAY_CLOCK_DEFAULT_OFFSET;' in gui
    run = (root / 'run.sh').read_text()
    assert '-rtc base=utc' in run and '-rtc base=localtime' not in run
    print('PASS hardware RTC remains configured to UTC')
