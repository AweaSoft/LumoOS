import os
import shutil
import socket
import ssl
import struct
import subprocess
import sys
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
helper = (ROOT / 'tools/check_tls12_guest_probe.py').read_text()
context = {'__file__': str(ROOT / 'tools/check_tls12_guest_probe.py')}
exec(helper[:helper.index('\ndef server(')], context)
old_kernel = '--old-kernel' in sys.argv
old_root = ROOT.parent / 'LumoOS-Libo-Unicode-WIP'
requests = []
ports = {}

class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        path = self.path
        requests.append((self.server.kind, path))
        status = 200
        headers = []
        body = b'<html><body>REDIRECT FINAL</body></html>'
        if path == '/start': status, headers, body = 301, [('Location', '/dir/first')], b''
        elif path == '/dir/first': status, headers, body = 302, [('lOcAtIoN', '../final?q=ok#ignored')], b''
        elif path == '/absolute': status, headers, body = 301, [('Location', 'http://10.0.2.2:%d/final' % ports['http'])], b''
        elif path == '/scheme': status, headers, body = 302, [('Location', '//10.0.2.2:%d/final' % ports['http'])], b''
        elif path == '/loop-a': status, headers, body = 301, [('Location', '/loop-b')], b''
        elif path == '/loop-b': status, headers, body = 302, [('Location', '/loop-a')], b''
        elif path.startswith('/limit'):
            step = int(path[6:]);status, headers, body = 301, [('Location', '/limit%d' % (step + 1))], b''
        elif path == '/missing': status, body = 302, b''
        elif path == '/duplicate': status, headers, body = 302, [('Location','/never'),('Location','/never')], b''
        elif path == '/bad-scheme': status, headers, body = 301, [('Location','javascript:alert(1)')], b''
        elif path == '/long': status, headers, body = 301, [('Location','/'+'x'*140)], b''
        elif path == '/upgrade': status, headers, body = 301, [('Location','https://test.invalid:%d/tls-final' % ports['tls'])], b''
        elif path == '/downgrade': status, headers, body = 302, [('Location','http://10.0.2.2:%d/never' % ports['http'])], b''
        elif path == '/badcert': status, headers, body = 301, [('Location','https://bad.invalid:%d/never' % ports['bad'])], b''
        elif path == '/noalert': status, headers, body = 301, [('Location','/never')], b''
        elif path == '/truncated': status, headers, body = 301, [('Location','/never')], b'A'*65535
        elif path == '/image-page': body = b'<html><body>IMAGE<img src="/img-start"></body></html>'
        elif path == '/img-start': status, headers, body = 302, [('Location','/img-final')], b''
        elif path == '/img-final':
            w,h=4,4; stride=12; pixels=bytes([0,0,255])*w*h
            body=b'BM'+struct.pack('<IHHI',54+len(pixels),0,0,54)+struct.pack('<IiiHHIIiiII',40,w,h,1,24,0,len(pixels),0,0,0,0)+pixels
        elif path == '/unsupported': status, headers, body = 307, [('Location','/never')], b'<p>UNSUPPORTED</p>'
        self.send_response(status)
        for key,value in headers:self.send_header(key,value)
        self.send_header('Content-Length',str(len(body)))
        self.send_header('Connection','close')
        self.end_headers()
        if body:self.wfile.write(body)
        if path == '/noalert' and isinstance(self.connection,ssl.SSLSocket):
            self.wfile.flush();fd=self.connection.detach();os.close(fd)
    def log_message(self,*args):pass

class Server(ThreadingHTTPServer):
    def shutdown_request(self, request):
        if isinstance(request,ssl.SSLSocket):
            try:request.unwrap().close()
            except (OSError,ssl.SSLError,ValueError):pass
        else:super().shutdown_request(request)

def create_tls(d):
    ca=d/'ca.pem'; cakey=d/'ca.key'; csr=d/'server.csr'; key=d/'server.key'; cert=d/'server.pem'; ext=d/'leaf.ext'
    def run(*args):subprocess.run(args,check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    run('openssl','req','-x509','-newkey','rsa:2048','-nodes','-keyout',str(cakey),'-out',str(ca),'-days','2','-subj','/CN=Redirect Test CA','-addext','basicConstraints=critical,CA:TRUE','-addext','keyUsage=critical,keyCertSign,cRLSign')
    run('openssl','req','-new','-newkey','rsa:2048','-nodes','-keyout',str(key),'-out',str(csr),'-subj','/CN=test.invalid')
    ext.write_text('basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\nextendedKeyUsage=serverAuth\nsubjectAltName=DNS:test.invalid\n')
    run('openssl','x509','-req','-in',str(csr),'-CA',str(ca),'-CAkey',str(cakey),'-CAcreateserial','-out',str(cert),'-days','2','-sha256','-extfile',str(ext))
    run('openssl','x509','-in',str(ca),'-outform','DER','-out',str(d/'ca.der'))
    badkey=d/'bad.key'; badcert=d/'bad.pem'
    run('openssl','req','-x509','-newkey','rsa:2048','-nodes','-keyout',str(badkey),'-out',str(badcert),'-days','2','-subj','/CN=bad.invalid','-addext','subjectAltName=DNS:bad.invalid')
    return (cert,key),(badcert,badkey)

def serve(kind, certkey=None):
    server=Server(('127.0.0.1',0),Handler); server.kind=kind; ports[kind]=server.server_port
    if certkey:
        ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);ctx.minimum_version=ctx.maximum_version=ssl.TLSVersion.TLSv1_2
        ctx.options|=ssl.OP_NO_TICKET;ctx.set_ciphers('ECDHE-RSA-AES128-GCM-SHA256');ctx.load_cert_chain(*map(str,certkey))
        server.socket=ctx.wrap_socket(server.socket,server_side=True)
    threading.Thread(target=server.serve_forever,daemon=True).start();return server

with tempfile.TemporaryDirectory(prefix='lumo-redirect-qemu-') as directory:
    d=Path(directory); cert, badcert = create_tls(d)
    servers=[serve('http'),serve('tls',cert),serve('bad',badcert)]
    vm=None;g=None;m=None
    try:
        src=d/'project';fake=d/'fake';fake.mkdir()
        def ignore(path,names):return {n for n in names if Path(n).suffix.lower() in {'.img','.o','.elf','.bin','.lxe','.pcap','.pyc'} or n=='__pycache__'}
        shutil.copytree(ROOT,src,ignore=ignore)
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
        size=(src/'kernel.bin').stat().st_size;assert size<=131072
        port=context['free_port']();mon=d/'monitor.sock';qemu=os.environ.get('QEMU_BINARY') or shutil.which('qemu-system-i386')
        import shlex
        boot=old_root if old_kernel else src
        command=[qemu]+shlex.split(os.environ.get('QEMU_EXTRA_ARGS',''))+['-display','none','-snapshot','-m','64M','-vga','std','-rtc','base=utc','-boot','order=c','-drive','file='+str(boot/'lumo.img')+',format=raw,if=ide,index=0','-drive','file='+str(boot/'lumo-data.img')+',format=raw,if=ide,index=1','-object','rng-random,id=hostrng,filename=/dev/urandom','-device','virtio-rng-pci,rng=hostrng,disable-modern=on','-netdev','user,id=net0','-device','e1000,netdev=net0,romfile=','-gdb','tcp:127.0.0.1:%d'%port,'-monitor','unix:'+str(mon)+',server=on,wait=off']
        vm=subprocess.Popen(command,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE);time.sleep(15);assert vm.poll() is None
        g=context['Gdb'](port,boot);m=socket.socket(socket.AF_UNIX);m.connect(str(mon));m.settimeout(10);m.recv(4096)
        symbols=subprocess.check_output(['nm','-n',str(src/'libo.elf')],text=True).splitlines()
        def symbol(name):return next(int(line.split()[0],16) for line in symbols if line.split()[-1:] == [name])
        def monitor(cmd):m.sendall((cmd+'\n').encode());time.sleep(.2);return m.recv(16384)
        def memory(name,length):
            dest=d/(name+'.bin');monitor('pmemsave 0x%x %d "%s"'%(symbol(name),length,dest));return dest.read_bytes().split(b'\0')[0]
        name=0x1c01000;data=0x1c02000;argument=0x1c01800;b=(src/'libo.lxe').read_bytes()
        g.write(name,b'LIBO.LXE\0');assert g.call('fs_create',[name])==0;g.write(data,b);assert g.call('fs_write',[name,data,len(b)])==0
        base='http://10.0.2.2:%d'%ports['http'];tls='https://test.invalid:%d'%ports['tls']
        cases=[
          ('chain',base+'/start',[('http','/start'),('http','/dir/first'),('http','/final?q=ok')],b'200',base+'/final?q=ok'),
          ('absolute',base+'/absolute',[('http','/absolute'),('http','/final')],b'200',base+'/final'),
          ('scheme-relative',base+'/scheme',[('http','/scheme'),('http','/final')],b'200',base+'/final'),
          ('loop',base+'/loop-a',[('http','/loop-a'),('http','/loop-b')],b'Redirect loop',None),
          ('limit',base+'/limit0',[('http','/limit%d'%i) for i in range(6)],b'Redirect loop',None),
          ('missing',base+'/missing',[('http','/missing')],b'Invalid or missing redirect',None),
          ('duplicate',base+'/duplicate',[('http','/duplicate')],b'Invalid or missing redirect',None),
          ('bad-scheme',base+'/bad-scheme',[('http','/bad-scheme')],b'Invalid or missing redirect',None),
          ('overlong',base+'/long',[('http','/long')],b'Invalid or missing redirect',None),
          ('upgrade',base+'/upgrade',[('http','/upgrade'),('tls','/tls-final')],b'200',tls+'/tls-final'),
          ('downgrade',tls+'/downgrade',[('tls','/downgrade')],b'Blocked HTTPS to HTTP redirect',None),
          ('badcert',base+'/badcert',[('http','/badcert')],b'TLS verification or connection failed',None),
          ('no-close-notify',tls+'/noalert',[('tls','/noalert')],b'TLS verification or connection failed',None),
          ('truncated-body',base+'/truncated',[('http','/truncated')],b'Invalid or missing redirect',None),
          ('image',base+'/image-page',[('http','/image-page'),('http','/img-start'),('http','/img-final')],b'200',base+'/image-page'),
          ('307-not-followed',base+'/unsupported',[('http','/unsupported')],b'307',None),
        ]
        if old_kernel:cases=[('old-kernel',base+'/start',[('http','/start')],b'Update kernel to enable redirects',None)]
        for label,url,expected,status,final in cases:
            requests.clear();g.write(argument,url.encode()+b'\0');out=[]
            def guest():
                try:out.append(g.call('program_run_with_argument',[name,argument]))
                except Exception as exc:out.append(exc)
            worker=threading.Thread(target=guest);worker.start()
            deadline=time.monotonic()+15
            while time.monotonic()<deadline and len(requests)<len(expected):time.sleep(.1)
            time.sleep(1.2)
            actual_status=memory('status',59);actual_address=memory('address',128)
            assert requests==expected,(label,requests,expected,actual_status)
            assert status in actual_status,(label,actual_status,status)
            if final:assert actual_address.decode()==final,(label,actual_address,final)
            if label=='chain':assert memory('text',32).startswith(b'REDIRECT FINAL')
            if label=='image':
                shot=d/'image.ppm';monitor('screendump '+str(shot));assert shot.read_bytes().count(b'\xff\x00\x00')>=50
            monitor('sendkey esc');worker.join(10);assert not worker.is_alive() and out==[0],(label,out)
            print('PASS QEMU redirect',label,flush=True)
        if g:g.close();g=None
        if m:m.close();m=None
    finally:
        if vm:
            vm.terminate()
            try:vm.wait(timeout=5)
            except subprocess.TimeoutExpired:vm.kill();vm.wait()
        for server in servers:server.shutdown();server.server_close()
