import os,shlex,shutil,socket,ssl,struct,subprocess,tempfile,threading,time
from http.server import BaseHTTPRequestHandler,ThreadingHTTPServer
from pathlib import Path
root=Path(__file__).resolve().parent.parent
helper=(root/'tools/check_tls12_guest_probe.py').read_text();ctx={'__file__':str(root/'tools/check_tls12_guest_probe.py')};exec(helper[:helper.index('\ndef server(')],ctx)
requests=[]
class Handler(BaseHTTPRequestHandler):
 def do_GET(self):
  requests.append(self.path)
  fixtures={'/p0':('alpha.png','baseline.jpg'),'/p1':('progressive.jpg','lossy.webp'),'/p2':('lossless.webp','image.bmp')}
  if self.path in fixtures:
   a,b=fixtures[self.path];body=('<html><body><p>TEST</p><img src="/'+a+'"><img src="/'+b+'"></body></html>').encode()
  else:
   name=self.path.split('/')[-1];body=(root/'tools/fixtures/images'/name).read_bytes()
  self.send_response(200);self.send_header('Content-Length',str(len(body)));self.end_headers();self.wfile.write(body)
 def log_message(self,*args):pass
class Server(ThreadingHTTPServer):
 def shutdown_request(self,request):
  if isinstance(request,ssl.SSLSocket):
   try:request.unwrap().close()
   except (OSError,ssl.SSLError):pass
  else:super().shutdown_request(request)
tls=os.environ.get('LIBO_CSS_TEST_TLS')=='1';certstore=tempfile.TemporaryDirectory(prefix='lumo-css-cert-') if tls else None
server=Server(('127.0.0.1',0),Handler)
if tls:
 certdir=Path(certstore.name);ca=certdir/'ca.pem';cakey=certdir/'ca.key';cert=certdir/'server.pem';key=certdir/'server.key';csr=certdir/'server.csr';ext=certdir/'leaf.ext'
 subprocess.run(['openssl','req','-x509','-newkey','rsa:2048','-nodes','-keyout',str(cakey),'-out',str(ca),'-days','2','-subj','/CN=Temporary Libo CA','-addext','basicConstraints=critical,CA:TRUE','-addext','keyUsage=critical,keyCertSign,cRLSign'],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
 subprocess.run(['openssl','req','-new','-newkey','rsa:2048','-nodes','-keyout',str(key),'-out',str(csr),'-subj','/CN=test.invalid'],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
 ext.write_text('basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\nextendedKeyUsage=serverAuth\nsubjectAltName=DNS:test.invalid\n')
 subprocess.run(['openssl','x509','-req','-in',str(csr),'-CA',str(ca),'-CAkey',str(cakey),'-CAcreateserial','-out',str(cert),'-days','2','-sha256','-extfile',str(ext)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
 subprocess.run(['openssl','x509','-in',str(ca),'-outform','DER','-out',str(certdir/'ca.der')],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
 sslctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);sslctx.minimum_version=sslctx.maximum_version=ssl.TLSVersion.TLSv1_2
 sslctx.options|=ssl.OP_NO_TICKET;sslctx.set_ciphers('ECDHE-RSA-AES128-GCM-SHA256');sslctx.load_cert_chain(str(cert),str(key));server.socket=sslctx.wrap_socket(server.socket,server_side=True)
threading.Thread(target=server.serve_forever,daemon=True).start()
try:
 with tempfile.TemporaryDirectory(prefix='lumo-css-qemu-') as td:
  d=Path(td);src=d/'project';fake=d/'fake';fake.mkdir()
  def ignore(path,names):return {n for n in names if Path(n).suffix.lower() in {'.img','.o','.elf','.bin','.lxe','.pcap','.pyc'} or n=='__pycache__'}
  shutil.copytree(root,src,ignore=ignore)
  p=src/'apps/libo.c';s=p.read_text();url=('https://test.invalid:%d/' if tls else 'http://10.0.2.2:%d/')%server.server_port
  if tls:
   net=src/'net/net.c';content=net.read_text();needle='static int32_t dns_resolve(const char *host, uint32_t *result)\n{';assert needle in content
   net.write_text(content.replace(needle,needle+'\n    (void)host; *result=0x0a000202U; return NET_OK;'))
   dn,modulus,exponent=ctx['anchor_parts']((Path(certstore.name)/'ca.der').read_bytes())
   body='#include "bearssl.h"\n'+ctx['array_c']('dn',dn)+ctx['array_c']('modulus',modulus)+ctx['array_c']('exponent',exponent)
   body+='const br_x509_trust_anchor lumo_x509_anchors[1] = {{{(unsigned char *)dn,sizeof dn},BR_X509_TA_CA,{BR_KEYTYPE_RSA,{.rsa={(unsigned char *)modulus,sizeof modulus,(unsigned char *)exponent,sizeof exponent}}}}};\nconst uint32_t lumo_x509_anchor_count = 1;\n'
   (src/'net/test_anchor.c').write_text(body);build=src/'run.sh';script=build.read_text();assert '-c net/x509_anchor.c -o x509_anchor.o' in script
   build.write_text(script.replace('-c net/x509_anchor.c -o x509_anchor.o','-c net/test_anchor.c -o x509_anchor.o'))
  s=s.replace('copy_text(address, sizeof(address), "example.com");\n    address_length = 11;','copy_text(address, sizeof(address), argument);\n    address_length = 0; while(address[address_length]) address_length++;');p.write_text(s)
  (fake/'qemu-system-i386').write_text('#!/bin/sh\nexit 0\n');(fake/'qemu-system-i386').chmod(0o755)
  env=os.environ.copy();env['PATH']=str(fake)+os.pathsep+env['PATH'];subprocess.run(['sh','run.sh'],cwd=src,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,check=True,timeout=120)
  assert (src/'kernel.bin').stat().st_size<=131072
  port=ctx['free_port']();mon=d/'monitor.sock';qemu=os.environ.get('QEMU_BINARY') or shutil.which('qemu-system-i386')
  cmd=[qemu]+shlex.split(os.environ.get('QEMU_EXTRA_ARGS',''))+['-display','none','-snapshot','-m','64M','-vga','std','-rtc','base=utc','-boot','order=c','-drive','file='+str(src/'lumo.img')+',format=raw,if=ide,index=0','-drive','file='+str(src/'lumo-data.img')+',format=raw,if=ide,index=1','-drive','file='+str(src/'lumo-floppy-rng.img')+',format=raw,if=floppy','-object','rng-random,id=hostrng,filename=/dev/urandom','-device','virtio-rng-pci,rng=hostrng,disable-modern=on','-netdev','user,id=net0','-device','e1000,netdev=net0,romfile=','-gdb','tcp:127.0.0.1:%d'%port,'-monitor','unix:'+str(mon)+',server=on,wait=off']
  vm=subprocess.Popen(cmd,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
  try:
   time.sleep(16);g=ctx['Gdb'](port,src);m=socket.socket(socket.AF_UNIX);m.connect(str(mon));m.settimeout(10);m.recv(4096)
   def monitor(c):m.sendall((c+'\n').encode());time.sleep(.4);return m.recv(16384)
   name=0x1c01000;arg=0x1c01800;g.write(name,b'/Programs/libo.lxe\0')
   symbols=subprocess.check_output(['nm','-n',str(src/'libo.elf')],text=True).splitlines();sym=lambda n:next(int(x.split()[0],16) for x in symbols if x.split()[-1:]==[n])
   def memory(addr,n):
    f=d/'mem.bin';monitor('pmemsave 0x%x %d "%s"'%(addr,n,f));return f.read_bytes()
   for page in ['/p0','/p1','/p2']:
    g.write(arg,('http://10.0.2.2:%d'%server.server_port+page).encode()+b'\0');result=[]
    def guest():
     try:result.append(g.call('program_run_with_argument',[name,arg]))
     except Exception as e:result.append(e)
    worker=threading.Thread(target=guest);worker.start();expected={'/p0':'baseline.jpg','/p1':'lossy.webp','/p2':'image.bmp'}[page];deadline=time.monotonic()+40
    while '/'+expected not in requests and time.monotonic()<deadline:time.sleep(.25)
    assert '/'+expected in requests,requests
    time.sleep(3);arr=memory(sym('images'),296)
    assert struct.unpack_from('<HH',arr,130)==(123,97),(page,arr[:148].hex())
    assert arr[145:147]==b'\x01\x01',(page,arr[145:147])
    assert struct.unpack_from('<HH',arr,148+130)==(123,97),(page,arr[148:].hex())
    assert arr[148+145:148+147]==b'\x01\x01',(page,arr[148+145:148+147])
    if page=='/p0':
     assert memory(0x03500000+(50*123+50)*4,4)==bytes([100,100,100,100])
     assert memory(0x03600000+(50*123+50)*4,4)[3]==255
    shot=d/'page.ppm';monitor('screendump '+str(shot));assert shot.stat().st_size>1024*768*3
    monitor('sendkey esc');worker.join(15);assert not worker.is_alive() and result==[0],(page,result)
   g.close();m.close();print('PASS QEMU Libo decodes two images per page: PNG, JPEG baseline/progressive, WebP lossy/lossless, BMP')
  finally:
   vm.terminate()
   try:vm.wait(timeout=5)
   except subprocess.TimeoutExpired:vm.kill();vm.wait()
finally:
 server.shutdown();server.server_close()
 if certstore:certstore.cleanup()
