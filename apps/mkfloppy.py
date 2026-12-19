import struct
import sys

SECTOR_SIZE = 512
SECTOR_COUNT = 2880
FAT_SECTORS = 9
ROOT_SECTOR = 19
DATA_SECTOR = 33


def set_fat_entry(fat, cluster, value):
    offset = cluster + cluster // 2
    current = fat[offset] | (fat[offset + 1] << 8)
    if cluster & 1:
        current = (current & 0x000F) | ((value & 0x0FFF) << 4)
    else:
        current = (current & 0xF000) | (value & 0x0FFF)
    fat[offset] = current & 0xFF
    fat[offset + 1] = (current >> 8) & 0xFF


def main():
    if len(sys.argv) not in (6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17):
        raise SystemExit('Usage: python3 apps/mkfloppy.py HELLO WINDOW FILEMAN LEXT [LIBO MINES LUMTAB TABPOINT CALC CLOCK NETCFG VIEWER IMGDEC NETRTL XHCILAB] image.img')
    entries = []
    files = [(sys.argv[1], b'HELLO   LXE'), (sys.argv[2], b'WINDOW  LXE'), (sys.argv[3], b'FILEMAN LXE'), (sys.argv[4], b'LEXT    LXE')]
    if len(sys.argv) >= 7:
        files.append((sys.argv[5], b'LIBO    LXE'))
    if len(sys.argv) >= 8:
        files.append((sys.argv[6], b'MINES   LXE'))
    if len(sys.argv) >= 9:
        files.append((sys.argv[7], b'LUMTAB  LXE'))
    if len(sys.argv) >= 10:
        files.append((sys.argv[8], b'TABPOINTLXE'))
    if len(sys.argv) >= 11:
        files.append((sys.argv[9], b'CALC    LXE'))
    if len(sys.argv) >= 12:
        files.append((sys.argv[10], b'CLOCK   LXE'))
    if len(sys.argv) >= 13:
        files.append((sys.argv[11], b'NETCFG  LXE'))
    if len(sys.argv) >= 14:
        files.append((sys.argv[12], b'VIEWER  LXE'))
    if len(sys.argv) >= 15:
        files.append((sys.argv[13], b'IMGDEC  MOD'))
    if len(sys.argv) >= 16:
        files.append((sys.argv[14], b'NETRTL  MOD'))
    if len(sys.argv) >= 17:
        files.append((sys.argv[15], b'XHCILAB MOD'))
    for path, name in files:
        with open(path, 'rb') as source:
            data = source.read()
        entries.append((name, data))
    total_clusters = sum((len(data) + SECTOR_SIZE - 1) // SECTOR_SIZE for _, data in entries)
    if total_clusters > SECTOR_COUNT - DATA_SECTOR:
        raise SystemExit('Error: programs do not fit on the floppy image')

    image = bytearray(SECTOR_SIZE * SECTOR_COUNT)
    image[0:3] = b'\xeb\x3c\x90'
    image[3:11] = b'LUMOOS  '
    struct.pack_into('<H', image, 11, SECTOR_SIZE)
    image[13] = 1
    struct.pack_into('<H', image, 14, 1)
    image[16] = 2
    struct.pack_into('<H', image, 17, 224)
    struct.pack_into('<H', image, 19, SECTOR_COUNT)
    image[21] = 0xF0
    struct.pack_into('<H', image, 22, FAT_SECTORS)
    struct.pack_into('<H', image, 24, 18)
    struct.pack_into('<H', image, 26, 2)
    image[38] = 0x29
    struct.pack_into('<I', image, 39, 0x4C554D4F)
    image[43:54] = b'LUMO FLOPPY'
    image[54:62] = b'FAT12   '
    image[510:512] = b'\x55\xaa'

    fat = bytearray(FAT_SECTORS * SECTOR_SIZE)
    fat[0:3] = b'\xf0\xff\xff'
    next_free = 2
    for index, (name, data) in enumerate(entries):
        count = (len(data) + SECTOR_SIZE - 1) // SECTOR_SIZE
        first = next_free if count else 0
        for i in range(count):
            cluster = next_free + i
            next_cluster = cluster + 1 if i + 1 < count else 0x0FFF
            set_fat_entry(fat, cluster, next_cluster)
        entry = ROOT_SECTOR * SECTOR_SIZE + index * 32
        image[entry:entry + 11] = name
        image[entry + 11] = 0x20
        struct.pack_into('<H', image, entry + 26, first)
        struct.pack_into('<I', image, entry + 28, len(data))
        start = (DATA_SECTOR + next_free - 2) * SECTOR_SIZE
        image[start:start + len(data)] = data
        next_free += count

    image[SECTOR_SIZE:SECTOR_SIZE + len(fat)] = fat
    image[(1 + FAT_SECTORS) * SECTOR_SIZE:(1 + FAT_SECTORS) * SECTOR_SIZE + len(fat)] = fat
    with open(sys.argv[-1], 'xb') as target:
        target.write(image)


if __name__ == '__main__':
    main()
