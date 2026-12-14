import os, shlex, shutil, socket, struct, subprocess, tempfile, threading, time
from http.server import BaseHTTPRequestHandler,ThreadingHTTPServer
from pathlib import Path
root=Path(__file__).resolve().parent.parent
helper=(root/'tools/check_tls12_guest_probe.py').read_text();ctx={'__file__':str(root/'tools/check_tls12_guest_probe.py')};exec(helper[:helper.index('\ndef server(')],ctx)
requests=[]
class Handler(BaseHTTPRequestHandler):
 def do_GET(self):
  requests.append(self.path);body=b'network custom ip ok';self.send_response(200);self.send_header('Content-Length',str(len(body)));self.send_header('Connection','close');self.end_headers();self.wfile.write(body)
 def log_message(self,*args):pass
server=ThreadingHTTPServer(('127.0.0.1',0),Handler);threading.Thread(target=server.serve_forever,daemon=True).start()
dns=socket.socket(socket.AF_INET,socket.SOCK_DGRAM);dns.bind(('127.0.0.1',0));dns.settimeout(.3);dns_requests=[];stopping=threading.Event()
def dns_worker():
 while not stopping.is_set():
  try:
   q,peer=dns.recvfrom(2048);dns_requests.append(q)
   reply=q[:2]+b'\x81\x80\x00\x01\x00\x01\x00\x00\x00\x00'+q[12:]+b'\xc0\x0c\x00\x01\x00\x01\x00\x00\x00\x3c\x00\x04\x0a\x00\x02\x02'
   dns.sendto(reply,peer)
  except socket.timeout:pass
  except OSError:break
threading.Thread(target=dns_worker,daemon=True).start()
try:
 with tempfile.TemporaryDirectory(prefix='lumo-netcfg-qemu-') as td:
  d=Path(td);src=d/'project';fake=d/'fake';fake.mkdir()
  def ignore(path,names):return {n for n in names if Path(n).suffix.lower() in {'.img','.o','.elf','.bin','.lxe','.pcap','.pyc'} or n=='__pycache__'}
  shutil.copytree(root,src,ignore=ignore);(fake/'qemu-system-i386').write_text('#!/bin/sh\nexit 0\n');(fake/'qemu-system-i386').chmod(0o755)
  net=src/'net/net.c';n=net.read_text();assert 'read16(udp) != 53' in n and 'put16(payload + 2, 53);' in n
  n=n.replace('read16(udp) != 53','read16(udp) != %d'%dns.getsockname()[1]).replace('put16(payload + 2, 53);','put16(payload + 2, %d);'%dns.getsockname()[1]);net.write_text(n)
  env=os.environ.copy();env['PATH']=str(fake)+os.pathsep+env['PATH'];subprocess.run(['sh','run.sh'],cwd=src,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,check=True,timeout=120)
  port=ctx['free_port']();mon=d/'monitor.sock';qemu=os.environ.get('QEMU_BINARY') or shutil.which('qemu-system-i386')
  cmd=[qemu]+shlex.split(os.environ.get('QEMU_EXTRA_ARGS',''))+['-display','none','-m','64M','-vga','std','-rtc','base=utc','-boot','order=c','-drive','file='+str(src/'lumo.img')+',format=raw,if=ide,index=0','-drive','file='+str(src/'lumo-data.img')+',format=raw,if=ide,index=1','-drive','file='+str(src/'lumo-floppy-rng.img')+',format=raw,if=floppy','-object','rng-random,id=hostrng,filename=/dev/urandom','-device','virtio-rng-pci,rng=hostrng,disable-modern=on','-netdev','user,id=net0','-device','e1000,netdev=net0,romfile=','-gdb','tcp:127.0.0.1:%d'%port,'-monitor','unix:'+str(mon)+',server=on,wait=off']
  vm=subprocess.Popen(cmd,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
  try:
   time.sleep(17);assert vm.poll() is None
   g=ctx['Gdb'](port,src);m=socket.socket(socket.AF_UNIX);m.connect(str(mon));m.settimeout(10);m.recv(4096)
   def monitor(c):m.sendall((c+'\n').encode());time.sleep(.3);return m.recv(16384)
   def move(dx,dy):
    while dx or dy:
     sx=max(-100,min(100,dx));sy=max(-100,min(100,dy));monitor('mouse_move %d %d'%(sx,sy));dx-=sx;dy-=sy
   def click():monitor('mouse_button 1');monitor('mouse_button 0')
   name=0x1c01000;result=[];g.write(name,b'/Programs/netcfg.lxe\0')
   def guest():
    try:result.append(g.call('program_run',[name]))
    except Exception as e:result.append(e)
   worker=threading.Thread(target=guest);worker.start();time.sleep(2)
   move(-70,-190);click()
   for key in ['1','0','dot','0','dot','2','dot','1','6']:monitor('sendkey '+key)
   move(8,171);click()
   for key in ['1','0','dot','0','dot','2','dot','2']:monitor('sendkey '+key)
   move(-40,75);click();monitor('sendkey esc');worker.join(15);assert not worker.is_alive() and result==[0],result
   addr=g.symbols['net_config'];assert struct.unpack('<IIII',g.read(addr,16))==(0x0a000210,0xffffff00,0x0a000202,0x0a000202)
   p=0x1c01800;out=0x1c20000;url='http://test.local:%d/test'%server.server_port;g.write(p,url.encode()+b'\0')
   rc=g.call('net_http_get',[p,out]);assert rc==0,(rc,requests);assert '/test' in requests and dns_requests
   assert g.call('snapshot_save',[])==0;g.close();m.close();vm.terminate();vm.wait(timeout=5)
   vm=subprocess.Popen(cmd,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE);time.sleep(17);assert vm.poll() is None
   g=ctx['Gdb'](port,src);addr=g.symbols['net_config'];assert struct.unpack('<IIII',g.read(addr,16))==(0x0a000210,0xffffff00,0x0a000202,0x0a000202)
   g.write(p,url.encode()+b'\0');rc=g.call('net_http_get',[p,out]);assert rc==0,rc;g.close()
   print('PASS QEMU network UI changes IP and DNS; DNS lookup and HTTP work before and after reboot')
  finally:
   vm.terminate()
   try:vm.wait(timeout=5)
   except subprocess.TimeoutExpired:vm.kill();vm.wait()
finally:stopping.set();dns.close();server.shutdown();server.server_close()
