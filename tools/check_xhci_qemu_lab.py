#!/usr/bin/env python3
"""QEMU-only integration test, requires matching kernel.elf and xhci_lab.elf."""
import os, socket, struct, subprocess, sys, tempfile, time
from pathlib import Path
root=Path(__file__).resolve().parent.parent
helper=root/'tools/check_tls12_guest_probe.py'
ctx={'__file__':str(helper)}
exec(helper.read_text().split('\ndef server(')[0],ctx)
image=Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix='lumo-xhci-test-') as temp:
 monitor=str(Path(temp)/'monitor');port=ctx['free_port']()
 cmd=['qemu-system-i386','-display','none','-cpu','max,+rdrand','-m','64M','-vga','std',
      '-rtc','base=utc','-boot','order=c','-usb',
      '-drive',f'if=none,id=boot,file={image},format=raw,snapshot=on',
      '-device','usb-storage,drive=boot,bootindex=1',
      '-device','qemu-xhci,id=xhci','-device','usb-mouse,bus=xhci.0',
      '-gdb',f'tcp:127.0.0.1:{port}','-monitor',f'unix:{monitor},server=on,wait=off']
 vm=subprocess.Popen(cmd,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
 try:
  time.sleep(23)
  if vm.poll() is not None:raise RuntimeError(vm.stderr.read().decode(errors='replace'))
  g=ctx['Gdb'](port,root)
  for line in subprocess.check_output(['nm','-n',str(root/'xhci_lab.elf')]).decode().splitlines():
   parts=line.split()
   if len(parts)==3:g.symbols[parts[2]]=int(parts[0],16)
  def u32(name):return struct.unpack('<I',g.read(g.symbols[name],4))[0]
  def i32(name):return struct.unpack('<i',g.read(g.symbols[name],4))[0]
  def u8(name):return g.read(g.symbols[name],1)[0]
  def resume():
   assert g.req('G'+g.original)=='OK';g.sock.sendall(b'$c#63');assert g.sock.recv(1)==b'+'
  def pause():
   g.sock.sendall(b'\x03');assert g.packet().startswith(('T02','S02'))
  assert u32('xhci_lab_stage')==5,('xHCI stage',u32('xhci_lab_stage'),'error',u32('xhci_lab_error'),'code',u32('xhci_lab_code'))
  mon=socket.socket(socket.AF_UNIX,socket.SOCK_STREAM);mon.connect(monitor);mon.settimeout(4);mon.recv(4096)
  x,y=i32('cursor_x'),i32('cursor_y');count=g.call('keyboard_irq_count',[])
  resume();time.sleep(.2);mon.sendall(b'mouse_move 40 -20\n');time.sleep(.5);mon.sendall(b'sendkey a\n');time.sleep(.5);pause()
  assert (i32('cursor_x'),i32('cursor_y'))==(x+40,y-20)
  assert u32('xhci_lab_reports')>0 and g.call('keyboard_irq_count',[])>count
  g.write(g.symbols['cursor_x'],struct.pack('<i',80));g.write(g.symbols['cursor_y'],struct.pack('<i',740))
  assert u8('menu_open')==0
  resume();time.sleep(.2);mon.sendall(b'mouse_button 1\n');time.sleep(.5);pause()
  assert u8('menu_open')==1 and u8('previous_buttons')==1
  resume();time.sleep(.2);mon.sendall(b'mouse_button 0\n');time.sleep(.5);pause()
  assert u8('previous_buttons')==0
  print('PASS QEMU xHCI mouse movement, button press/release, Start menu, PS/2 keyboard')
  mon.close();g.close()
 finally:
  vm.terminate()
  try:vm.wait(timeout=5)
  except subprocess.TimeoutExpired:vm.kill();vm.wait()
