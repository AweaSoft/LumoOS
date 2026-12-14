import os, shlex, shutil, socket, struct, subprocess, tempfile, threading, time
from pathlib import Path
root=Path(__file__).resolve().parent.parent
helper=(root/'tools/check_tls12_guest_probe.py').read_text();ctx={'__file__':str(root/'tools/check_tls12_guest_probe.py')};exec(helper[:helper.index('\ndef server(')],ctx)
with tempfile.TemporaryDirectory(prefix='lumo-clock-qemu-') as td:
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
  symbols=subprocess.check_output(['nm','-n',str(src/'clock.elf')],text=True).splitlines()
  def symbol(n):return next(int(line.split()[0],16) for line in symbols if line.split()[-1:]==[n])
  name=0x1c01000;g.write(name,b'/Programs/clock.lxe\0');result=[]
  def guest():
   try:result.append(g.call('program_run',[name]))
   except Exception as e:result.append(e)
  worker=threading.Thread(target=guest);worker.start();time.sleep(2)
  def move(dx,dy):
   while dx or dy:
    sx=max(-100,min(100,dx));sy=max(-100,min(100,dy));monitor('mouse_move %d %d'%(sx,sy));dx-=sx;dy-=sy
  def click():monitor('mouse_button 1');monitor('mouse_button 0')
  move(-190,5);click()
  for key in ['0','0','0','5']:monitor('sendkey '+key)
  move(-200,50);click()
  monitor('sendkey esc');worker.join(15);assert not worker.is_alive() and result==[0],result
  state_addr=g.symbols['alarm_state'];g.close();time.sleep(6)
  target=d/'state.bin';monitor('pmemsave 0x%x 16 "%s"'%(state_addr,target))
  flags=struct.unpack('<IIII',target.read_bytes())[3];assert flags&8,(flags,target.read_bytes())
  move(706,271);click();time.sleep(1)
  monitor('pmemsave 0x%x 16 "%s"'%(state_addr,target));flags=struct.unpack('<IIII',target.read_bytes())[3];assert not flags&8,flags
  print('PASS QEMU 1280x720 Clock timer rings after close and full-width taskbar alert dismisses')
  m.close()
 finally:
  vm.terminate()
  try:vm.wait(timeout=5)
  except subprocess.TimeoutExpired:vm.kill();vm.wait()
