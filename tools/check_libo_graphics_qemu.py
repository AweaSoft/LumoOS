import os
import shutil
import socket
import subprocess
import tempfile
import threading
import struct
import ssl
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT=Path(__file__).resolve().parent.parent
helper=(ROOT/'tools/check_tls12_guest_probe.py').read_text()
context={'__file__':str(ROOT/'tools/check_tls12_guest_probe.py')}
exec(helper[:helper.index('\ndef server(')],context)
requests=[]
class Handler(BaseHTTPRequestHandler):
 def do_GET(self):
  requests.append(self.path)
  if self.path in ('/image.bmp','/second.bmp'):
   w,h=16,12;stride=(w*3+3)&~3
   pixels=bytearray(stride*h)
   for y in range(h):
    for x in range(w):
     color=(0,0,255) if self.path=='/image.bmp' else (255,0,0)
     pos=y*stride+x*3;pixels[pos:pos+3]=bytes(color)
   content=b'BM'+struct.pack('<IHHI',54+len(pixels),0,0,54)+struct.pack('<IiiHHIIiiII',40,w,h,1,24,0,len(pixels),0,0,0,0)+pixels
  else:
   content='<html><body><h1>Привет, Мир!</h1><p>Normal <strong>bold</strong> and <a href="/next">Blue Link</a></p><h2>Второй заголовок</h2><p>Words should wrap naturally inside the page layout.</p><img src="/image.bmp"><img src="/second.bmp"></body></html>'.encode('utf-8')
  self.send_response(200);self.send_header('Content-Length',str(len(content)));self.end_headers();self.wfile.write(content)
 def log_message(self,*args):pass
tls_error=os.environ.get('LIBO_TEST_TLS_ERROR')=='1'
tls_good=os.environ.get('LIBO_TEST_TLS_GOOD')=='1'
public_http=os.environ.get('LIBO_TEST_PUBLIC_HTTP')=='1'
public=os.environ.get('LIBO_TEST_PUBLIC')=='1' or public_http
assert sum((tls_error,tls_good,public))<=1
certstore=tempfile.TemporaryDirectory(prefix='lumo-libo-cert-') if (tls_error or tls_good) else None
class Server(ThreadingHTTPServer):
 def shutdown_request(self,request):
  if isinstance(request,ssl.SSLSocket):
   try:request.unwrap().close()
   except (OSError,ssl.SSLError):pass
  else:super().shutdown_request(request)
http=Server(('127.0.0.1',0),Handler)
if tls_error or tls_good:
 cert=Path(certstore.name)/'server.pem';key=Path(certstore.name)/'server.key'
 if tls_error:
  subprocess.run(['openssl','req','-x509','-newkey','rsa:2048','-nodes','-keyout',str(key),'-out',str(cert),'-days','1','-subj','/CN=test.invalid','-addext','subjectAltName=DNS:test.invalid'],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
 else:
  ca=Path(certstore.name)/'ca.pem';cakey=Path(certstore.name)/'ca.key';csr=Path(certstore.name)/'server.csr';ext=Path(certstore.name)/'leaf.ext'
  subprocess.run(['openssl','req','-x509','-newkey','rsa:2048','-nodes','-keyout',str(cakey),'-out',str(ca),'-days','2','-subj','/CN=Temporary Libo CA','-addext','basicConstraints=critical,CA:TRUE','-addext','keyUsage=critical,keyCertSign,cRLSign'],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
  subprocess.run(['openssl','req','-new','-newkey','rsa:2048','-nodes','-keyout',str(key),'-out',str(csr),'-subj','/CN=test.invalid'],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
  ext.write_text('basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\nextendedKeyUsage=serverAuth\nsubjectAltName=DNS:test.invalid\n')
  subprocess.run(['openssl','x509','-req','-in',str(csr),'-CA',str(ca),'-CAkey',str(cakey),'-CAcreateserial','-out',str(cert),'-days','2','-sha256','-extfile',str(ext)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
  subprocess.run(['openssl','x509','-in',str(ca),'-outform','DER','-out',str(Path(certstore.name)/'ca.der')],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
 server_context=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);server_context.minimum_version=server_context.maximum_version=ssl.TLSVersion.TLSv1_2
 server_context.options|=ssl.OP_NO_TICKET;server_context.set_ciphers('ECDHE-RSA-AES128-GCM-SHA256')
 server_context.load_cert_chain(str(cert),str(key));http.socket=server_context.wrap_socket(http.socket,server_side=True)
threading.Thread(target=http.serve_forever,daemon=True).start()
try:
 with tempfile.TemporaryDirectory(prefix='lumo-libo-qemu-') as directory:
  d=Path(directory);src=d/'project';fake=d/'fake';fake.mkdir()
  def ignore(path,names):return {x for x in names if Path(x).suffix.lower() in {'.img','.o','.elf','.bin','.lxe','.pcap','.pyc'} or x=='__pycache__'}
  shutil.copytree(ROOT,src,ignore=ignore)
  p=src/'apps/libo.c';s=p.read_text();url=('http://aweasoft-server.netlify.app/' if public_http else 'https://aweasoft-server.netlify.app/') if public else ('https://test.invalid:%d/' if (tls_error or tls_good) else 'http://10.0.2.2:%d/')%http.server_port
  if tls_error or tls_good:
   net=src/'net/net.c';content=net.read_text();needle='static int32_t dns_resolve(const char *host, uint32_t *result)\n{';assert needle in content
   net.write_text(content.replace(needle,needle+'\n    (void)host; *result=0x0a000202U; return NET_OK;'))
  if tls_good:
   dn,modulus,exponent=context['anchor_parts']((Path(certstore.name)/'ca.der').read_bytes())
   body='#include "bearssl.h"\n'+context['array_c']('dn',dn)+context['array_c']('modulus',modulus)+context['array_c']('exponent',exponent)
   body+='const br_x509_trust_anchor lumo_x509_anchors[1] = {{{(unsigned char *)dn,sizeof dn},BR_X509_TA_CA,{BR_KEYTYPE_RSA,{.rsa={(unsigned char *)modulus,sizeof modulus,(unsigned char *)exponent,sizeof exponent}}}}};\nconst uint32_t lumo_x509_anchor_count = 1;\n'
   (src/'net/test_anchor.c').write_text(body)
   build=src/'run.sh';script=build.read_text();assert '-c net/x509_anchor.c -o x509_anchor.o' in script
   build.write_text(script.replace('-c net/x509_anchor.c -o x509_anchor.o','-c net/test_anchor.c -o x509_anchor.o'))
  s=s.replace('copy_text(address, sizeof(address), "example.com");','copy_text(address, sizeof(address), "%s");'%url).replace('address_length = 11;','address_length = %d;'%len(url));p.write_text(s)
  (fake/'qemu-system-i386').write_text('#!/bin/sh\nexit 0\n');(fake/'qemu-system-i386').chmod(0o755)
  env=os.environ.copy();env['PATH']=str(fake)+os.pathsep+env.get('PATH','');env['LD_LIBRARY_PATH']=os.environ.get('LD_LIBRARY_PATH','')
  subprocess.run(['sh','run.sh'],cwd=src,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,check=True,timeout=120)
  size=(src/'kernel.bin').stat().st_size
  assert size<=131072,size
  port=context['free_port']();mon=d/'monitor.sock';qemu=os.environ.get('QEMU_BINARY') or shutil.which('qemu-system-i386')
  import shlex
  command=[qemu]+shlex.split(os.environ.get('QEMU_EXTRA_ARGS',''))+['-display','none','-m','64M','-vga','std','-rtc','base=utc','-boot','order=c','-drive','file='+str(src/'lumo.img')+',format=raw,if=ide,index=0','-drive','file='+str(src/'lumo-data.img')+',format=raw,if=ide,index=1','-object','rng-random,id=hostrng,filename=/dev/urandom','-device','virtio-rng-pci,rng=hostrng,disable-modern=on','-netdev','user,id=net0','-device','e1000,netdev=net0,romfile=','-gdb','tcp:127.0.0.1:%d'%port,'-monitor','unix:'+str(mon)+',server=on,wait=off']
  vm=subprocess.Popen(command,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
  try:
   time.sleep(15);assert vm.poll() is None
   g=context['Gdb'](port,src);m=socket.socket(socket.AF_UNIX);m.connect(str(mon));m.settimeout(10);m.recv(4096)
   name=0x1c01000;data=0x1c02000;b=(src/'libo.lxe').read_bytes();g.write(name,b'LIBO.LXE\0');assert g.call('fs_create',[name])==0
   g.write(data,b);assert g.call('fs_write',[name,data,len(b)])==0
   result=[]
   def guest():
    try:result.append(g.call('program_run',[name]))
    except Exception as exc:result.append(exc)
   worker=threading.Thread(target=guest);worker.start();time.sleep(5)
   def monitor(msg):m.sendall((msg+'\n').encode());time.sleep(.5);return m.recv(16384)
   shot=d/'libo-stage-screenshot.ppm';monitor('screendump '+str(shot))
   if public:
    symbols=subprocess.check_output(['nm','-n',str(src/'libo.elf')],text=True).splitlines()
    def symbol(name):return next(int(line.split()[0],16) for line in symbols if line.split()[-1:] == [name])
    memory=d/'public-text.bin';monitor('pmemsave 0x%x 200 "%s"'%(symbol('text'),memory))
    assert memory.read_bytes().startswith(bytes([0x8f,0xb0,0xa8,0xa2,0xa5,0xb2,44,32,0x92,0xa0,0xa3,0xa8,0xb0,33])),memory.read_bytes()
    stat=d/'public-status.bin';monitor('pmemsave 0x%x 59 "%s"'%(symbol('status'),stat))
    assert b'200' in stat.read_bytes(),stat.read_bytes()
    if public_http:
     addr=d/'public-address.bin';monitor('pmemsave 0x%x 128 "%s"'%(symbol('address'),addr))
     assert addr.read_bytes().split(b'\0')[0]==b'https://aweasoft-server.netlify.app/',addr.read_bytes()
    if os.environ.get('LIBO_TEST_SCREENSHOT'):shutil.copyfile(shot,os.environ['LIBO_TEST_SCREENSHOT'])
   elif tls_error:
    symbols=subprocess.check_output(['nm','-n',str(src/'libo.elf')],text=True).splitlines()
    status_addr=next(int(line.split()[0],16) for line in symbols if line.split()[-1:] == ['status'])
    memory=d/'status.bin';monitor('pmemsave 0x%x 59 "%s"'%(status_addr,memory))
    assert b'TLS verification or connection failed' in memory.read_bytes(),memory.read_bytes()
    assert not requests,('unexpected application request after bad certificate',requests)
   else:
    assert '/' in requests and '/image.bmp' in requests and '/second.bmp' in requests,requests
    pixels=shot.read_bytes();assert pixels.count(b'\xff\x00\x00')>=100 and pixels.count(b'\x00\x00\xff')>=100,'BMP colors not rendered'
    symbols=subprocess.check_output(['nm','-n',str(src/'libo.elf')],text=True).splitlines()
    text_addr=next(int(line.split()[0],16) for line in symbols if line.split()[-1:] == ['text'])
    memory=d/'text.bin';monitor('pmemsave 0x%x 32 "%s"'%(text_addr,memory))
    assert memory.read_bytes().startswith(bytes([0x8f,0xb0,0xa8,0xa2,0xa5,0xb2,44,32,0x8c,0xa8,0xb0,33])),memory.read_bytes()
    magic,dimensions,maximum,raw=pixels.split(b'\n',3);assert magic==b'P6' and dimensions==b'1024 768' and maximum==b'255'
    def pixel(x,y):return raw[(y*1024+x)*3:(y*1024+x)*3+3]
    assert pixel(153,176)==bytes.fromhex('132218') and pixel(159,179)==bytes.fromhex('fffdf0'),'Cyrillic heading not rendered as П'
    monitor('mouse_move -120 -120');monitor('mouse_move -20 -30');monitor('mouse_button 1');monitor('mouse_button 0');time.sleep(3)
    assert '/next' in requests,('link click did not navigate',requests)
   monitor('sendkey esc');worker.join(20);assert not worker.is_alive() and result==[0],result
   m.close();g.close();print((('PASS QEMU Libo follows public Netlify HTTP 301 to HTTPS and renders Cyrillic' if public_http else 'PASS QEMU Libo production roots load public Netlify HTTPS page and parse Cyrillic') if public else ('PASS QEMU Libo reports untrusted TLS certificate and sends no HTTP request' if tls_error else ('PASS QEMU Libo HTTPS with temporary CA, two TLS BMP images, Cyrillic and link click' if tls_good else 'PASS QEMU Libo HTTP loads Cyrillic HTML, renders two BMP images and follows link')))+'; kernel %d bytes'%size,flush=True)
  finally:
   vm.terminate()
   try:vm.wait(timeout=5)
   except subprocess.TimeoutExpired:vm.kill();vm.wait()
finally:
 http.shutdown();http.server_close()
 if certstore:certstore.cleanup()
