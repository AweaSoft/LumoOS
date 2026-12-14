import os
from pathlib import Path
import shlex
import shutil
import socket
import struct
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parent.parent

def run(*args, cwd=None, env=None):
    return subprocess.run(args, cwd=cwd, env=env, check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)

def item(data, start=0):
    tag=data[start]; pos=start+1; length=data[pos]; pos+=1
    if length & 128:
        size=length & 127; length=int.from_bytes(data[pos:pos+size], 'big'); pos+=size
    end=pos+length
    assert end<=len(data)
    return tag,data[pos:end],end,data[start:end]

def anchor_parts(cert):
    tag,outer,end,raw=item(cert); assert tag==0x30 and end==len(cert)
    tag,tbs,end,raw=item(outer); assert tag==0x30
    parts=[];pos=0
    while pos<len(tbs):
        tag,body,end,raw=item(tbs,pos);parts.append((tag,body,raw));pos=end
    if parts[0][0]==0xa0: parts=parts[1:]
    subject=parts[4][2];spki=parts[5][1]
    tag,alg,end,raw=item(spki);tag,bits,end,raw=item(spki,end)
    tag,rsa,end,raw=item(bits[1:]);tag,modulus,end,raw=item(rsa)
    tag,exponent,end,raw=item(rsa,end)
    return subject,modulus.lstrip(b'\0'),exponent.lstrip(b'\0')

def array_c(name,data):
    return 'static const unsigned char '+name+'[] = {'+','.join(str(x) for x in data)+'};\n'

def free_port():
    with socket.socket() as s:
        s.bind(('127.0.0.1',0));return s.getsockname()[1]

class Gdb:
    def __init__(self, port, directory):
        self.symbols={}
        for line in run('nm','-n',str(directory/'kernel.elf')).stdout.decode().splitlines():
            p=line.split()
            if len(p)==3:self.symbols[p[2]]=int(p[0],16)
        self.sock=socket.create_connection(('127.0.0.1',port),timeout=10);self.sock.settimeout(90)
        self.req('?');self.original=self.req('g');self.raw=bytearray.fromhex(self.original)
    def packet(self):
        while True:
            c=self.sock.recv(1)
            if c==b'$':break
            if not c:raise EOFError('GDB disconnected')
        data=b''
        while True:
            c=self.sock.recv(1)
            if c==b'#':break
            if not c:raise EOFError('GDB disconnected')
            data+=c
        check=self.sock.recv(2)
        if int(check,16)!=sum(data)%256:raise ValueError('GDB checksum')
        self.sock.sendall(b'+');return data.decode()
    def req(self,text):
        data=text.encode();self.sock.sendall(b'$'+data+b'#'+('%02x'%(sum(data)%256)).encode())
        ack=self.sock.recv(1)
        if ack!=b'+':raise RuntimeError(('GDB ack',ack,text[:80]))
        return self.packet()
    def write(self,address,data):
        for i in range(0,len(data),512):
            part=data[i:i+512];assert self.req('M%x,%x:%s'%(address+i,len(part),part.hex()))=='OK'
    def read(self,address,length):
        result=b''
        for i in range(0,length,512):result+=bytes.fromhex(self.req('m%x,%x'%(address+i,min(512,length-i))))
        return result
    def call(self,name,args):
        stack=0x1c0fff0;trap=0x1c00000
        self.write(trap,b'\x90');assert self.req('Z0,1c00000,1')=='OK'
        self.write(stack,struct.pack('<'+'I'*(len(args)+1),trap,*args))
        self.raw=bytearray.fromhex(self.original)
        def reg(i,n):self.raw[4*i:4*i+4]=struct.pack('<I',n)
        reg(4,stack);reg(8,self.symbols[name]);flags=struct.unpack_from('<I',self.raw,36)[0];reg(9,flags|0x200)
        assert self.req('G'+self.raw.hex())=='OK'
        stop=self.req('c');assert stop.startswith(('T05','S05')),stop
        value=struct.unpack_from('<i',bytes.fromhex(self.req('g')),0)[0]
        assert self.req('z0,1c00000,1')=='OK'
        return value
    def close(self):
        assert self.req('G'+self.original)=='OK';self.req('D');self.sock.close()

def server(td,algo,port,untrusted=False):
    cipher='ECDHE-RSA-AES128-GCM-SHA256' if algo=='rsa' else 'ECDHE-ECDSA-AES128-GCM-SHA256'
    cert=td/('untrusted.pem' if untrusted else algo+'.pem')
    return subprocess.Popen(['openssl','s_server','-accept','127.0.0.1:%d'%port,'-cert',str(cert),'-key',str(td/(algo+'.key')),'-tls1_2','-cipher',cipher,'-no_ticket','-groups','X25519','-www','-quiet'],stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)

class Proxy:
    def __init__(self, listen_port, upstream_port, mode):
        import threading
        self.mode=mode;self.changed=False;self.failure=None
        self.listener=socket.socket();self.listener.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1)
        self.listener.bind(('127.0.0.1',listen_port));self.listener.listen(1);self.listener.settimeout(15)
        self.thread=threading.Thread(target=self.work,args=(upstream_port,),daemon=True);self.thread.start()
    def work(self,port):
        import select
        try:
            client,_=self.listener.accept();upstream=socket.create_connection(('127.0.0.1',port),timeout=5)
            client.settimeout(10);upstream.settimeout(10);pending=b'';encrypted=False
            with client,upstream:
                while True:
                    ready,_,_=select.select([client,upstream],[],[],15)
                    if not ready:break
                    if client in ready:
                        data=client.recv(16384)
                        if not data:break
                        upstream.sendall(data)
                    if upstream in ready:
                        data=upstream.recv(16384)
                        if not data:break
                        pending+=data
                        while len(pending)>=5:
                            length=int.from_bytes(pending[3:5],'big')
                            if len(pending)<length+5:break
                            rec=bytearray(pending[:length+5]);pending=pending[length+5:]
                            if rec[0]==20:
                                encrypted=True
                                if self.mode=='badccs' and not self.changed:
                                    rec[-1]=0;self.changed=True
                            elif rec[0]==22 and encrypted and self.mode=='badtag' and not self.changed:
                                rec[-1]^=1;self.changed=True
                            elif rec[0]==22 and not encrypted and self.mode in ('badsig','badcert') and not self.changed:
                                pos=5
                                while pos+4<=len(rec):
                                    size=4+int.from_bytes(rec[pos+1:pos+4],'big')
                                    if pos+size>len(rec):break
                                    if rec[pos]==(12 if self.mode=='badsig' else 11):
                                        rec[pos+size-1]^=1;self.changed=True;break
                                    pos+=size
                            if self.mode=='appbadtag' and rec[0]==23 and encrypted and not self.changed:
                                rec[-1]^=1;self.changed=True
                            if self.mode=='alertbadtag' and rec[0]==21 and encrypted and not self.changed:
                                rec[-1]^=1;self.changed=True
                            if self.mode=='apptruncate' and rec[0]==23 and encrypted and not self.changed:
                                self.changed=True;client.sendall(rec[:len(rec)//2]);return
                            if self.mode=='alert' and not self.changed:
                                rec=bytearray([21,3,3,0,2,2,40]);self.changed=True
                            if self.mode=='stall' and not self.changed:
                                self.changed=True;time.sleep(6);return
                            if self.mode=='truncate' and not self.changed:
                                self.changed=True;client.sendall(rec[:max(1,len(rec)//2)]);return
                            if self.mode=='split':
                                self.changed=True
                                for pos in range(0,len(rec),23):
                                    client.sendall(rec[pos:pos+23]);time.sleep(0.001)
                            else: client.sendall(rec)
        except (ConnectionResetError,BrokenPipeError,ConnectionAbortedError,TimeoutError):
            pass
        except Exception as exc:self.failure=exc
    def close(self):
        self.listener.close();self.thread.join(timeout=5)
        if self.failure:raise self.failure

def stop(proc):
    if not proc:return
    proc.terminate()
    try:proc.wait(timeout=5)
    except subprocess.TimeoutExpired:proc.kill();proc.wait()
    if proc.stderr:proc.stderr.close()

def invoke(gdb,port,host):
    hostaddr=0x1c01000;detail=0x1c01400
    gdb.write(hostaddr,host.encode()+b'\0');gdb.write(detail,b'\xff'*4)
    result=gdb.call('tls12_probe_ipv4',[0x0a000202,port,hostaddr,detail])
    value=struct.unpack('<i',gdb.read(detail,4))[0]
    return result,value

with tempfile.TemporaryDirectory(prefix='lumo-guest-tls-') as directory:
    td=Path(directory);src=td/'project';fake=td/'fake';fake.mkdir()
    def ignore(path,names):return {x for x in names if Path(x).suffix in {'.img','.o','.elf','.bin','.lxe','.pcap','.pyc'} or x=='__pycache__'}
    shutil.copytree(ROOT,src,ignore=ignore)
    run('openssl','req','-x509','-newkey','rsa:2048','-nodes','-keyout',str(td/'ca.key'),'-out',str(td/'ca.pem'),'-sha256','-days','2','-subj','/CN=TEMPORARY Lumo test CA','-addext','basicConstraints=critical,CA:TRUE','-addext','keyUsage=critical,keyCertSign,cRLSign')
    run('openssl','x509','-in',str(td/'ca.pem'),'-outform','DER','-out',str(td/'ca.der'))
    (td/'leaf.ext').write_text('basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\nextendedKeyUsage=serverAuth\nsubjectAltName=DNS:test.invalid\n')
    for algo in ('rsa','ec'):
        if algo=='rsa':run('openssl','genpkey','-algorithm','RSA','-pkeyopt','rsa_keygen_bits:2048','-out',str(td/'rsa.key'))
        else:run('openssl','genpkey','-algorithm','EC','-pkeyopt','ec_paramgen_curve:P-256','-out',str(td/'ec.key'))
        run('openssl','req','-new','-key',str(td/(algo+'.key')),'-out',str(td/(algo+'.csr')),'-subj','/CN=test.invalid')
        run('openssl','x509','-req','-in',str(td/(algo+'.csr')),'-CA',str(td/'ca.pem'),'-CAkey',str(td/'ca.key'),'-CAcreateserial','-out',str(td/(algo+'.pem')),'-days','2','-sha256','-extfile',str(td/'leaf.ext'))
    run('openssl','req','-x509','-newkey','rsa:2048','-nodes','-keyout',str(td/'other.key'),'-out',str(td/'other.pem'),'-sha256','-days','2','-subj','/CN=Untrusted test CA','-addext','basicConstraints=critical,CA:TRUE','-addext','keyUsage=critical,keyCertSign,cRLSign')
    run('openssl','x509','-req','-in',str(td/'rsa.csr'),'-CA',str(td/'other.pem'),'-CAkey',str(td/'other.key'),'-CAcreateserial','-out',str(td/'untrusted.pem'),'-days','2','-sha256','-extfile',str(td/'leaf.ext'))
    dn,n,e=anchor_parts((td/'ca.der').read_bytes())
    body='#include "bearssl.h"\n'+array_c('dn',dn)+array_c('modulus',n)+array_c('exponent',e)
    body+='const br_x509_trust_anchor lumo_x509_anchors[1] = {{{(unsigned char *)dn,sizeof dn},BR_X509_TA_CA,{BR_KEYTYPE_RSA,{.rsa={(unsigned char *)modulus,sizeof modulus,(unsigned char *)exponent,sizeof exponent}}}}};\nconst uint32_t lumo_x509_anchor_count = 1;\n'
    (src/'net/test_anchor.c').write_text(body)
    # Test-only DNS endpoint on the host; exercise the real guest DNS parser/owner.
    # An unprivileged UDP port avoids requiring root. Production DNS is unchanged.
    import threading
    dns_socket=socket.socket(socket.AF_INET,socket.SOCK_DGRAM)
    dns_socket.bind(('127.0.0.1',0));dns_port=dns_socket.getsockname()[1];dns_socket.settimeout(1)
    dns_stop=threading.Event(); dns_count=[0]
    def dns_server():
        while not dns_stop.is_set():
            try:
                query,addr=dns_socket.recvfrom(2048)
                if len(query)<17:continue
                dns_count[0]+=1
                reply=query[:2]+b'\x81\x80\x00\x01\x00\x01\x00\x00\x00\x00'+query[12:]+b'\xc0\x0c\x00\x01\x00\x01\x00\x00\x00\x3c\x00\x04\x0a\x00\x02\x02'
                dns_socket.sendto(reply,addr)
            except socket.timeout:pass
            except OSError:break
    threading.Thread(target=dns_server,daemon=True).start()
    netfile=src/'net/net.c'; nettext=netfile.read_text()
    assert '#define DNS_IP 0x0A000203U' in nettext
    nettext=nettext.replace('#define DNS_IP 0x0A000203U','#define DNS_IP 0x0A000202U')
    assert 'read16(udp) != 53' in nettext and 'put16(payload + 2, 53);' in nettext
    nettext=nettext.replace('read16(udp) != 53','read16(udp) != %d'%dns_port)
    nettext=nettext.replace('put16(payload + 2, 53);','put16(payload + 2, %d);'%dns_port)
    netfile.write_text(nettext)
    path=src/'run.sh';script=path.read_text();old='-c net/x509_anchor.c -o x509_anchor.o';assert old in script
    path.write_text(script.replace(old,'-c net/test_anchor.c -o x509_anchor.o'))
    (fake/'qemu-system-i386').write_text('#!/bin/sh\nexit 0\n');(fake/'qemu-system-i386').chmod(0o755)
    env=os.environ.copy();env['PATH']=str(fake)+os.pathsep+env.get('PATH','');env['LUMO_TRUST_QEMU_RTC']='1'
    print('Building temporary QEMU-only kernel with temporary test CA...',flush=True)
    run('sh','run.sh',cwd=src,env=env)
    qemu=os.environ.get('QEMU_BINARY') or shutil.which('qemu-system-i386')
    if not qemu:raise RuntimeError('qemu-system-i386 not found')
    gdbport=free_port()
    command=[qemu]+shlex.split(os.environ.get('QEMU_EXTRA_ARGS',''))+['-display','none','-m','64M','-vga','std','-rtc','base=utc','-boot','order=c','-drive','file='+str(src/'lumo.img')+',format=raw,if=ide,index=0','-drive','file='+str(src/'lumo-data.img')+',format=raw,if=ide,index=1','-object','rng-random,id=hostrng,filename=/dev/urandom','-device','virtio-rng-pci,rng=hostrng,disable-modern=on','-netdev','user,id=net0','-device','e1000,netdev=net0,romfile=','-gdb','tcp:127.0.0.1:%d'%gdbport]
    vm=subprocess.Popen(command,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
    try:
        time.sleep(15)
        if vm.poll() is not None:raise RuntimeError('QEMU exited: '+vm.stderr.read().decode(errors='replace'))
        gdb=Gdb(gdbport,src)
        try:
            for algo,mode in ([] if os.environ.get('LUMO_HTTPS_QUICK') else [('rsa','good'),('ec','good'),('rsa','split'),('rsa','wronghost'),('rsa','untrusted'),('rsa','badsig'),('rsa','badcert'),('rsa','badtag'),('rsa','badccs'),('rsa','alert'),('rsa','truncate'),('rsa','stall'),('rsa','good')]):
                upstream_port=free_port();proc=server(td,algo,upstream_port,mode=='untrusted');proxy=None
                try:
                    time.sleep(0.25)
                    if proc.poll() is not None:raise RuntimeError('OpenSSL exited: '+proc.stderr.read().decode(errors='replace'))
                    port=upstream_port
                    if mode in ('split','badsig','badcert','badtag','badccs','alert','truncate','stall'):
                        port=free_port();proxy=Proxy(port,upstream_port,mode)
                    host='wrong.invalid' if mode=='wronghost' else 'test.invalid'
                    result,detail=invoke(gdb,port,host)
                    if mode in ('good','split'):assert (result,detail)==(0,0),(algo,mode,result,detail)
                    elif mode=='wronghost':assert (result,detail)==(-22,56),(algo,mode,result,detail)
                    elif mode=='badsig':assert (result,detail)==(-22,-4),(algo,mode,result,detail)
                    elif mode=='badtag':assert (result,detail)==(-23,-4),(algo,mode,result,detail)
                    elif mode=='badccs':assert (result,detail)==(-22,-6),(algo,mode,result,detail)
                    elif mode=='alert':assert result==-24,(algo,mode,result,detail)
                    elif mode=='stall':assert (result,detail)==(-20,-7),(algo,mode,result,detail)
                    elif mode=='truncate':assert result!=0,(algo,mode,result,detail)
                    else:assert result==-22,(algo,mode,result,detail)
                    if proxy:assert proxy.changed,(mode,'proxy did not alter or fragment data')
                    for symbol in ('probe_busy','net_owner','stream_owned'):
                        assert int.from_bytes(gdb.read(gdb.symbols[symbol],1),'little')==0,(mode,symbol)
                    for symbol in ('handshake','cipher'):
                        assert gdb.read(gdb.symbols[symbol],32)==bytes(32),(mode,symbol)
                    print('PASS QEMU e1000 TCP TLS 1.2',algo,mode,'result',result,'detail',detail,flush=True)
                finally:
                    if proxy:proxy.close()
                    stop(proc)
            import http.server, threading
            class Handler(http.server.BaseHTTPRequestHandler):
                def do_GET(self):
                    content=b'Lumo HTTP regression ok'
                    self.send_response(200);self.send_header('Content-Length',str(len(content)));self.end_headers();self.wfile.write(content)
                def log_message(self,*args):pass
            httpd=http.server.ThreadingHTTPServer(('127.0.0.1',0),Handler)
            thread=threading.Thread(target=httpd.serve_forever,daemon=True);thread.start()
            try:
                urladdr=0x1c01000;resultaddr=0x1c01400;bodyaddr=0x1c02000
                url=('http://10.0.2.2:%d/test'%httpd.server_port).encode()+b'\0'
                gdb.write(urladdr,url);gdb.write(resultaddr,bytes(512));gdb.write(bodyaddr,bytes(128))
                status=gdb.call('net_http_get_into',[urladdr,resultaddr,bodyaddr,128])
                assert status==0,(status,gdb.read(resultaddr,80))
                size=struct.unpack('<I',gdb.read(resultaddr+336,4))[0]
                assert gdb.read(bodyaddr,size)==b'Lumo HTTP regression ok'
                print('PASS QEMU HTTP regression after TLS probes',flush=True)
                gdb.write(urladdr,b'https://10.0.2.2/\0')
                assert gdb.call('net_http_get_into',[urladdr,resultaddr,bodyaddr,128])==-1
                print('PASS HTTPS rejects numeric host without IP SAN support',flush=True)
            finally:httpd.shutdown();httpd.server_close();thread.join(timeout=5)
            # TLS HTTP server deliberately controls framing and whether TLS close_notify is sent.
            import ssl
            def https_case(case, algo='rsa', capacity=128):
                listen=socket.socket();listen.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1)
                listen.bind(('127.0.0.1',0));listen.listen(1);listen.settimeout(90)
                upstream=listen.getsockname()[1]; errors=[]; requests=[]
                ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);ctx.minimum_version=ctx.maximum_version=ssl.TLSVersion.TLSv1_2
                ctx.set_ciphers('ECDHE-RSA-AES128-GCM-SHA256:ECDHE-ECDSA-AES128-GCM-SHA256')
                ctx.load_cert_chain(str(td/(('untrusted' if case=='untrusted' else algo)+'.pem')),str(td/(algo+'.key')))
                def serve():
                    try:
                        conn,_=listen.accept();conn.settimeout(10)
                        with ctx.wrap_socket(conn,server_side=True) as sock:
                            received=b''
                            while b'\r\n\r\n' not in received:
                                d=sock.recv(4096)
                                if not d:return
                                received+=d
                            requests.append(received)
                            msg={
                              'chunked':b'HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n5\r\nhello\r\n0\r\n\r\n',
                              'closebody':b'HTTP/1.0 200 OK\r\nConnection: close\r\n\r\nhello',
                              'short':b'HTTP/1.1 200 OK\r\nContent-Length: 9\r\n\r\nhello',
                              'shortchunk':b'HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n',
                              'extra':b'HTTP/1.1 200 OK\r\nContent-Length: 3\r\n\r\nhello',
                              'clte':b'HTTP/1.1 200 OK\r\nContent-Length: 5\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n',
                              'malformed':b'HTTP/1.1 200 OK\r\nContent-Length: 5\nX: y\r\n\r\nhello',
                              'big':b'HTTP/1.1 200 OK\r\nContent-Length: 20000\r\n\r\n'+b'A'*20000,
                              'limit':b'HTTP/1.1 200 OK\r\nContent-Length: 65536\r\n\r\n'+b'A'*65536,
                            }.get(case,b'HTTP/1.1 200 OK\r\nContent-Length: 5\r\nConnection: close\r\n\r\nhello')
                            if case=='multi':
                                for piece in (msg[:2],msg[2:13],msg[13:40],msg[40:]): sock.sendall(piece)
                            else: sock.sendall(msg)
                            if case in ('noalert','wgetbad'):
                                fd=sock.detach();os.close(fd)
                            else:
                                try:sock.unwrap().close()
                                except (OSError,ssl.SSLError):pass
                    except (OSError,ssl.SSLError) as exc:
                        if case not in ('wronghost','untrusted','appbadtag','apptruncate','alertbadtag','limit'):errors.append(str(exc))
                    finally:listen.close()
                th=threading.Thread(target=serve,daemon=True);th.start()
                proxy=None;port=upstream
                if case in ('appbadtag','apptruncate','alertbadtag','split'):
                    port=free_port();proxy=Proxy(port,upstream,case)
                host='wrong.invalid' if case=='wronghost' else 'test.invalid'
                url=('https://%s:%d/%s'%(host,port, 'test-console-line-wrap-with-long-https-path' if case in ('wgetgood','wgetbad') else ('' if case=='wgetdefault' else 'test'))).encode()
                gdb.write(urladdr,url+b'\0')
                gdb.write(resultaddr,bytes(512));gdb.write(bodyaddr,b'X'*128)
                if case in ('wgetgood','wgetbad','wgetdefault'):
                    filename=b'index.html' if case=='wgetdefault' else (b'G.T' if case=='wgetgood' else b'B.T')
                    gdb.write(0x1c03000,filename+b'\0')
                    command=b'wget '+url+(b'' if case=='wgetdefault' else b' '+filename)+b'\n'
                    for ch in command: gdb.call('lunsole_input',[ch])
                    result=gdb.call('fs_read',[0x1c03000,bodyaddr,128])
                else:
                    result=gdb.call('net_http_get_into',[urladdr,resultaddr,bodyaddr,capacity])
                th.join(timeout=15)
                if proxy:proxy.close()
                assert not th.is_alive(),case
                assert not errors,(case,errors,result,gdb.read(gdb.symbols['lines'],47*17))
                if case in ('wgetgood','wgetbad','wgetdefault'):
                    if case in ('wgetgood','wgetdefault'):
                        assert result==5 and gdb.read(bodyaddr,5)==b'hello',(case,result)
                    else: assert result<0,(case,result)
                elif case=='big':
                    assert result==0,(case,result)
                    size=struct.unpack('<I',gdb.read(resultaddr+336,4))[0]
                    assert size==20000 and gdb.read(bodyaddr,size)==b'A'*20000,(case,size)
                elif case in ('good','ec','chunked','closebody','split','multi'):


                    assert result==0,(case,result,gdb.read(resultaddr,80))
                    size=struct.unpack('<I',gdb.read(resultaddr+336,4))[0]
                    assert size==5 and gdb.read(bodyaddr,size)==b'hello',(case,size)
                    assert requests and requests[0].startswith(b'GET /test HTTP/1.0\r\n')
                    assert b'Host: test.invalid:' in requests[0]
                else:
                    assert result!=0,(case,result)
                    assert gdb.read(resultaddr,1)==b'\0' and gdb.read(resultaddr+336,4)==bytes(4),(case,'partial result')
                    if requests: assert gdb.read(bodyaddr,1) in (b'\0',b'X'),(case,'body not wiped')
                for symbol in ('probe_busy','net_owner','stream_owned'):
                    assert gdb.read(gdb.symbols[symbol],1)==bytes(1),(case,symbol)
                if proxy:assert proxy.changed,case
                print('PASS QEMU HTTPS',case,'result',result,flush=True)
            for case in (('wgetgood','wgetbad','wgetdefault') if os.environ.get('LUMO_HTTPS_QUICK') else ('good','ec','chunked','closebody','split','multi','big','short','shortchunk','extra','clte','malformed','noalert','appbadtag','apptruncate','alertbadtag','wronghost','untrusted','capacity','limit','wgetgood','wgetbad','wgetdefault')):
                https_case(case,algo='ec' if case=='ec' else 'rsa',capacity=3 if case=='capacity' else (65536 if case=='limit' else (24000 if case=='big' else 128)))
            assert dns_count[0] >= 2,('guest DNS was not exercised',dns_count[0])
            print('PASS guest UDP DNS requests via test-only endpoint',dns_count[0],flush=True)
            port=free_port();proc=server(td,'rsa',port)
            try:
                time.sleep(0.25)
                assert gdb.call('net_stream_open_ipv4',[0x0a000202,port])==0
                gdb.write(urladdr,b'http://10.0.2.2/\0')
                assert gdb.call('net_http_get_into',[urladdr,resultaddr,bodyaddr,128])==-12
                gdb.call('net_stream_abort',[])
                assert gdb.read(gdb.symbols['net_owner'],4)==bytes(4)
                print('PASS HTTP cannot interfere with an active stream',flush=True)
            finally:stop(proc)
        finally:gdb.close()
    finally:stop(vm)
    for scenario in (() if os.environ.get('LUMO_HTTPS_QUICK') else ('notyet','expired','no-rng')):
        newport=free_port();cmd=command.copy()
        cmd[cmd.index('-gdb')+1]='tcp:127.0.0.1:%d'%newport
        if scenario=='notyet':cmd[cmd.index('-rtc')+1]='base=2020-01-01T00:00:00'
        elif scenario=='expired':cmd[cmd.index('-rtc')+1]='base=2030-01-01T00:00:00'
        else:
            i=cmd.index('-object');del cmd[i:i+2]
            i=cmd.index('-device');assert cmd[i+1].startswith('virtio-rng-pci');del cmd[i:i+2]
        guest=subprocess.Popen(cmd,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
        try:
            time.sleep(15)
            if guest.poll() is not None:raise RuntimeError('QEMU exited: '+guest.stderr.read().decode(errors='replace'))
            gdb2=Gdb(newport,src)
            try:
                if scenario in ('notyet','expired'):
                    port=free_port();proc=server(td,'rsa',port)
                    try:
                        time.sleep(0.25);result,detail=invoke(gdb2,port,'test.invalid')
                        assert (result,detail)==(-22,54),(scenario,result,detail)
                    finally:stop(proc)
                else:
                    result,detail=invoke(gdb2,443,'test.invalid')
                    assert (result,detail)==(-22,-2),(scenario,result,detail)
                assert gdb2.read(gdb2.symbols['net_owner'],4)==bytes(4)
                print('PASS QEMU TLS rejects',scenario,'result',result,'detail',detail,flush=True)
            finally:gdb2.close()
        finally:stop(guest)
