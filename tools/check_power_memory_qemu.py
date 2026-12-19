#!/usr/bin/env python3
import socket,struct,subprocess,sys,tempfile,time
from pathlib import Path
root=Path(__file__).resolve().parent.parent;p=root/'tools/check_tls12_guest_probe.py';ctx={'__file__':str(p)};exec(p.read_text().split('\ndef server(')[0],ctx)
image=Path(sys.argv[1]).resolve();mode=sys.argv[2] if len(sys.argv)>2 else 'shutdown';ram=int(sys.argv[3]) if len(sys.argv)>3 else 64
with tempfile.TemporaryDirectory() as td:
 port=ctx['free_port']();q=['qemu-system-i386','-display','none','-cpu','max,+rdrand','-m',f'{ram}M','-vga','std','-boot','order=c','-usb','-drive',f'if=none,id=boot,file={image},format=raw,snapshot=on','-device','usb-storage,drive=boot,bootindex=1','-gdb',f'tcp:127.0.0.1:{port}','-no-reboot']
 if mode=='noacpi':q+=['-machine','pc,acpi=off']
 vm=subprocess.Popen(q,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
 try:
  time.sleep(22);g=ctx['Gdb'](port,root);tmp=0x1c01000
  assert g.call('bios_memory_mib',[tmp])==1
  value=struct.unpack('<I',g.read(tmp,4))[0];print(f'RAM {ram} MiB -> usable {value} MiB',flush=True)
  assert ram-3<=value<=ram
  for ch in 'mem\n':g.call('lunsole_input',[ord(ch)])
  assert f'BIOS usable RAM: {value} MiB'.encode() in g.read(g.symbols['lines'],17*47)
  print('PASS mem console E820',flush=True)
  g.write(tmp,bytes(32));found=g.call('power_probe_info',[tmp]);data=g.read(tmp,14)
  print('ACPI info',found,data.hex(),flush=True)
  if mode=='noacpi':
   assert g.call('power_shutdown',[])==-1
   for ch in 'shutdown\n':g.call('lunsole_input',[ord(ch)])
   assert b'shutdown unsupported or failed' in g.read(g.symbols['lines'],17*47)
   print('PASS no ACPI: explicit error and no GUI hang',flush=True);g.close()
  elif mode=='shutdown':
   try:g.call('power_shutdown',[])
   except (EOFError,ConnectionError,OSError,RuntimeError,AssertionError):pass
   vm.wait(timeout=8);assert vm.returncode==0;print('PASS ACPI shutdown exits QEMU',flush=True)
  elif mode=='console':
   try:
    for ch in 'shutdown\n':g.call('lunsole_input',[ord(ch)])
   except (EOFError,ConnectionError,OSError,RuntimeError,AssertionError):pass
   vm.wait(timeout=8);assert vm.returncode==0;print('PASS console shutdown',flush=True)
  elif mode=='gui':
   height=struct.unpack('<i',g.read(g.symbols['screen_height'],4))[0]
   for x,y,buttons in [(80,height-30,1),(80,height-30,0),(80,height-330+24+200+10,1)]:
    g.write(g.symbols['cursor_x'],struct.pack('<i',x));g.write(g.symbols['cursor_y'],struct.pack('<i',y))
    try:g.call('gui_mouse_event',[0,0,buttons])
    except (EOFError,ConnectionError,OSError,RuntimeError,AssertionError):break
   vm.wait(timeout=8);assert vm.returncode==0;print('PASS desktop shutdown menu',flush=True)
  elif mode=='reboot':
   try:g.call('power_reboot',[])
   except (EOFError,ConnectionError,OSError,RuntimeError,AssertionError):pass
   vm.wait(timeout=8);assert vm.returncode==0;print('PASS reboot exits QEMU with -no-reboot',flush=True)
  else:g.close()
 finally:
  if vm.poll() is None:vm.terminate();vm.wait(timeout=5)
  print(vm.stderr.read().decode(errors='replace')[:500],flush=True)
