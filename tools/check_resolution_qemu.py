import os,shlex,shutil,socket,subprocess,tempfile,time
from pathlib import Path
root=Path(__file__).resolve().parent.parent
helper=(root/'tools/check_tls12_guest_probe.py').read_text();ctx={'__file__':str(root/'tools/check_tls12_guest_probe.py')};exec(helper[:helper.index('\ndef server(')],ctx)
with tempfile.TemporaryDirectory(prefix='lumo-resolution-') as td:
 d=Path(td);src=d/'project';fake=d/'fake';fake.mkdir()
 def ignore(path,names):return {n for n in names if Path(n).suffix.lower() in {'.img','.o','.elf','.bin','.lxe','.pcap','.pyc'} or n=='__pycache__'}
 shutil.copytree(root,src,ignore=ignore);(fake/'qemu-system-i386').write_text('#!/bin/sh\nexit 0\n');(fake/'qemu-system-i386').chmod(0o755)
 env=os.environ.copy();env['PATH']=str(fake)+os.pathsep+env['PATH'];subprocess.run(['sh','run.sh'],cwd=src,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,check=True,timeout=120)
 assert (src/'lumo-data.img').stat().st_size==4106*512
 port=ctx['free_port']();mon=d/'monitor.sock';qemu=os.environ.get('QEMU_BINARY') or shutil.which('qemu-system-i386')
 cmd=[qemu]+shlex.split(os.environ.get('QEMU_EXTRA_ARGS',''))+['-display','none','-m','64M','-vga','std','-rtc','base=utc','-boot','order=c','-drive','file='+str(src/'lumo.img')+',format=raw,if=ide,index=0','-drive','file='+str(src/'lumo-data.img')+',format=raw,if=ide,index=1','-drive','file='+str(src/'lumo-floppy-rng.img')+',format=raw,if=floppy','-object','rng-random,id=hostrng,filename=/dev/urandom','-device','virtio-rng-pci,rng=hostrng,disable-modern=on','-netdev','user,id=net0','-device','e1000,netdev=net0,romfile=','-gdb','tcp:127.0.0.1:%d'%port,'-monitor','unix:'+str(mon)+',server=on,wait=off']
 vm=None;m=None
 def start():
  global vm,m
  vm=subprocess.Popen(cmd,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE);time.sleep(17);assert vm.poll() is None
  m=socket.socket(socket.AF_UNIX);m.connect(str(mon));m.settimeout(10);m.recv(4096)
 def monitor(c):m.sendall((c+'\n').encode());time.sleep(.3);return m.recv(16384)
 def move(dx,dy):
  while dx or dy:
   sx=max(-100,min(100,dx));sy=max(-100,min(100,dy));monitor('mouse_move %d %d'%(sx,sy));dx-=sx;dy-=sy
 def click():monitor('mouse_button 1');monitor('mouse_button 0')
 def choose(wide=False):
  move(-570 if wide else -442, 334 if wide else 358);click();move(30,-112);click();time.sleep(1);move(380,-62 if wide else -110);click();time.sleep(.5)
 def stop():
  global m,vm
  if m:m.close();m=None
  if vm:
   vm.terminate()
   try:vm.wait(timeout=5)
   except subprocess.TimeoutExpired:vm.kill();vm.wait()
   vm=None
 try:
  start();g=ctx['Gdb'](port,src);assert g.read(0x6808,1)==b'\0';g.close()
  choose();data=(src/'lumo-data.img').read_bytes()[4105*512:4105*512+10];assert data==b'LUMORES1\x01\xfe',data
  stop();start();g=ctx['Gdb'](port,src);assert g.read(0x6808,1)==b'\x01';g.close()
  shot=d/'wide.ppm';monitor('screendump '+str(shot));magic,size,maxval,pixels=shot.read_bytes().split(b'\n',3)
  assert magic==b'P6' and size==b'1280 720' and maxval==b'255',(magic,size,maxval)
  assert pixels[(10*1280+5)*3:(10*1280+5)*3+3]!=b'\0\0\0'
  assert pixels[(10*1280+1274)*3:(10*1280+1274)*3+3]!=b'\0\0\0'
  assert pixels[(400*1280+5)*3:(400*1280+5)*3+3]!=b'\0\0\0'
  assert pixels[(400*1280+1274)*3:(400*1280+1274)*3+3]!=b'\0\0\0'
  choose(True);data=(src/'lumo-data.img').read_bytes()[4105*512:4105*512+10];assert data==b'LUMORES1\x00\xff',data
  stop();start();g=ctx['Gdb'](port,src);assert g.read(0x6808,1)==b'\x00';g.close()
  shot=d/'standard.ppm';monitor('screendump '+str(shot));assert shot.read_bytes().split(b'\n',3)[1]==b'1024 768'
  print('PASS QEMU Settings 1024x768 -> 1280x720 -> 1024x768 across reboots, full-width desktop without side bars')
 finally:stop()
