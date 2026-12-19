#!/usr/bin/env python3
"""Exercise the real boot-sector xHCI E820 check with a mocked BIOS in Unicorn.
Requires Python package unicorn and nasm. Does not boot or modify user disks.
"""
import random, struct, subprocess, tempfile
from pathlib import Path
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_INTR
from unicorn.x86_const import *
root=Path(__file__).resolve().parent.parent
s=(root/'boot/boot.asm').read_text()
body=s[s.index('check_xhci_ram:'):s.index('\ndisk_error:')]
with tempfile.TemporaryDirectory() as td:
 p=Path(td); (p/'test.asm').write_text('bits 16\norg 0x7c00\ncall check_xhci_ram\nhlt\n'+body)
 subprocess.run(['nasm','-f','bin',str(p/'test.asm'),'-o',str(p/'test.bin')],check=True)
 blob=(p/'test.bin').read_bytes()
u=Uc(UC_ARCH_X86,UC_MODE_16); u.mem_map(0,0x20000);u.mem_write(0x7c00,blob)
ctx={}
def intr(uc,n,_):
 assert n==0x15
 i=ctx['i'];ctx['i']+=1
 flags=uc.reg_read(UC_X86_REG_EFLAGS)
 if ctx.get('fail_at')==i or i>=len(ctx['entries']):
  uc.reg_write(UC_X86_REG_EFLAGS,flags|1);return
 base,length,typ,attr,sz=ctx['entries'][i]
 data=struct.pack('<QQII',base,length,typ,attr)
 dest=(uc.reg_read(UC_X86_REG_ES)<<4)+uc.reg_read(UC_X86_REG_DI)
 uc.mem_write(dest,data[:min(sz,24)])
 uc.reg_write(UC_X86_REG_EAX,0 if ctx.get('bad_sig_at')==i else 0x534d4150)
 uc.reg_write(UC_X86_REG_ECX,sz)
 uc.reg_write(UC_X86_REG_EBX,i+1 if i+1<len(ctx['entries']) else 0)
 uc.reg_write(UC_X86_REG_EFLAGS,flags&~1)
u.hook_add(UC_HOOK_INTR,intr)
def execute(entries,**kw):
 ctx.clear();ctx.update(i=0,entries=entries,**kw)
 for reg in (UC_X86_REG_EAX,UC_X86_REG_EBX,UC_X86_REG_ECX,UC_X86_REG_EDX,UC_X86_REG_ESI,UC_X86_REG_EDI,UC_X86_REG_EBP,UC_X86_REG_DS,UC_X86_REG_ES,UC_X86_REG_SS):u.reg_write(reg,0)
 u.reg_write(UC_X86_REG_SP,0x7000);u.reg_write(UC_X86_REG_EFLAGS,2)
 u.emu_start(0x7c00,0x8000,count=500000)
 return struct.unpack('<I',u.mem_read(0x4ff0,4))[0]==0x4d384532
lo,hi=0x1800000,0x1880000
ram=lambda b,n:(b,n,1,1,24)
reserved=lambda b,n:(b,n,2,1,24)
assert execute([ram(0x100000,0x3f00000)])
assert not execute([ram(0x100000,0x3f00000),reserved(lo+100,1)])
assert not execute([reserved(lo+100,1),ram(0x100000,0x3f00000)])
assert execute([ram(0x100000,0x3f00000),reserved(hi,10),reserved(lo-10,10)])
assert not execute([ram(lo,0x40000),ram(lo+0x40000,0x40000)])
assert not execute([ram(lo,hi-lo-1)])
assert not execute([ram(lo,hi-lo)],fail_at=0)
assert not execute([ram(lo,hi-lo)],bad_sig_at=0)
assert not execute([(lo,hi-lo,1,1,19)])
assert not execute([(lo,hi-lo,1,1,21)])
assert not execute([(lo,hi-lo,1,1,25)])
assert execute([(lo,hi-lo,1,0,20)]) # legacy BIOS returns only 20 bytes
assert not execute([(lo,hi-lo,1,0,24)])
assert not execute([(lo,hi-lo,1,3,24)])
assert not execute([ram(lo,hi-lo),ram(0xfffffffffffffff0,100)])
assert execute([ram(lo,hi-lo),reserved(0x100000000,0x1000)])
assert not execute([ram(lo,hi-lo)]+[ram(0,1)]*128) # truncated map
# Model intentionally accepts only one wholly covering RAM entry.
def expected(entries):
 usable=False;conflict=False
 for base,n,typ,attr,sz in entries:
  if sz not in (20,24):return False
  if sz==20:attr=1
  if not attr&1 or n==0:continue
  if base+n>0xffffffffffffffff:return False
  if base>=1<<32:continue
  if typ==1 and attr==1:
   if base<=lo and base+n>=hi:usable=True
  elif base<hi and base+n>lo:conflict=True
 return usable and not conflict
r=random.Random(0xe820)
for _ in range(2000):
 entries=[]
 for j in range(r.randint(1,12)):
  base=r.choice([0,0x100000,lo,hi,lo-100,lo+1,0x100000000,r.randrange(0,0x2000000)])
  n=r.choice([0,1,100,0x40000,0x80000,0x4000000,r.randrange(0,0x1000000)])
  entries.append((base,n,r.choice([1,1,2,3,4]),r.choice([0,1,1,1,3]),r.choice([20,24])))
 assert execute(entries)==expected(entries),entries
print('PASS actual BIOS E820 machine code: coverage, overlaps, errors, truncation and 2000 generated maps')
