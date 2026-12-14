import os,shlex,shutil,socket,struct,subprocess,tempfile,threading,time
from pathlib import Path
root=Path(__file__).resolve().parent.parent
helper=(root/'tools/check_tls12_guest_probe.py').read_text();ctx={'__file__':str(root/'tools/check_tls12_guest_probe.py')};exec(helper[:helper.index('\ndef server(')],ctx)
with tempfile.TemporaryDirectory(prefix='lumo-wide-nested-') as td:
 d=Path(td);src=d/'project';fake=d/'fake';fake.mkdir()
 def ignore(path,names):return {n for n in names if Path(n).suffix.lower() in {'.img','.o','.elf','.bin','.lxe','.pcap','.pyc'} or n=='__pycache__'}
 shutil.copytree(root,src,ignore=ignore);(fake/'qemu-system-i386').write_text('#!/bin/sh\nexit 0\n');(fake/'qemu-system-i386').chmod(0o755)
 env=os.environ.copy();env['PATH']=str(fake)+os.pathsep+env['PATH'];subprocess.run(['sh','run.sh'],cwd=src,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,check=True,timeout=120)
 wide=os.environ.get('IMG_TEST_STANDARD')!='1'
 if wide:
  with (src/'lumo-data.img').open('r+b') as f:f.seek(4105*512);f.write(b'LUMORES1\x01\xfe'+bytes(502))
 port=ctx['free_port']();mon=d/'monitor.sock';qemu=os.environ.get('QEMU_BINARY') or shutil.which('qemu-system-i386')
 cmd=[qemu]+shlex.split(os.environ.get('QEMU_EXTRA_ARGS',''))+['-display','none','-snapshot','-m','64M','-vga','std','-rtc','base=utc','-boot','order=c','-drive','file='+str(src/'lumo.img')+',format=raw,if=ide,index=0','-drive','file='+str(src/'lumo-data.img')+',format=raw,if=ide,index=1','-drive','file='+str(src/'lumo-floppy-rng.img')+',format=raw,if=floppy','-object','rng-random,id=hostrng,filename=/dev/urandom','-device','virtio-rng-pci,rng=hostrng,disable-modern=on','-netdev','user,id=net0','-device','e1000,netdev=net0,romfile=','-gdb','tcp:127.0.0.1:%d'%port,'-monitor','unix:'+str(mon)+',server=on,wait=off']
 vm=subprocess.Popen(cmd,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
 try:
  time.sleep(17);m=socket.socket(socket.AF_UNIX);m.connect(str(mon));m.settimeout(10);m.recv(4096)
  def monitor(c):m.sendall((c+'\n').encode());time.sleep(.3);return m.recv(16384)
  def move(dx,dy):
   while dx or dy:
    sx=max(-100,min(100,dx));sy=max(-100,min(100,dy));monitor('mouse_move %d %d'%(sx,sy));dx-=sx;dy-=sy
  def click():monitor('mouse_button 1');monitor('mouse_button 0')
  viewer_symbols=subprocess.check_output(['nm','-n',str(src/'viewer.elf')],text=True).splitlines()
  def symbol(n):return next(int(line.split()[0],16) for line in viewer_symbols if line.split()[-1:]==[n])
  def readmem(addr,n):
   p=d/'mem.bin';monitor('pmemsave 0x%x %d "%s"'%(addr,n,p));return p.read_bytes()
  ksyms=subprocess.check_output(['nm','-n',str(src/'kernel.elf')],text=True).splitlines()
  menu_addr=next(int(row.split()[0],16) for row in ksyms if row.split()[-1:]==['menu_open'])
  monitor('sendkey meta_l');assert readmem(menu_addr,1)==b'\x01'
  monitor('sendkey meta_l');assert readmem(menu_addr,1)==b'\x00'
  g=ctx['Gdb'](port,src);assert g.read(0x6808,1)==(b'\x01' if wide else b'\x00');S=g.symbols
  name=0x1c01000;arg=0x1c01800;buf=0x1c20000
  for fixture in ['alpha.png','baseline.jpg','progressive.jpg','lossy.webp','lossless.webp','image.bmp','large.png']:
   b=(src/'tools/fixtures/images'/fixture).read_bytes();g.write(arg,b'/test.'+fixture.split('.')[-1].encode()+b'\0');g.write(buf,b);assert g.call('fs_create',[arg])==0;assert g.call('fs_write',[arg,buf,len(b)])==0
   g.write(name,b'/Programs/viewer.lxe\0');result=[]
   def guest():
    try:result.append(g.call('program_run_with_argument',[name,arg]))
    except Exception as e:result.append(e)
   worker=threading.Thread(target=guest);worker.start();time.sleep(4)
   w=struct.unpack('<I',readmem(symbol('width'),4))[0];h=struct.unpack('<I',readmem(symbol('height'),4))[0]
   assert (w,h)==((1024,1024) if fixture=='large.png' else (123,97)),(fixture,w,h,readmem(symbol('message'),4))
   if fixture=='alpha.png':
    monitor('sendkey meta_l');assert readmem(S['menu_open'],1)==b'\x01'
    move(-500 if wide else -372,220 if wide else 244);click();time.sleep(1);assert readmem(S['native_over_app'],1)==b'\x01'
    monitor('sendkey esc');assert readmem(S['native_over_app'],1)==b'\x00'
    assert struct.unpack('<I',readmem(S['program_depth'],4))[0]==1
    monitor('sendkey meta_l');assert readmem(S['menu_open'],1)==b'\x01'
    move(0,-50);click();time.sleep(2);assert struct.unpack('<I',readmem(S['program_depth'],4))[0]==2
    monitor('sendkey esc');time.sleep(1);assert struct.unpack('<I',readmem(S['program_depth'],4))[0]==1
    assert struct.unpack('<I',readmem(symbol('width'),4))[0]==123
   monitor('sendkey esc');worker.join(60);assert not worker.is_alive() and result==[0],(fixture,result)
   assert g.call('fs_remove',[arg])==0
  g.close();m.close();print('PASS QEMU '+('1280x720' if wide else '1024x768')+' image viewer PNG/JPEG progressive/WebP lossy+lossless/BMP, desktop Super, Settings and FileMan above active app')
 finally:
  vm.terminate()
  try:vm.wait(timeout=5)
  except subprocess.TimeoutExpired:vm.kill();vm.wait()
