import socket,struct,subprocess,tempfile,time,sys
from pathlib import Path
root=Path(__file__).resolve().parent.parent;p=root/'tools/check_tls12_guest_probe.py';c={'__file__':str(p)};exec(p.read_text().split('\ndef server(')[0],c)
with tempfile.TemporaryDirectory() as td:
 monitor=td+'/mon';port=c['free_port']()
 # Mouse first if desired: ensure enumeration is independent of root-port order.
 devices=['usb-hub,bus=xhci.0,id=hub,port=1','usb-kbd,bus=xhci.0,port=1.1','usb-mouse,bus=xhci.0,port=1.2']
 if '--mouse-first' in sys.argv:
  devices[1]='usb-mouse,bus=xhci.0,port=1.1'
  devices[2]='usb-kbd,bus=xhci.0,port=1.2'
 cmd=['qemu-system-i386','-machine','pc,i8042=off','-display','none','-cpu','max,+rdrand','-m','64M','-vga','std','-boot','order=c','-usb','-drive','if=none,id=boot,file='+str(Path(sys.argv[1]).resolve())+',format=raw,snapshot=on','-device','usb-storage,drive=boot,bootindex=1','-device','qemu-xhci,id=xhci']
 for device in devices:cmd+=['-device',device]
 cmd+=['-gdb',f'tcp:127.0.0.1:{port}','-monitor',f'unix:{monitor},server=on,wait=off']
 vm=subprocess.Popen(cmd,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
 try:
  time.sleep(24);g=c['Gdb'](port,root)
  for line in subprocess.check_output(['nm','-n',str(root/'xhci_lab.elf')],text=True).splitlines():
   a=line.split()
   if len(a)==3:g.symbols[a[2]]=int(a[0],16)
  def u32(n):return struct.unpack('<I',g.read(g.symbols[n],4))[0]
  def i32(n):return struct.unpack('<i',g.read(g.symbols[n],4))[0]
  def u8(n):return g.read(g.symbols[n],1)[0]
  print('stage',u32('xhci_lab_stage'),'error',hex(u32('xhci_lab_error')),'code',u32('xhci_lab_code'),'keyboard-error',u8('keyboard_failed'),'mouse-error',u8('mouse_failed'),flush=True)
  assert u32('xhci_lab_stage')==5 and u8('keyboard_failed')==0 and u8('mouse_failed')==0
  assert g.call('keyboard_irq_count',[])==0
  x,y=i32('cursor_x'),i32('cursor_y');assert u32('console_window')==0
  m=socket.socket(socket.AF_UNIX,socket.SOCK_STREAM);m.connect(monitor);m.settimeout(3);m.recv(4096)
  assert g.req('G'+g.original)=='OK';g.sock.sendall(b'$c#63');assert g.sock.recv(1)==b'+'
  time.sleep(.2);m.sendall(b'mouse_move 40 -20\n');time.sleep(.5);m.sendall(b'sendkey meta_l-t\n');time.sleep(1)
  g.sock.sendall(b'\x03');g.packet()
  print('mouse',i32('cursor_x')-x,i32('cursor_y')-y,'reports',u32('xhci_lab_reports'),'kbd reports',u32('xhci_lab_keyboard_reports'),'terminal',u32('console_window'),'menu',u8('menu_open'),'ps2irq',g.call('keyboard_irq_count',[]),flush=True)
  assert (i32('cursor_x')-x,i32('cursor_y')-y)==(40,-20)
  assert u32('xhci_lab_reports')>0 and u32('xhci_lab_keyboard_reports')>0 and u32('console_window')!=0 and u8('menu_open')==0
  assert g.call('keyboard_irq_count',[])==0
  print('PASS QEMU xHCI USB mouse AND USB keyboard without i8042: Super+T opens terminal',flush=True)
  g.write(g.symbols['cursor_x'],struct.pack('<i',80));g.write(g.symbols['cursor_y'],struct.pack('<i',740))
  assert g.req('G'+g.original)=='OK';g.sock.sendall(b'$c#63');assert g.sock.recv(1)==b'+'
  time.sleep(.2);m.sendall(b'mouse_button 1\n');time.sleep(.5);g.sock.sendall(b'\x03');g.packet()
  print('mouse click menu',u8('menu_open'),'pressed',u8('previous_buttons'),flush=True)
  assert u8('menu_open')==1 and u8('previous_buttons')==1
  assert g.req('G'+g.original)=='OK';g.sock.sendall(b'$c#63');assert g.sock.recv(1)==b'+'
  time.sleep(.2);m.sendall(b'mouse_button 0\n');time.sleep(.5);g.sock.sendall(b'\x03');g.packet()
  assert u8('previous_buttons')==0
  print('PASS USB mouse press opens Start and release works with USB keyboard',flush=True)
  m.close();g.close()
 finally:
  vm.terminate();vm.wait(timeout=5);print(vm.stderr.read().decode(errors='replace')[:1000])
