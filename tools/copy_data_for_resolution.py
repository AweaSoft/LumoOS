import os
from pathlib import Path
import shutil
import sys

if len(sys.argv) != 3:
    raise SystemExit('Usage: python3 tools/copy_data_for_resolution.py OLD-DATA.img NEW-COPY.img')
source = Path(sys.argv[1])
target = Path(sys.argv[2])
if source.resolve() == target.resolve():
    raise SystemExit('Refusing to overwrite the source image')
if source.stat().st_size != 4105 * 512:
    raise SystemExit('Source must be exactly a legacy 4105-sector data image')
with source.open('rb') as old:
    if old.read(16) != b'LUMODATA\x01\x00\x00\x00\x09\x10\x00\x00':
        raise SystemExit('Not a recognized LumoOS data image')
    old.seek(0)
    try:
        with target.open('xb') as new:
            try:
                shutil.copyfileobj(old, new)
                new.write(bytes(512))
                new.flush()
                os.fsync(new.fileno())
            except BaseException:
                new.close()
                target.unlink()
                raise
    except FileExistsError:
        raise SystemExit('Destination already exists; refusing to overwrite')
print('Created a separate 4106-sector copy. Source image was not changed.')
