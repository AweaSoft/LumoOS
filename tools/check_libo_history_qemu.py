import os, shlex, shutil, socket, struct, subprocess, tempfile, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
root=Path(__file__).resolve().parent.parent
helper=(root/'tools/check_tls12_guest_probe.py').read_text();ctx={'__file__':str(root/'tools/check_tls12_guest_probe.py')};exec(helper[:helper.index('\ndef server(')],ctx)
requests=[]
class Handler(BaseHTTPRequestHandler):
 def do_GET(self):
  requests.append(self.path);body=b'<html><p>HISTORY READY</p></html>';self.send_response(200);self.send_header('Content-Type','text/html');self.send_header('Content-Length',str(len(body)));self.send_header('Connection','close');self.end_headers();self.wfile.write(body)
 def log_message(self,*args):pass
server=ThreadingHTTPServer(('127.0.0.1',0),Handler);threading.Thread(target=server.serve_forever,daemon=True).start()
try:
 with tempfile.TemporaryDirectory(prefix='lumo-libo-history-') as td:
  d=Path(td);src=d/'project';fake=d/'fake';fake.mkdir()
  def ignore(path,names):return {n for n in names if Path(n).suffix.lower() in {'.img','.o','.elf','.bin','.lxe','.pcap','.pyc'} or n=='__pycache__'}
  shutil.copytree(root,src,ignore=ignore)
  app=src/'apps/libo.c';source=app.read_text();old='''    copy_text(address, sizeof(address), "example.com");
    address_length = 11;''';new='''    copy_text(address, sizeof(address), argument);
    address_length = 0; while (address[address_length]) address_length++;''';assert old in source;app.write_text(source.replace(old,new))
  (fake/'qemu-system-i386').write_text('#!/bin/sh\nexit 0\n');(fake/'qemu-system-i386').chmod(0o755)
  env=os.environ.copy();env['PATH']=str(fake)+os.pathsep+env['PATH'];subprocess.run(['sh','run.sh'],cwd=src,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,check=True,timeout=120)
  port=ctx['free_port']();mon=d/'monitor.sock';qemu=os.environ.get('QEMU_BINARY') or shutil.which('qemu-system-i386')
  cmd=[qemu]+shlex.split(os.environ.get('QEMU_EXTRA_ARGS',''))+['-display','none','-m','64M','-vga','std','-rtc','base=utc','-boot','order=c','-drive','file='+str(src/'lumo.img')+',format=raw,if=ide,index=0','-drive','file='+str(src/'lumo-data.img')+',format=raw,if=ide,index=1','-drive','file='+str(src/'lumo-floppy-rng.img')+',format=raw,if=floppy','-object','rng-random,id=hostrng,filename=/dev/urandom','-device','virtio-rng-pci,rng=hostrng,disable-modern=on','-netdev','user,id=net0','-device','e1000,netdev=net0,romfile=','-gdb','tcp:127.0.0.1:%d'%port,'-monitor','unix:'+str(mon)+',server=on,wait=off']
  vm=subprocess.Popen(cmd,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
  try:
   time.sleep(17);assert vm.poll() is None
   g=ctx['Gdb'](port,src);m=socket.socket(socket.AF_UNIX);m.connect(str(mon));m.settimeout(10);m.recv(4096)
   def monitor(c):m.sendall((c+'\n').encode());time.sleep(.3);return m.recv(16384)
   symbols=subprocess.check_output(['nm','-n',str(src/'libo.elf')],text=True).splitlines()
   def symbol(n):return next(int(line.split()[0],16) for line in symbols if line.split()[-1:]==[n])
   def readmem(n,size):
    target=d/'memory.bin';monitor('pmemsave 0x%x %d "%s"'%(symbol(n),size,target));return target.read_bytes()
   def move(dx,dy):
    while dx or dy:
     sx=max(-100,min(100,dx));sy=max(-100,min(100,dy));monitor('mouse_move %d %d'%(sx,sy));dx-=sx;dy-=sy
   def click():monitor('mouse_button 1');monitor('mouse_button 0')
   name=0x1c01000;arg=0x1c01800;buf=0x1c20000;g.write(name,b'/Programs/libo.lxe\0')
   url='http://10.0.2.2:%d/test'%server.server_port;g.write(arg,url.encode()+b'\0');result=[]
   def guest():
    try:result.append(g.call('program_run_with_argument',[name,arg]))
    except Exception as e:result.append(e)
   worker=threading.Thread(target=guest);worker.start()
   deadline=time.monotonic()+25
   while not requests and time.monotonic()<deadline:time.sleep(.25)
   assert requests;time.sleep(2)
   assert readmem('store',10)[8:10]==b'\x01\x00'
   move(-22,251);click();assert readmem('store',10)[8:10]==b'\x01\x01'
   move(-300,0);click();assert readmem('list_mode',1)==b'\x01'
   move(20,-400);click();time.sleep(1);assert len(requests)>=2 and readmem('list_mode',1)==b'\x00'
   move(110,400);click();assert readmem('list_mode',1)==b'\x02'
   move(-110,-400);click();time.sleep(1);assert len(requests)>=3
   monitor('sendkey esc');worker.join(15);assert not worker.is_alive() and result==[0],result
   assert g.call('snapshot_save',[])==0;g.close();m.close();vm.terminate();vm.wait(timeout=5)
   vm=subprocess.Popen(cmd,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE);time.sleep(17);assert vm.poll() is None
   g=ctx['Gdb'](port,src);g.write(name,b'/LiboData.dat\0');size=g.call('fs_read',[name,buf,2000]);data=g.read(buf,size)
   assert data[:8]==b'LIBODAT1' and data[8:10]==b'\x01\x01' and url.encode() in data,(size,data[:10]);g.close()
   print('PASS QEMU Libo history, bookmark toggle and navigation, save and reboot')
  finally:
   vm.terminate()
   try:vm.wait(timeout=5)
   except subprocess.TimeoutExpired:vm.kill();vm.wait()
finally:server.shutdown();server.server_close()
