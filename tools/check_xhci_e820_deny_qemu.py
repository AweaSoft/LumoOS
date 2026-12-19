#!/usr/bin/env python3
"""Boot a disposable image with a deliberately invalid E820 proof token."""
import shutil,socket,struct,subprocess,sys,tempfile,time
from pathlib import Path
root=Path(__file__).resolve().parent.parent
p=root/'tools/check_tls12_guest_probe.py';c={'__file__':str(p)}
exec(p.read_text().split('\ndef server(')[0],c)
with tempfile.TemporaryDirectory() as td:
 image=Path(td)/'deny.img';shutil.copyfile(sys.argv[1],image)
 with image.open('r+b') as f:
  sector=bytearray(f.read(512));token=struct.pack('<I',0x4d384532)
  assert sector[:440].count(token)==1
  i=sector.index(token);sector[i]^=1;f.seek(0);f.write(sector)
 port=c['free_port']();monitor=td+'/mon'
 cmd=['qemu-system-i386','-display','none','-cpu','max,+rdrand','-m','64M','-vga','std','-boot','order=c','-usb',
      '-drive',f'if=none,id=boot,file={image},format=raw,snapshot=on','-device','usb-storage,drive=boot,bootindex=1',
      '-device','qemu-xhci,id=xhci','-device','usb-mouse,bus=xhci.0',
      '-gdb',f'tcp:127.0.0.1:{port}','-monitor',f'unix:{monitor},server=on,wait=off']
 vm=subprocess.Popen(cmd,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
 try:
  time.sleep(24)
  if vm.poll() is not None:raise RuntimeError(vm.stderr.read().decode(errors='replace'))
  g=c['Gdb'](port,root)
  def read32(addr):return struct.unpack('<I',g.read(addr,4))[0]
  assert read32(0x4ff0)==0x4d384533
  assert read32(0x01800000)!=0x314c4858, 'module must not be loaded into unverified RAM'
  count=g.call('keyboard_irq_count',[])
  mon=socket.socket(socket.AF_UNIX,socket.SOCK_STREAM);mon.connect(monitor);mon.settimeout(4);mon.recv(4096)
  assert g.req('G'+g.original)=='OK';g.sock.sendall(b'$c#63');assert g.sock.recv(1)==b'+'
  time.sleep(.2);mon.sendall(b'sendkey a\n');time.sleep(.6);g.sock.sendall(b'\x03');g.packet()
  assert g.call('keyboard_irq_count',[])>count, 'PS/2 keyboard stopped'
  print('PASS QEMU rejects invalid E820 proof before loading xHCI; PS/2 keyboard still works')
  mon.close();g.close()
 finally:
  vm.terminate();vm.wait(timeout=5)
