#!/usr/bin/env python3
import os,shutil,socket,struct,subprocess,tempfile,threading,time,sys
from pathlib import Path
root=Path(__file__).resolve().parent.parent
h=root/'tools/check_tls12_guest_probe.py';ctx={'__file__':str(h)};exec(h.read_text().split('\ndef server(')[0],ctx)
image=Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix='lumo-supert-check-') as tmp:
 p=Path(tmp);mon=str(p/'monitor');port=ctx['free_port']();qemu=os.environ.get('QEMU_BINARY') or shutil.which('qemu-system-i386')
 cmd=[qemu,'-machine','pc,i8042=off','-device','qemu-xhci,id=xhci','-device','usb-kbd,bus=xhci.0','-device','usb-mouse,bus=xhci.0','-display','none','-snapshot','-cpu','max,+rdrand','-m','64M','-vga','std','-boot','order=c','-usb','-drive',f'if=none,id=usb,file={image},format=raw','-device','usb-storage,drive=usb,bootindex=1','-gdb',f'tcp:127.0.0.1:{port}','-monitor',f'unix:{mon},server=on,wait=off']
 vm=subprocess.Popen(cmd,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
 try:
  time.sleep(22);m=socket.socket(socket.AF_UNIX);m.connect(mon);m.settimeout(10);m.recv(4096)
  def command(text):m.sendall((text+'\n').encode());time.sleep(.3);return m.recv(32768)
  symbols={}
  for line in subprocess.check_output(['nm','-n',str(root/'kernel.elf')],text=True).splitlines():
   a=line.split()
   if len(a)==3:symbols[a[2]]=int(a[0],16)
  def read(addr,n):
   f=p/'mem';command('pmemsave 0x%x %d "%s"'%(addr,n,f));return f.read_bytes()
  def b(name):return read(symbols[name],1)[0]
  def u(name):return struct.unpack('<I',read(symbols[name],4))[0]
  assert b('menu_open')==0
  command('sendkey meta_l');assert b('menu_open')==1
  command('sendkey meta_l');assert b('menu_open')==0
  command('sendkey meta_l-t');time.sleep(.5)
  assert b('menu_open')==0 and u('console_window')!=0
  handle=u('console_window');print('PASS desktop Super+T opens terminal, standalone Super toggles Start',flush=True)
  # Minimize and confirm hotkey restores the same window.
  g=ctx['Gdb'](port,root)
  assert g.call('wm_minimize',[symbols['native_wm'],handle])==1
  wp=g.call('wm_get',[symbols['native_wm'],handle]);assert g.read(wp+20,1)==b'\x01'
  g.close();command('sendkey meta_l-t');time.sleep(.5)
  assert u('console_window')==handle and read(wp+20,1)==b'\x00'
  print('PASS Super+T restores the same minimized terminal',flush=True)
  # Launch a real LXE in a blocking call; guest app polls keyboard itself.
  g=ctx['Gdb'](port,root);name=0x1c01000;g.write(name,b'/Programs/libo.lxe\x00');result=[]
  def run_app():
   try:result.append(g.call('program_run',[name]))
   except Exception as e:result.append(e)
  worker=threading.Thread(target=run_app,daemon=True);worker.start();time.sleep(5)
  assert b('app_active')==1 and u('program_depth')==1
  x0=struct.unpack('<i',read(symbols['cursor_x'],4))[0]
  head0=b('app_mouse_head')
  command('mouse_move 30 0');time.sleep(.5)
  assert struct.unpack('<i',read(symbols['cursor_x'],4))[0]==x0+30
  assert b('app_mouse_head')!=head0
  print('PASS USB mouse moves and queues events while Libo is active',flush=True)
  command('sendkey meta_l-t');time.sleep(1)
  assert b('menu_open')==0 and b('native_over_app')==1 and u('console_window')==handle
  command('sendkey esc');time.sleep(.5);assert b('native_over_app')==0 and b('app_active')==1
  command('sendkey esc');worker.join(30)
  assert not worker.is_alive() and result==[0],result
  g.close();m.close();print('PASS Super+T works above active Libo, Esc returns to app',flush=True)
 finally:
  vm.terminate()
  try:vm.wait(timeout=5)
  except subprocess.TimeoutExpired:vm.kill();vm.wait()
