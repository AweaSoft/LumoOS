#!/usr/bin/env python3
"""Check that a running xHCI host with no HID keeps ports available."""
import socket,struct,subprocess,sys,tempfile,time
from pathlib import Path
root=Path(__file__).resolve().parent.parent
p=root/'tools/check_tls12_guest_probe.py';c={'__file__':str(p)}
exec(p.read_text().split('\ndef server(')[0],c)
with tempfile.TemporaryDirectory() as td:
 port=c['free_port']();monitor=td+'/mon'
 cmd=['qemu-system-i386','-display','none','-cpu','max,+rdrand','-m','64M','-vga','std','-boot','order=c','-usb',
      '-drive','if=none,id=boot,file='+str(Path(sys.argv[1]).resolve())+',format=raw,snapshot=on',
      '-device','usb-storage,drive=boot,bootindex=1','-device','qemu-xhci,id=xhci',
      '-gdb',f'tcp:127.0.0.1:{port}','-monitor',f'unix:{monitor},server=on,wait=off']
 vm=subprocess.Popen(cmd,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
 try:
  time.sleep(24)
  if vm.poll() is not None:raise RuntimeError(vm.stderr.read().decode(errors='replace'))
  g=c['Gdb'](port,root)
  for line in subprocess.check_output(['nm','-n',str(root/'xhci_lab.elf')],text=True).splitlines():
   a=line.split()
   if len(a)==3:g.symbols[a[2]]=int(a[0],16)
  def u32addr(addr):return struct.unpack('<I',g.read(addr,4))[0]
  def u32(name):return u32addr(g.symbols[name])
  assert u32addr(0x4ff0)==0x4d384532, 'E820 proof missing'
  assert u32('xhci_lab_stage')==5
  base=u32('mmio');offset=u32('op')
  assert base and offset>=0x20,('driver did not initialize',base,offset)
  status=u32addr(base+offset+4)
  print('USBSTS with no HID:',hex(status))
  assert status != 0xffffffff and not (status&1), 'xHCI controller not running'
  assert not u32('caps')
  print('PASS QEMU E820 proof; no-HID xHCI host remains running')
  g.close()
 finally:
  vm.terminate();vm.wait(timeout=5)
