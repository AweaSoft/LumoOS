#!/usr/bin/env python3
"""Make a disposable BIOS USB-boot TEST image; never touches block devices."""
import argparse
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parent.parent
SECTOR=512
MAX_PACK_SECTORS=640
HEADER_LBA=321
PACK_LBA=322
IMAGE_SECTORS=16384
PARTITION_START=2048

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('output',help='new image file (.img); must not exist')
p.add_argument('--floppy', default=str(ROOT/'lumo-floppy-rng.img'), help='fresh FAT12 image with current apps (default: lumo-floppy-rng.img)')
a=p.parse_args()
target=Path(a.output)
if target.suffix.lower() != '.img': p.error('output must be a regular new .img filename, not a device')
boot=(ROOT/'boot.bin').read_bytes()
kernel=(ROOT/'kernel.bin').read_bytes()
floppy=Path(a.floppy).read_bytes()
if len(boot)!=512 or boot[510:]!=b'\x55\xaa':raise SystemExit('Invalid boot.bin')
if len(kernel)==0 or len(kernel)>320*SECTOR:raise SystemExit('Kernel exceeds the current 320-sector limit')
if len(floppy)!=2880*SECTOR or floppy[510:512]!=b'\x55\xaa':raise SystemExit('Invalid FAT12 floppy image')
# Refuse an old floppy: the RTL module must be present and byte-identical to
# this build, otherwise USB would silently boot without the new driver.
fat=floppy[512:512+9*512]
root=floppy[19*512:33*512]
entry=next((root[i:i+32] for i in range(0,len(root),32) if root[i:i+11]==b'NETRTL  MOD'),None)
if entry is None: raise SystemExit('Floppy is stale: NETRTL.MOD not found; generate a fresh floppy')
cluster=struct.unpack_from('<H',entry,26)[0]; size=struct.unpack_from('<I',entry,28)[0]
if size==0 or size>65536: raise SystemExit('Invalid NETRTL.MOD size')
data=bytearray(); seen=set()
while len(data)<size:
    if cluster<2 or cluster>=2849 or cluster in seen: raise SystemExit('Invalid FAT chain for NETRTL.MOD')
    seen.add(cluster); start=(33+cluster-2)*512;data.extend(floppy[start:start+512])
    pos=cluster+cluster//2; value=fat[pos]|(fat[pos+1]<<8)
    cluster=(value>>4 if cluster&1 else value)&0xfff
if bytes(data[:size])!=(ROOT/'netrtl.mod').read_bytes(): raise SystemExit('Floppy has stale NETRTL.MOD; regenerate it')
# This experimental build also requires the exact freshly-built xHCI lab.
entry=next((root[i:i+32] for i in range(0,len(root),32) if root[i:i+11]==b'XHCILAB MOD'),None)
if entry is None: raise SystemExit('Floppy lacks XHCILAB.MOD; regenerate it')
cluster=struct.unpack_from('<H',entry,26)[0]; size=struct.unpack_from('<I',entry,28)[0]
if size==0 or size>65536: raise SystemExit('Invalid XHCILAB.MOD size')
data=bytearray(); seen=set()
while len(data)<size:
    if cluster<2 or cluster>=2849 or cluster in seen: raise SystemExit('Invalid FAT chain for XHCILAB.MOD')
    seen.add(cluster); start=(33+cluster-2)*512;data.extend(floppy[start:start+512])
    pos=cluster+cluster//2; value=fat[pos]|(fat[pos+1]<<8)
    cluster=(value>>4 if cluster&1 else value)&0xfff
if bytes(data[:size])!=(ROOT/'xhcilab.mod').read_bytes(): raise SystemExit('Floppy has stale XHCILAB.MOD; regenerate it')
last=len(floppy.rstrip(b'\0'))
sectors=max(33,(last+SECTOR-1)//SECTOR)
if sectors>MAX_PACK_SECTORS:raise SystemExit('Program pack will not fit in safe conventional RAM')
image=bytearray(IMAGE_SECTORS*SECTOR)
if any(boot[440:510]): raise SystemExit('Boot loader overlaps the MBR partition table')
image[:SECTOR]=boot
# Conventional active MBR partition; the loader, kernel and pack retain their
# fixed absolute LBAs. The private partition is not a FAT filesystem.
struct.pack_into('<I',image,440,0x4f4d554c)
entry=bytearray(16)
entry[0]=0x80
entry[1:4]=bytes((0xfe,0xff,0xff))
entry[4]=0xda  # non-filesystem data, not a mountable FAT volume
entry[5:8]=bytes((0xfe,0xff,0xff))
struct.pack_into('<II',entry,8,PARTITION_START,IMAGE_SECTORS-PARTITION_START)
image[446:462]=entry
# Some firmware starts a bootable partition's VBR instead of the MBR code.
image[PARTITION_START*SECTOR:(PARTITION_START+1)*SECTOR]=boot
image[SECTOR:SECTOR+len(kernel)]=kernel
base=HEADER_LBA*SECTOR
image[base:base+8]=b'LUMOUSB1'
struct.pack_into('<H',image,base+8,sectors)
image[PACK_LBA*SECTOR:(PACK_LBA+sectors)*SECTOR]=floppy[:sectors*SECTOR]
# Opening as a new regular file forbids overwrite, symlinks, and block devices.
with target.open('xb') as out: out.write(image)
print(f'Created {target}: {len(image)} bytes, {sectors} boot-loaded FAT12 sectors')
print('BIOS boot test only; FAT12 pack in RAM; no USB write/persistence driver.')
