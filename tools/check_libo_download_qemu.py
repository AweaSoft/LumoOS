import os
from pathlib import Path
import shlex
import shutil
import socket
import ssl
import subprocess
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

root=Path(__file__).resolve().parent.parent
helper=(root/'tools/check_tls12_guest_probe.py').read_text()
context={'__file__':str(root/'tools/check_tls12_guest_probe.py')}
exec(helper[:helper.index('\ndef server(')],context)
payload=b'LXE\0'+bytes((i*37)%256 for i in range(62077))
requests=[]
class Handler(BaseHTTPRequestHandler):
 def do_GET(self):
  requests.append(self.path)
  if self.path=='/redirect':
   self.send_response(302);self.send_header('Location','/archive.lxe');self.send_header('Content-Length','0');self.end_headers();return
  if self.path in ('/archive.lxe','/encrypted.lxe'):body=payload;kind='application/octet-stream';code=200
  elif self.path=='/note.txt':body=b'hello world';kind='text/plain';code=200
  elif self.path=='/nope.bin':body=b'not found';kind='application/octet-stream';code=404
  elif self.path=='/page':body=b'<html><p>READY</p></html>';kind='text/html';code=200
  else:body=b'not found';kind='text/plain';code=404
  self.send_response(code);self.send_header('Content-Type',kind);self.send_header('Content-Length',str(len(body)));self.send_header('Connection','close');self.end_headers()
  self.wfile.write(body)
 def log_message(self,*args):pass
server=ThreadingHTTPServer(('127.0.0.1',0),Handler)
threading.Thread(target=server.serve_forever,daemon=True).start()
try:
 with tempfile.TemporaryDirectory(prefix='lumo-download-qemu-') as directory:
  d=Path(directory);src=d/'project';fake=d/'fake';fake.mkdir()
  redirect_helper=(root/'tools/check_libo_redirect_qemu.py').read_text()
  redirect_context={'__file__':str(root/'tools/check_libo_redirect_qemu.py')}
  exec(redirect_helper[:redirect_helper.index('with tempfile.TemporaryDirectory')],redirect_context)
  cert,_=redirect_context['create_tls'](d)
  tls=redirect_context['Server'](('127.0.0.1',0),Handler)
  tls_context=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
  tls_context.minimum_version=tls_context.maximum_version=ssl.TLSVersion.TLSv1_2
  tls_context.options|=ssl.OP_NO_TICKET;tls_context.set_ciphers('ECDHE-RSA-AES128-GCM-SHA256')
  tls_context.load_cert_chain(*map(str,cert));tls.socket=tls_context.wrap_socket(tls.socket,server_side=True)
  threading.Thread(target=tls.serve_forever,daemon=True).start()
  def ignore(path,names):return {n for n in names if Path(n).suffix.lower() in {'.img','.o','.elf','.bin','.lxe','.pcap','.pyc'} or n=='__pycache__'}
  shutil.copytree(root,src,ignore=ignore)
  app=src/'apps/libo.c';source=app.read_text();old='''    copy_text(address, sizeof(address), "example.com");
    address_length = 11;''';new='''    copy_text(address, sizeof(address), argument);
    address_length = 0; while (address[address_length]) address_length++;''';assert old in source;app.write_text(source.replace(old,new))
  net=src/'net/net.c';source=net.read_text();needle='static int32_t dns_resolve(const char *host, uint32_t *result)\n{';assert needle in source
  net.write_text(source.replace(needle,needle+'\n    (void)host; *result=0x0a000202U; return NET_OK;'))
  dn,n,e=context['anchor_parts']((d/'ca.der').read_bytes())
  anchor='#include "bearssl.h"\n'+context['array_c']('dn',dn)+context['array_c']('modulus',n)+context['array_c']('exponent',e)
  anchor+='const br_x509_trust_anchor lumo_x509_anchors[1] = {{{(unsigned char *)dn,sizeof dn},BR_X509_TA_CA,{BR_KEYTYPE_RSA,{.rsa={(unsigned char *)modulus,sizeof modulus,(unsigned char *)exponent,sizeof exponent}}}}};\nconst uint32_t lumo_x509_anchor_count = 1;\n'
  (src/'net/test_anchor.c').write_text(anchor)
  build=src/'run.sh';source=build.read_text();needle='-c net/x509_anchor.c -o x509_anchor.o';assert needle in source;build.write_text(source.replace(needle,'-c net/test_anchor.c -o x509_anchor.o'))
  (fake/'qemu-system-i386').write_text('#!/bin/sh\nexit 0\n');(fake/'qemu-system-i386').chmod(0o755)
  env=os.environ.copy();env['PATH']=str(fake)+os.pathsep+env.get('PATH','')
  subprocess.run(['sh','run.sh'],cwd=src,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,check=True,timeout=120)
  port=context['free_port']();mon=d/'monitor.sock';qemu=os.environ.get('QEMU_BINARY') or shutil.which('qemu-system-i386')
  command=[qemu]+shlex.split(os.environ.get('QEMU_EXTRA_ARGS',''))+['-display','none','-snapshot','-m','64M','-vga','std','-rtc','base=utc','-boot','order=c','-drive','file='+str(src/'lumo.img')+',format=raw,if=ide,index=0','-drive','file='+str(src/'lumo-data.img')+',format=raw,if=ide,index=1','-object','rng-random,id=hostrng,filename=/dev/urandom','-device','virtio-rng-pci,rng=hostrng,disable-modern=on','-netdev','user,id=net0','-device','e1000,netdev=net0,romfile=','-gdb','tcp:127.0.0.1:%d'%port,'-monitor','unix:'+str(mon)+',server=on,wait=off']
  vm=subprocess.Popen(command,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
  try:
   time.sleep(15);assert vm.poll() is None
   g=context['Gdb'](port,src);m=socket.socket(socket.AF_UNIX);m.connect(str(mon));m.settimeout(10);m.recv(4096)
   syms=subprocess.check_output(['nm','-n',str(src/'libo.elf')],text=True).splitlines()
   def symbol(name):return next(int(x.split()[0],16) for x in syms if x.split()[-1:]==[name])
   def monitor(cmd):m.sendall((cmd+'\n').encode());time.sleep(.2);return m.recv(16384)
   def status():
    target=d/'status.bin';monitor('pmemsave 0x%x 59 "%s"'%(symbol('status'),target));return target.read_bytes().split(b'\0')[0]
   name=0x1c01000;data=0x1c02000;argument=0x1c01800;b=(src/'libo.lxe').read_bytes()
   g.write(name,b'BROWSER.LXE\0');assert g.call('fs_create',[name])==0;g.write(data,b);assert g.call('fs_write',[name,data,len(b)])==0
   base='http://10.0.2.2:%d'%server.server_port
   def run(path,expected,key=None):
    g.write(argument,(path if path.startswith('https://') else base+path).encode()+b'\0');result=[]
    def guest():
     try:result.append(g.call('program_run_with_argument',[name,argument]))
     except Exception as exc:result.append(exc)
    worker=threading.Thread(target=guest);worker.start();deadline=time.monotonic()+35;actual=b''
    while time.monotonic()<deadline:
     actual=status()
     if expected in actual:break
     time.sleep(.7)
    assert expected in actual,(path,actual,requests)
    if key:
     monitor('sendkey '+key);time.sleep(1);actual=status()
     assert b'Saved:' in actual,(path,actual)
    monitor('sendkey esc');worker.join(15);assert not worker.is_alive() and result==[0],result
   def read(filename):
    p=0x1c18000;buf=0x1c20000;g.write(p,filename.encode()+b'\0');length=g.call('fs_read',[p,buf,65536]);return length,g.read(buf,length) if length>=0 else b''
   run('/redirect',b'Saved: archive.lxe');size,body=read('archive.lxe');assert size==len(payload) and body==payload
   run('/archive.lxe',b'File exists');size,body=read('archive.lxe');assert body==payload
   run('https://test.invalid:%d/encrypted.lxe'%tls.server_port,b'Saved: encrypted.lxe');assert read('encrypted.lxe')==(len(payload),payload)
   run('/note.txt',b'D: DOWNLOAD',key='d');assert read('note.txt')==(11,b'hello world')
   run('/nope.bin',b'404');assert read('nope.bin')[0]<0
   g.call('lunsole_init',[])
   url=b'http://test.local/next'
   for ch in url:g.call('lunsole_input',[ch])
   g.call('lunsole_input',[1]);g.call('lunsole_input',[3])
   g.write(argument,(base+'/page').encode()+b'\0');result=[]
   def guest():
    try:result.append(g.call('program_run_with_argument',[name,argument]))
    except Exception as exc:result.append(exc)
   worker=threading.Thread(target=guest);worker.start();deadline=time.monotonic()+20
   while time.monotonic()<deadline:
    if b'200' in status():break
    time.sleep(.5)
   else:raise AssertionError('Libo page did not load')
   monitor('sendkey ctrl-a');monitor('sendkey ctrl-v')
   target=d/'address.bin';monitor('pmemsave 0x%x 128 "%s"'%(symbol('address'),target))
   assert target.read_bytes().split(b'\0')[0]==url,target.read_bytes()
   monitor('sendkey esc');worker.join(15);assert result==[0] and not worker.is_alive(),result
   print('PASS QEMU Libo HTTP/HTTPS download, redirect, overwrite guard, ambiguous choice, 404 and clipboard from Lunsole to URL',flush=True)
   g.close();m.close()
  finally:
   vm.terminate()
   try:vm.wait(timeout=5)
   except subprocess.TimeoutExpired:vm.kill();vm.wait()
   tls.shutdown();tls.server_close()
finally:server.shutdown();server.server_close()
