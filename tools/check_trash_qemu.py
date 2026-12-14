import os, shlex, shutil, struct, subprocess, tempfile, time
from pathlib import Path
root=Path(__file__).resolve().parent.parent
helper=(root/'tools/check_tls12_guest_probe.py').read_text();ctx={'__file__':str(root/'tools/check_tls12_guest_probe.py')};exec(helper[:helper.index('\ndef server(')],ctx)
with tempfile.TemporaryDirectory(prefix='lumo-trash-test-') as td:
 d=Path(td);src=d/'project';fake=d/'fake';fake.mkdir()
 def ignore(path,names):return {n for n in names if Path(n).suffix.lower() in {'.img','.o','.elf','.bin','.lxe','.pcap','.pyc'} or n=='__pycache__'}
 shutil.copytree(root,src,ignore=ignore);(fake/'qemu-system-i386').write_text('#!/bin/sh\nexit 0\n');(fake/'qemu-system-i386').chmod(0o755)
 env=os.environ.copy();env['PATH']=str(fake)+os.pathsep+env['PATH']
 subprocess.run(['sh','run.sh'],cwd=src,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,check=True,timeout=120)
 port=ctx['free_port']();qemu=os.environ.get('QEMU_BINARY') or shutil.which('qemu-system-i386')
 cmd=[qemu]+shlex.split(os.environ.get('QEMU_EXTRA_ARGS',''))+['-display','none','-m','64M','-vga','std','-rtc','base=utc','-boot','order=c','-drive','file='+str(src/'lumo.img')+',format=raw,if=ide,index=0','-drive','file='+str(src/'lumo-data.img')+',format=raw,if=ide,index=1','-drive','file='+str(src/'lumo-floppy-rng.img')+',format=raw,if=floppy','-object','rng-random,id=hostrng,filename=/dev/urandom','-device','virtio-rng-pci,rng=hostrng,disable-modern=on','-netdev','user,id=net0','-device','e1000,netdev=net0,romfile=','-gdb','tcp:127.0.0.1:%d'%port]
 vm=subprocess.Popen(cmd,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
 try:
  time.sleep(17);assert vm.poll() is None
  g=ctx['Gdb'](port,src);S=g.symbols
  trampoline=0x1c10000;g.write(trampoline,b'\x8b\x44\x24\x04\xe9'+struct.pack('<i',S['action']-(trampoline+9)));S['test_action']=trampoline
  def put(name,value):g.write(S[name],value)
  def val(name):return struct.unpack('<I',g.read(S[name],4))[0]
  def setval(name,v):put(name,struct.pack('<I',v))
  name=0x1c01000;buf=0x1c20000
  def check(path,expected):
   g.write(name,path.encode()+b'\0');n=g.call('fs_read',[name,buf,65536]);assert n==len(expected),(path,n);assert g.read(buf,n)==expected
  g.write(name,b'/test.txt\0');assert g.call('fs_create',[name])==0;g.write(buf,b'hello world');assert g.call('fs_write',[name,buf,11])==0
  setval('api',S['program_api']);put('stat_available',b'\x01');put('path',b'/\0');setval('page',0);setval('selected_index',0xffffffff)
  g.call('refresh',[]);count=val('count');names=g.read(S['real_names'],count*32);idx=next(i for i in range(count) if names[i*32:(i+1)*32].split(b'\0')[0]==b'test.txt')
  assert struct.unpack('<I',g.read(S['sizes']+idx*4,4))[0]==11
  put('selected',b'/test.txt\0');setval('selected_index',idx);put('selected_kind',b'\0');put('delete_pending',b'\0')
  g.call('test_action',[20]);check('/test.txt',b'hello world');g.call('test_action',[20]);check('/Trash/D0000000',b'hello world')
  assert g.call('snapshot_save',[])==0
  g.close();vm.terminate();vm.wait(timeout=5)
  vm=subprocess.Popen(cmd,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
  time.sleep(17);assert vm.poll() is None
  g=ctx['Gdb'](port,src);S=g.symbols
  trampoline=0x1c10000;g.write(trampoline,b'\x8b\x44\x24\x04\xe9'+struct.pack('<i',S['action']-(trampoline+9)));S['test_action']=trampoline
  check('/Trash/D0000000',b'hello world')
  setval('api',S['program_api']);put('stat_available',b'\x01')
  put('path',b'/Trash\0');setval('page',0);g.call('refresh',[]);assert val('count')==1
  assert g.read(S['names'],32).split(b'\0')[0]==b'test.txt'
  put('selected',b'/Trash/D0000000\0');setval('selected_index',0);g.call('test_action',[490]);check('/test.txt',b'hello world')
  g.write(name,b'/Trash/D0000000\0');assert g.call('fs_read',[name,buf,16])<0
  g.close();print('PASS QEMU built-in FileMan: file size, double confirmation, save, reboot, trash listing and restore')
 finally:
  vm.terminate()
  try:vm.wait(timeout=5)
  except subprocess.TimeoutExpired:vm.kill();vm.wait()
