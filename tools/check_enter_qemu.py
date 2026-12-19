#!/usr/bin/env python3
"""Exercise real PS/2 main Enter and keypad Enter in Lunsole under QEMU."""
import socket,subprocess,tempfile,time,sys
from pathlib import Path
root=Path(__file__).resolve().parent.parent;helper=root/'tools/check_tls12_guest_probe.py';ctx={'__file__':str(helper)};exec(helper.read_text().split('\ndef server(')[0],ctx)
image=Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix='lumo-enter-test-') as tmp:
 folder=Path(tmp);monitor=folder/'monitor';port=ctx['free_port']()
 cmd=['qemu-system-i386','-display','none','-snapshot','-cpu','max,+rdrand','-m','64M','-vga','std','-boot','order=c','-usb','-drive',f'if=none,id=boot,file={image},format=raw','-device','usb-storage,drive=boot,bootindex=1','-gdb',f'tcp:127.0.0.1:{port}','-monitor',f'unix:{monitor},server=on,wait=off']
 vm=subprocess.Popen(cmd,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
 try:
  time.sleep(22);m=socket.socket(socket.AF_UNIX);m.connect(str(monitor));m.settimeout(10);m.recv(4096)
  def cmd(c):
   m.sendall((c+'\n').encode());time.sleep(.25);reply=m.recv(32768)
   if b'unknown key' in reply.lower():raise RuntimeError(reply)
  def send(keys):
   for k in keys:cmd('sendkey '+k)
  send(['meta_l-t','e','c','h','o','spc','o','k','ret'])
  send(['e','c','h','o','spc','h','i','kp_enter'])
  time.sleep(.5);symbols={}
  for line in subprocess.check_output(['nm','-n',str(root/'kernel.elf')],text=True).splitlines():
   a=line.split()
   if len(a)==3:symbols[a[2]]=int(a[0],16)
  out=folder/'screen';cmd('pmemsave 0x%x %d "%s"'%(symbols['lines'],17*47,out))
  text=out.read_bytes().replace(b'\0',b'\n').decode('ascii','replace')
  lines=[line.rstrip() for line in text.splitlines()]
  first=lines.index('PC-USER > echo ok')
  assert lines[first:first+5]==['PC-USER > echo ok','ok','PC-USER > echo hi','hi','PC-USER >'],text
  print('PASS standard Enter and keypad Enter each execute one terminal command')
  m.close()
 finally:
  vm.terminate()
  try:vm.wait(timeout=5)
  except subprocess.TimeoutExpired:vm.kill();vm.wait()
