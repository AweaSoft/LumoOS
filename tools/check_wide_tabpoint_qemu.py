import os, shlex, shutil, socket, struct, subprocess, tempfile, threading, time
from pathlib import Path
root=Path(__file__).resolve().parent.parent
helper=(root/'tools/check_tls12_guest_probe.py').read_text();ctx={'__file__':str(root/'tools/check_tls12_guest_probe.py')};exec(helper[:helper.index('\ndef server(')],ctx)
with tempfile.TemporaryDirectory(prefix='lumo-wide-calc-') as td:
 d=Path(td);src=d/'project';fake=d/'fake';fake.mkdir()
 def ignore(path,names):return {n for n in names if Path(n).suffix.lower() in {'.img','.o','.elf','.bin','.lxe','.pcap','.pyc'} or n=='__pycache__'}
 shutil.copytree(root,src,ignore=ignore);(fake/'qemu-system-i386').write_text('#!/bin/sh\nexit 0\n');(fake/'qemu-system-i386').chmod(0o755)
 env=os.environ.copy();env['PATH']=str(fake)+os.pathsep+env['PATH'];subprocess.run(['sh','run.sh'],cwd=src,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,check=True,timeout=120)
 with (src/'lumo-data.img').open('r+b') as f:
  f.seek(4105*512);f.write(b'LUMORES1\x01\xfe'+bytes(502))
 port=ctx['free_port']();mon=d/'monitor.sock';qemu=os.environ.get('QEMU_BINARY') or shutil.which('qemu-system-i386')
 cmd=[qemu]+shlex.split(os.environ.get('QEMU_EXTRA_ARGS',''))+['-display','none','-snapshot','-m','64M','-vga','std','-rtc','base=utc','-boot','order=c','-drive','file='+str(src/'lumo.img')+',format=raw,if=ide,index=0','-drive','file='+str(src/'lumo-data.img')+',format=raw,if=ide,index=1','-drive','file='+str(src/'lumo-floppy-rng.img')+',format=raw,if=floppy','-object','rng-random,id=hostrng,filename=/dev/urandom','-device','virtio-rng-pci,rng=hostrng,disable-modern=on','-netdev','user,id=net0','-device','e1000,netdev=net0,romfile=','-gdb','tcp:127.0.0.1:%d'%port,'-monitor','unix:'+str(mon)+',server=on,wait=off']
 vm=subprocess.Popen(cmd,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
 try:
  time.sleep(17);assert vm.poll() is None
  g=ctx['Gdb'](port,src);assert g.read(0x6808,1)==b'\x01';m=socket.socket(socket.AF_UNIX);m.connect(str(mon));m.settimeout(10);m.recv(4096)
  def monitor(c):m.sendall((c+'\n').encode());time.sleep(.3);return m.recv(16384)
  def move(dx,dy):
   while dx or dy:
    sx=max(-100,min(100,dx));sy=max(-100,min(100,dy));monitor('mouse_move %d %d'%(sx,sy));dx-=sx;dy-=sy
  name=0x1c01000;data=0x1c20000;binary=(src/'tabpoint.lxe').read_bytes();g.write(name,b'/tabpoint.lxe\0');g.write(data,binary);assert g.call('fs_create',[name])==0;assert g.call('fs_write',[name,data,len(binary)])==0
  result=[]
  def guest():
   try:result.append(g.call('program_run',[name]))
   except Exception as e:result.append(e)
  worker=threading.Thread(target=guest);worker.start();time.sleep(3)
  move(200,-228);monitor('mouse_button 1');monitor('mouse_button 0');time.sleep(1)
  shot=d/'show.ppm';monitor('screendump '+str(shot));magic,dimensions,maxval,pixels=shot.read_bytes().split(b'\n',3)
  assert dimensions==b'1280 720'
  def pixel(x,y):return pixels[(y*1280+x)*3:(y*1280+x)*3+3]
  assert pixel(1200,400)==bytes.fromhex('ffffff'),pixel(1200,400)
  assert pixel(1275,400)==bytes.fromhex('1c2d3e'),pixel(1275,400)
  monitor('sendkey esc');time.sleep(1)
  shot=d/'editor.ppm';monitor('screendump '+str(shot));pixels=shot.read_bytes().split(b'\n',3)[3]
  assert pixel(1200,400)!=bytes.fromhex('ffffff'),pixel(1200,400)
  monitor('sendkey esc');worker.join(15);assert not worker.is_alive() and result==[0],result
  m.close();g.close();print('PASS QEMU TabPoint presentation fills 1280x720 and restores editor')
 finally:
  vm.terminate()
  try:vm.wait(timeout=5)
  except subprocess.TimeoutExpired:vm.kill();vm.wait()
