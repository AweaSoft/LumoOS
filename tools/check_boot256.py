from pathlib import Path
import re
import struct

root = Path(__file__).resolve().parent.parent
boot = (root / 'boot/boot.asm').read_text()
linker = (root / 'kernel/linker.ld').read_text()
run = (root / 'tools/compile-iso-components.sh').read_text()
packet = re.search(r'align\s+4,\s*db\s+0\s*disk_packet:\s*db\s+0x10\s*db\s+0\s*dw\s+(\d+)\s*dw\s+(0x[0-9a-fA-F]+)\s*dw\s+(0x[0-9a-fA-F]+)\s*dq\s+(\d+)', boot)
reads = re.search(r'reads_left\s+db\s+(\d+)', boot)
if not packet or not reads:
    raise SystemExit('FAIL: disk packet or read count missing')
sectors = int(packet.group(1))
offset = int(packet.group(2), 16)
segment = int(packet.group(3), 16)
lba = int(packet.group(4))
count = int(reads.group(1))
start = segment * 16 + offset
end = start + sectors * count * 512
checks = {
    'disk geometry': (sectors, count, start, lba, end) == (64, 5, 0x10000, 1, 0x38000),
    '64 KiB boundaries': all((start + i * sectors * 512) >> 16 == (start + (i + 1) * sectors * 512 - 1) >> 16 for i in range(count)),
    'read size reset': bool(re.search(r'mov\s+word\s+\[disk_packet\s*\+\s*2\],\s*64', boot)),
    'segment step': bool(re.search(r'add\s+word\s+\[disk_packet\s*\+\s*6\],\s*0x0*800', boot)),
    'LBA step': bool(re.search(r'add\s+dword\s+\[disk_packet\s*\+\s*8\],\s*64', boot)),
    'linker limit': bool(re.search(r'ASSERT\s*\(\s*__kernel_file_end\s*<=\s*0x38000\b', linker)),
    'DMA start': bool(re.search(r'\.dma_buffer\s+0x0*600000\b', linker)),
    'build limit': bool(re.search(r'\bgt\s+163840\b', run)),
    'USB pack LBAs': all(x in (root / 'tools/make_usb_boot.py').read_text() for x in ('HEADER_LBA=321', 'PACK_LBA=322')),
}
for name, passed in checks.items():
    print(('PASS ' if passed else 'FAIL ') + name)
if not all(checks.values()):
    raise SystemExit(1)
for name, limit in [('boot.bin', 512), ('kernel.bin', sectors * count * 512)]:
    path = root / name
    if path.exists():
        size = path.stat().st_size
        valid = size <= limit if name == 'kernel.bin' else size == limit
        print(('PASS ' if valid else 'FAIL ') + name + ': ' + str(size) + ' bytes')
        if not valid:
            raise SystemExit(1)
        if name == 'boot.bin':
            data = path.read_bytes()
            signature = b'\x10\x00' + struct.pack('<HHHQ', sectors, offset, segment, lba)
            indexes = [i for i in range(len(data)) if data.startswith(signature, i)]
            assert len(indexes) == 1 and indexes[0] % 4 == 0 and data[-2:] == b'\x55\xaa'
            print('PASS binary disk packet alignment and boot signature')
print('Kernel range: 0x%X..0x%X, end exclusive 0x%X' % (start, end - 1, end))
