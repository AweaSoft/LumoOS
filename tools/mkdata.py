import sys

if len(sys.argv) != 2:
    raise SystemExit('Usage: python3 tools/mkdata.py image')

with open(sys.argv[1], 'xb') as image:
    image.write(b'LUMODATA' + (1).to_bytes(4, 'little') + (4105).to_bytes(4, 'little'))
    image.truncate(4106 * 512)
