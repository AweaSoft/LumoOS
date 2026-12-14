import os
from pathlib import Path
import shlex
import shutil
import socket
import subprocess
import tempfile
import threading
import time
root=Path(__file__).resolve().parent.parent
helper=(root/'tools/check_tls12_guest_probe.py').read_text();context={'__file__':str(root/'tools/check_tls12_guest_probe.py')};exec(helper[:helper.index('\ndef server(')],context)
with tempfile.TemporaryDirectory(prefix='lumo-lext-edit-') as directory:
 d=Path(directory);src=d/'project';fake=d/'fake';fake.mkdir()
 def ignore(path,names):return {n for n in names if Path(n).suffix.lower() in {'.img','.o','.elf','.bin','.lxe','.pcap','.pyc'} or n=='__pycache__'}
 shutil.copytree(root,src,ignore=ignore)
 (fake/'qemu-system-i386').write_text('#!/bin/sh\nexit 0\n');(fake/'qemu-system-i386').chmod(0o755)
 env=os.environ.copy();env['PATH']=str(fake)+os.pathsep+env.get('PATH','')
 subprocess.run(['sh','run.sh'],cwd=src,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,check=True,timeout=120)
 port=context['free_port']();mon=d/'monitor.sock';qemu=os.environ.get('QEMU_BINARY') or shutil.which('qemu-system-i386')
 cmd=[qemu]+shlex.split(os.environ.get('QEMU_EXTRA_ARGS',''))+['-display','none','-snapshot','-m','64M','-vga','std','-rtc','base=utc','-boot','order=c','-drive','file='+str(src/'lumo.img')+',format=raw,if=ide,index=0','-drive','file='+str(src/'lumo-data.img')+',format=raw,if=ide,index=1','-object','rng-random,id=hostrng,filename=/dev/urandom','-device','virtio-rng-pci,rng=hostrng,disable-modern=on','-netdev','user,id=net0','-device','e1000,netdev=net0,romfile=','-gdb','tcp:127.0.0.1:%d'%port,'-monitor','unix:'+str(mon)+',server=on,wait=off']
 vm=subprocess.Popen(cmd,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
 try:
  time.sleep(15);assert vm.poll() is None
  g=context['Gdb'](port,src);m=socket.socket(socket.AF_UNIX);m.connect(str(mon));m.settimeout(10);m.recv(4096)
  def moncall(c):m.sendall((c+'\n').encode());time.sleep(.3);return m.recv(16384)
  name=0x1c01000;data=0x1c02000;argument=0x1c01800;buf=0x1c20000
  b=(src/'lext.lxe').read_bytes();g.write(name,b'EDIT.LXE\0');assert g.call('fs_create',[name])==0;g.write(data,b);assert g.call('fs_write',[name,data,len(b)])==0
  def make_file(filename,content):
   g.write(argument,filename.encode()+b'\0');assert g.call('fs_create',[argument])==0;g.write(data,content);assert g.call('fs_write',[argument,data,len(content)])==0
  make_file('one.txt',b'hello world');make_file('two.txt',b'Hi')
  def edit(filename,keys,expected):
   g.write(argument,filename.encode()+b'\0');result=[]
   def guest():
    try:result.append(g.call('program_run_with_argument',[name,argument]))
    except Exception as exc:result.append(exc)
   worker=threading.Thread(target=guest);worker.start();time.sleep(2)
   for key in keys:moncall('sendkey '+key)
   moncall('sendkey ctrl-s');moncall('sendkey esc');worker.join(15);assert result==[0] and not worker.is_alive(),result
   size=g.call('fs_read',[argument,buf,8193]);assert size==len(expected) and g.read(buf,size)==expected,(filename,size,g.read(buf,max(size,0)))
  edit('one.txt',['shift-left']*5+['ctrl-c','end','shift-1','ctrl-v'],b'hello world!world')
  edit('two.txt',['ctrl-v','ctrl-a','ctrl-c'],b'Hiworld')
  tab=(src/'lumtab.lxe').read_bytes();g.write(name,b'TAB.LXE\0');assert g.call('fs_create',[name])==0;g.write(data,tab);assert g.call('fs_write',[name,data,len(tab)])==0
  result=[]
  def tab_guest():
   try:result.append(g.call('program_run',[name]))
   except Exception as exc:result.append(exc)
  worker=threading.Thread(target=tab_guest);worker.start();time.sleep(2)
  for key in ['ctrl-v','ctrl-s','esc']:moncall('sendkey '+key)
  worker.join(15);assert result==[0] and not worker.is_alive(),result
  g.write(argument,b'note.txt\0');size=g.call('fs_read',[argument,buf,8193]);assert size==7 and g.read(buf,size)==b'Hiworld'
  point=(src/'tabpoint.lxe').read_bytes();g.write(name,b'POINT.LXE\0');assert g.call('fs_create',[name])==0;g.write(data,point);assert g.call('fs_write',[name,data,len(point)])==0
  result=[]
  def point_guest():
   try:result.append(g.call('program_run',[name]))
   except Exception as exc:result.append(exc)
  worker=threading.Thread(target=point_guest);worker.start();time.sleep(2)
  for key in ['ctrl-v','ctrl-s','esc']:moncall('sendkey '+key)
  worker.join(15);assert result==[0] and not worker.is_alive(),result
  g.write(argument,b'slides.tpt\0');size=g.call('fs_read',[argument,buf,8193]);assert size==17 and g.read(buf,size).endswith(b'Hiworld')
  print('PASS QEMU Lext Shift+arrows, copy, paste across Lext/LumTab/TabPoint, select all and save',flush=True)
  g.close();m.close()
 finally:
  vm.terminate()
  try:vm.wait(timeout=5)
  except subprocess.TimeoutExpired:vm.kill();vm.wait()
