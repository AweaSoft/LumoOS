import os,shlex,shutil,socket,struct,subprocess,tempfile,time
from pathlib import Path
root=Path(__file__).resolve().parent.parent
helper=(root/'tools/check_tls12_guest_probe.py').read_text();ctx={'__file__':str(root/'tools/check_tls12_guest_probe.py')};exec(helper[:helper.index('\ndef server(')],ctx)
with tempfile.TemporaryDirectory(prefix='lumo-theme-') as td:
 d=Path(td);src=d/'project';fake=d/'fake';fake.mkdir()
 def ignore(path,names):return {n for n in names if Path(n).suffix.lower() in {'.img','.o','.elf','.bin','.lxe','.pcap','.pyc'} or n=='__pycache__'}
 shutil.copytree(root,src,ignore=ignore);(fake/'qemu-system-i386').write_text('#!/bin/sh\nexit 0\n');(fake/'qemu-system-i386').chmod(0o755)
 env=os.environ.copy();env['PATH']=str(fake)+os.pathsep+env['PATH'];subprocess.run(['sh','run.sh'],cwd=src,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,check=True,timeout=120)
 port=ctx['free_port']();mon=d/'monitor.sock';qemu=os.environ.get('QEMU_BINARY') or shutil.which('qemu-system-i386')
 cmd=[qemu]+shlex.split(os.environ.get('QEMU_EXTRA_ARGS',''))+['-display','none','-m','64M','-vga','std','-rtc','base=utc','-boot','order=c','-drive','file='+str(src/'lumo.img')+',format=raw,if=ide,index=0','-drive','file='+str(src/'lumo-data.img')+',format=raw,if=ide,index=1','-drive','file='+str(src/'lumo-floppy-rng.img')+',format=raw,if=floppy','-object','rng-random,id=hostrng,filename=/dev/urandom','-device','virtio-rng-pci,rng=hostrng,disable-modern=on','-netdev','user,id=net0','-device','e1000,netdev=net0,romfile=','-gdb','tcp:127.0.0.1:%d'%port,'-monitor','unix:'+str(mon)+',server=on,wait=off']
 vm=subprocess.Popen(cmd,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
 try:
  time.sleep(17);g=ctx['Gdb'](port,src);symbols=g.symbols;g.close()
  m=socket.socket(socket.AF_UNIX);m.connect(str(mon));m.settimeout(10);m.recv(4096)
  def monitor(c):m.sendall((c+'\n').encode());time.sleep(.3);return m.recv(16384)
  def move(dx,dy):
   while dx or dy:
    sx=max(-100,min(100,dx));sy=max(-100,min(100,dy));monitor('mouse_move %d %d'%(sx,sy));dx-=sx;dy-=sy
  def click():monitor('mouse_button 1');monitor('mouse_button 0')
  def read(name):
   p=d/'data.bin';monitor('pmemsave 0x%x 1 "%s"'%(symbols[name],p));return p.read_bytes()[0]
  move(-442,358);click();move(30,-112);click();time.sleep(1)
  move(250,-290);click();assert read('wallpaper_choice')==1
  move(430,120);click();assert read('theme_choice')==1
  g=ctx['Gdb'](port,src);assert g.call('snapshot_save',[])==0;g.close();m.close();vm.terminate();vm.wait(timeout=5)
  vm=subprocess.Popen(cmd,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE);time.sleep(17)
  g=ctx['Gdb'](port,src);assert g.read(g.symbols['wallpaper_choice'],1)==b'\x01' and g.read(g.symbols['theme_choice'],1)==b'\x01';g.close()
  print('PASS QEMU Settings wallpaper/theme selection, save and reboot persistence')
 finally:
  vm.terminate()
  try:vm.wait(timeout=5)
  except subprocess.TimeoutExpired:vm.kill();vm.wait()
