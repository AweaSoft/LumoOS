import ctypes
import datetime
from pathlib import Path
import socket
import subprocess
import tempfile

root = Path(__file__).resolve().parent.parent
bear = root / 'third_party/bearssl'
U8 = ctypes.c_uint8
P8 = ctypes.POINTER(U8)

def run(*args):
    return subprocess.run(args, check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)

def item(data, start=0):
    tag = data[start]
    pos = start + 1
    length = data[pos]
    pos += 1
    if length & 128:
        size = length & 127
        length = int.from_bytes(data[pos:pos + size], 'big')
        pos += size
    end = pos + length
    assert end <= len(data)
    return tag, data[pos:end], end, data[start:end]

def anchor_parts(cert):
    tag, outer, end, raw = item(cert)
    assert tag == 0x30 and end == len(cert)
    tag, tbs, end, raw = item(outer)
    parts, pos = [], 0
    while pos < len(tbs):
        tag, body, end, raw = item(tbs, pos)
        parts.append((tag, body, raw))
        pos = end
    if parts[0][0] == 0xa0:
        parts = parts[1:]
    subject = parts[4][2]
    spki = parts[5][1]
    tag, alg, end, raw = item(spki)
    tag, bits, end, raw = item(spki, end)
    tag, rsa, end, raw = item(bits[1:])
    tag, modulus, end, raw = item(rsa)
    tag, exponent, end, raw = item(rsa, end)
    return subject, modulus.lstrip(b'\0'), exponent.lstrip(b'\0')

def array_c(name, data):
    return 'static const unsigned char ' + name + '[] = {' + ','.join(str(x) for x in data) + '};\n'

class FrameContext(ctypes.Structure):
    _fields_ = [('buffer', P8), ('capacity', ctypes.c_uint32), ('have', ctypes.c_uint32), ('want', ctypes.c_uint32), ('kind', U8), ('state', U8)]

class UTC(ctypes.Structure):
    _fields_ = [('year', ctypes.c_uint16)] + [(name, U8) for name in ('month', 'day', 'hour', 'minute', 'second')]

def build_lib(td):
    subject, modulus, exponent = anchor_parts((td / 'ca.der').read_bytes())
    body = '#include "bearssl.h"\n' + array_c('dn', subject) + array_c('modulus', modulus) + array_c('exponent', exponent)
    body += 'const br_x509_trust_anchor lumo_x509_anchors[1] = {{{(unsigned char *)dn,sizeof dn},BR_X509_TA_CA,{BR_KEYTYPE_RSA,{.rsa={(unsigned char *)modulus,sizeof modulus,(unsigned char *)exponent,sizeof exponent}}}}};\nconst uint32_t lumo_x509_anchor_count = 1;\n'
    anchor = td / 'test_anchor.c'
    anchor.write_text(body)
    output = td / 'tls.so'
    cmd = ['cc', '-shared', '-fPIC', '-std=c11', '-Os', '-ffreestanding', '-fno-builtin', '-DBR_USE_UNIX_TIME=0', '-DBR_USE_WIN32_TIME=0', '-DBR_USE_URANDOM=0', '-DBR_USE_GETENTROPY=0', '-DLUMO_X509_TEST_ANCHOR', '-DLUMO_TRUST_QEMU_RTC=1', '-I' + str(bear / 'inc'), '-I' + str(bear / 'src')]
    cmd += [str(root / p) for p in ('tools/tls_handshake_host_stub.c', 'net/tls_handshake.c', 'net/tls_record.c', 'net/tls_frame.c', 'net/x509_qemu_time.c', 'net/x509_verify.c', 'net/x509_policy.c', 'net/sha256.c', 'net/prf.c', 'net/x25519.c', 'net/aes_gcm.c', 'drivers/rtc_calendar.c')]
    cmd += [str(anchor)] + [str(bear / line) for line in (bear / 'files.list').read_text().splitlines() if line] + ['-o', str(output)]
    subprocess.run(cmd, check=True)
    lib = ctypes.CDLL(str(output))
    lib.test_context.restype = ctypes.c_void_p
    lib.test_record.restype = ctypes.c_void_p
    lib.tls12_record_init.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    lib.tls12_record_seal.argtypes = [ctypes.c_void_p, U8, P8, ctypes.c_uint32, P8, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]
    lib.tls12_record_open.argtypes = [ctypes.c_void_p, P8, ctypes.c_uint32, ctypes.POINTER(U8), P8, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]
    lib.tls12_frame_init.argtypes = [ctypes.POINTER(FrameContext), U8, P8, ctypes.c_uint32]
    lib.tls12_frame_feed.argtypes = [ctypes.POINTER(FrameContext), P8, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]
    lib.tls12_frame_release.argtypes = [ctypes.POINTER(FrameContext)]
    lib.test_state.restype = ctypes.c_uint32
    for method in ('test_client_key','test_server_key','test_client_iv','test_server_iv','test_master'):
        getattr(lib, method).restype = P8
    lib.tls12_handshake_start.argtypes = [ctypes.c_void_p,ctypes.c_char_p,P8,ctypes.c_uint32,ctypes.POINTER(ctypes.c_uint32)]
    lib.tls12_handshake_server_message.argtypes = [ctypes.c_void_p,P8,ctypes.c_uint32,ctypes.POINTER(ctypes.c_int32)]
    lib.tls12_handshake_client_flight.argtypes = [ctypes.c_void_p,P8,P8]
    lib.tls12_handshake_server_ccs.argtypes = [ctypes.c_void_p,P8,ctypes.c_uint32]
    lib.aes128_gcm_encrypt.argtypes = [P8,P8,P8,ctypes.c_uint32,P8,P8,ctypes.c_uint32,P8]
    lib.aes128_gcm_decrypt.argtypes = [P8,P8,P8,ctypes.c_uint32,P8,P8,ctypes.c_uint32,P8]
    now = datetime.datetime.now(datetime.timezone.utc)
    rtc = UTC.in_dll(lib, 'test_rtc_value')
    rtc.year,rtc.month,rtc.day,rtc.hour,rtc.minute,rtc.second = now.year,now.month,now.day,now.hour,now.minute,now.second
    return lib

def arr(data):
    return (U8 * len(data)).from_buffer_copy(data)

def exact(sock, n):
    result = bytearray()
    while len(result) < n:
        part = sock.recv(n - len(result))
        if not part:
            raise EOFError('server closed')
        result.extend(part)
    return bytes(result)

class Frame:
    def __init__(self,lib,kind,size):
        self.lib=lib;self.ctx=FrameContext();self.buf=(U8*size)()
        assert lib.tls12_frame_init(ctypes.byref(self.ctx),kind,self.buf,size)==0
    def feed(self,data):
        used=ctypes.c_uint32()
        result=self.lib.tls12_frame_feed(ctypes.byref(self.ctx),arr(data),len(data),ctypes.byref(used))
        assert result in (0,1),(result,used.value)
        if result==1:
            out=bytes(self.buf[:self.ctx.have])
            assert self.lib.tls12_frame_release(ctypes.byref(self.ctx))==0
            return used.value,out
        return used.value,None

class RecordReader:
    def __init__(self,lib,sock):
        self.frame=Frame(lib,1,16413);self.sock=sock;self.pending=b''
    def read(self):
        while True:
            if not self.pending:
                self.pending=self.sock.recv(37)
                if not self.pending: raise EOFError('server closed')
            used,packet=self.frame.feed(self.pending)
            assert used>0
            self.pending=self.pending[used:]
            if packet is not None:
                return packet[0],packet[5:]

def send_record(sock, typ, payload):
    sock.sendall(bytes([typ,3,3]) + len(payload).to_bytes(2,'big') + payload)

def gcm(lib, encrypt, key, iv, explicit, text, tag=None):
    nonce = ctypes.string_at(iv,4) + explicit
    aad = bytes(8) + b'\x16\x03\x03' + len(text).to_bytes(2,'big')
    out = (U8 * len(text))()
    tagbuf = (U8 * 16)() if tag is None else arr(tag)
    func = lib.aes128_gcm_encrypt if encrypt else lib.aes128_gcm_decrypt
    result = func(key, arr(nonce), arr(aad),len(aad),arr(text),out,len(text),tagbuf)
    return result, bytes(out), bytes(tagbuf)

def handshake(lib, td, algo, mode):
    port_sock = socket.socket()
    port_sock.bind(('127.0.0.1',0))
    port = port_sock.getsockname()[1]
    port_sock.close()
    cipher = 'ECDHE-RSA-AES128-GCM-SHA256' if algo == 'rsa' else 'ECDHE-ECDSA-AES128-GCM-SHA256'
    server = subprocess.Popen(['openssl','s_server','-accept','127.0.0.1:%d' % port,'-cert',str(td / ('untrusted.pem' if mode == 'untrusted' else algo + '.pem')),'-key',str(td / (algo + '.key')),'-tls1_2','-cipher',cipher,'-no_ticket','-groups','X25519','-www','-quiet'],stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
    try:
        import time
        sock = None
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            try:
                sock = socket.create_connection(('127.0.0.1',port), timeout=2)
                break
            except ConnectionRefusedError:
                if server.poll() is not None:
                    raise RuntimeError(server.stderr.read().decode())
                time.sleep(0.05)
        assert sock is not None
        sock.settimeout(8)
        with sock:
            ctx=lib.test_context(); hello=(U8*512)(); length=ctypes.c_uint32()
            host = b'wrong.invalid' if mode == 'wronghost' else b'test.invalid'
            assert lib.tls12_handshake_start(ctx,host,hello,512,ctypes.byref(length))==0
            send_record(sock,22,bytes(hello[:length.value]))
            pending=b'';reader=RecordReader(lib,sock);hsframe=Frame(lib,2,65567)
            while lib.test_state() != 5:
                typ,payload=reader.read()
                if typ != 22:
                    import os
                    os.set_blocking(server.stderr.fileno(), False)
                    error = server.stderr.read() or b''
                    raise AssertionError(('server record', typ, payload.hex(), error.decode(errors='replace')))
                pending+=payload
                while pending:
                    used,message=hsframe.feed(pending)
                    assert used>0
                    pending=pending[used:]
                    if message is None: break
                    if (mode=='badsignature' and message[0]==12) or (mode=='badcert' and message[0]==11):
                        message=message[:-1]+bytes([message[-1]^1])
                    if mode=='badversion' and message[0]==2:
                        message=message[:4]+b'\x03\x02'+message[6:]
                    if mode=='wronggroup' and message[0]==12:
                        message=message[:5]+b'\x00\x17'+message[7:]
                    detail=ctypes.c_int32()
                    result=lib.tls12_handshake_server_message(ctx,arr(message),len(message),ctypes.byref(detail))
                    if (mode=='badversion' and message[0]==2) or (mode=='wronggroup' and message[0]==12):
                        assert result == -1 and lib.test_state() == 255,(mode,result)
                        print('PASS OpenSSL TLS 1.2 rejects',mode)
                        return
                    if mode in ('badcert','expired','rtcfail','untrusted') and message[0]==11:
                        expected_detail = {'expired':54, 'rtcfail':-8}.get(mode)
                        assert result == -3,(result,detail.value)
                        if expected_detail is not None: assert detail.value == expected_detail,(mode,detail.value)
                        print('PASS OpenSSL TLS 1.2 rejects',mode)
                        return
                    if mode=='wronghost' and message[0]==11:
                        assert (result,detail.value)==(-3,56),(result,detail.value)
                        print('PASS OpenSSL TLS 1.2 rejects wrong hostname')
                        return
                    if mode=='badsignature' and message[0]==12:
                        assert result==-4,result
                        print('PASS OpenSSL TLS 1.2 rejects corrupted ServerKeyExchange signature')
                        return
                    assert result==0,(result,detail.value,'message',message[0])
            assert not pending and hsframe.ctx.have==0
            cke=(U8*37)(); finished=(U8*16)()
            if mode=='keyrngfail':
                ctypes.c_int32.in_dll(lib,'test_rng_status').value=-1
                ctypes.memset(cke,0xa5,37);ctypes.memset(finished,0xa5,16)
                assert lib.tls12_handshake_client_flight(ctx,cke,finished)==-2
                assert bytes(cke)==bytes(37) and bytes(finished)==bytes(16) and lib.test_state()==255
                ctypes.c_int32.in_dll(lib,'test_rng_status').value=0
                print('PASS client ephemeral RNG failure wipes output')
                return
            assert lib.tls12_handshake_client_flight(ctx,cke,finished)==0
            send_record(sock,22,bytes(cke));send_record(sock,20,b'\x01')
            record=lib.test_record();wire=(U8*16413)();wirelen=ctypes.c_uint32()
            assert lib.tls12_record_init(record,ctx)==0
            assert ctypes.string_at(lib.test_client_key(),16)==bytes(16)
            assert lib.tls12_record_seal(record,22,finished,16,wire,len(wire),ctypes.byref(wirelen))==0
            sock.sendall(bytes(wire[:wirelen.value]))
            typ,payload=reader.read()
            assert (typ,payload)==(20,b'\x01'),(typ,payload.hex())
            assert lib.tls12_handshake_server_ccs(ctx,arr(payload),len(payload))==0
            typ,payload=reader.read()
            assert typ==22 and len(payload)>=24
            encrypted=bytes([typ,3,3])+len(payload).to_bytes(2,'big')+payload
            if mode=='badtag': encrypted=encrypted[:-1]+bytes([encrypted[-1]^1])
            plainbuf=(U8*16384)();ctypes.memset(plainbuf,0xa5,len(plainbuf))
            plainlen=ctypes.c_uint32(999);outtype=U8(99)
            result=lib.tls12_record_open(record,arr(encrypted),len(encrypted),ctypes.byref(outtype),plainbuf,len(plainbuf),ctypes.byref(plainlen))
            if mode=='badtag':
                assert result==-4 and plainlen.value==0 and outtype.value==0 and bytes(plainbuf)==bytes(len(plainbuf))
                print('PASS tampered server record tag rejected and plaintext wiped')
                return
            assert result==0 and outtype.value==22,('server AEAD failure',result)
            plain=bytes(plainbuf[:plainlen.value])
            if mode=='badfinished':
                plain=plain[:-1]+bytes([plain[-1]^1])
            detail=ctypes.c_int32()
            result=lib.tls12_handshake_server_message(ctx,arr(plain),len(plain),ctypes.byref(detail))
            if mode=='badfinished':
                assert result==-7 and lib.test_state()==255
            else:
                assert result==0 and lib.test_state()==7,(result,lib.test_state())
                assert ctypes.string_at(lib.test_master(),48) == bytes(48)
            print('PASS OpenSSL TLS 1.2 with Lumo records and fragmentation',algo,mode)
    finally:
        server.terminate()
        try: server.wait(timeout=3)
        except subprocess.TimeoutExpired:
            server.kill();server.wait()
        server.stderr.close()

with tempfile.TemporaryDirectory(prefix='lumo-tls12-test-') as directory:
    td=Path(directory)
    run('openssl','req','-x509','-newkey','rsa:2048','-nodes','-keyout',str(td/'ca.key'),'-out',str(td/'ca.pem'),'-sha256','-days','2','-subj','/CN=Lumo temporary test CA','-addext','basicConstraints=critical,CA:TRUE','-addext','keyUsage=critical,keyCertSign,cRLSign')
    run('openssl','x509','-in',str(td/'ca.pem'),'-outform','DER','-out',str(td/'ca.der'))
    (td/'leaf.ext').write_text('basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\nextendedKeyUsage=serverAuth\nsubjectAltName=DNS:test.invalid\n')
    for algo in ('rsa','ec'):
        if algo=='rsa': run('openssl','genpkey','-algorithm','RSA','-pkeyopt','rsa_keygen_bits:2048','-out',str(td/'rsa.key'))
        else: run('openssl','genpkey','-algorithm','EC','-pkeyopt','ec_paramgen_curve:P-256','-out',str(td/'ec.key'))
        run('openssl','req','-new','-key',str(td/(algo+'.key')),'-out',str(td/(algo+'.csr')),'-subj','/CN=test.invalid')
        run('openssl','x509','-req','-in',str(td/(algo+'.csr')),'-CA',str(td/'ca.pem'),'-CAkey',str(td/'ca.key'),'-CAcreateserial','-out',str(td/(algo+'.pem')),'-days','2','-sha256','-extfile',str(td/'leaf.ext'))
    run('openssl','req','-x509','-newkey','rsa:2048','-nodes','-keyout',str(td/'other.key'),'-out',str(td/'other.pem'),'-sha256','-days','2','-subj','/CN=untrusted temporary CA','-addext','basicConstraints=critical,CA:TRUE','-addext','keyUsage=critical,keyCertSign,cRLSign')
    run('openssl','x509','-req','-in',str(td/'rsa.csr'),'-CA',str(td/'other.pem'),'-CAkey',str(td/'other.key'),'-CAcreateserial','-out',str(td/'untrusted.pem'),'-days','2','-sha256','-extfile',str(td/'leaf.ext'))
    lib=build_lib(td)
    for algo,mode in [('rsa','good'),('ec','good'),('rsa','wronghost'),('rsa','badcert'),('rsa','untrusted'),('rsa','badsignature'),('rsa','badfinished'),('rsa','badtag'),('rsa','keyrngfail'),('rsa','badversion'),('rsa','wronggroup')]:
        handshake(lib,td,algo,mode)
    rtc = UTC.in_dll(lib,'test_rtc_value'); oldyear=rtc.year;rtc.year=2030
    handshake(lib,td,'rsa','expired');rtc.year=oldyear
    ctypes.c_int32.in_dll(lib,'test_rtc_status').value=-1
    handshake(lib,td,'rsa','rtcfail')
    ctypes.c_int32.in_dll(lib,'test_rtc_status').value=0
    ctx=lib.test_context(); hello=(U8*512)(); length=ctypes.c_uint32(999)
    assert lib.tls12_handshake_start(ctx,b'',hello,512,ctypes.byref(length))==-1 and length.value==0
    assert lib.tls12_handshake_start(ctx,b'test.invalid',hello,4,ctypes.byref(length))==-1
    assert lib.tls12_handshake_start(ctx,b'test.invalid',hello,512,ctypes.byref(length))==0
    detail=ctypes.c_int32()
    assert lib.tls12_handshake_server_message(ctx,arr(b'\x0e\x00\x00\x00'),4,ctypes.byref(detail))==-6
    assert lib.test_state()==255
    assert lib.tls12_handshake_start(ctx,b'test.invalid',hello,512,ctypes.byref(length))==0
    assert lib.tls12_handshake_server_ccs(ctx,arr(b'\x01'),1)==-6 and lib.test_state()==255
    print('PASS invalid hostname, bounds, message ordering and premature CCS')
    ctypes.c_int32.in_dll(lib,'test_rng_status').value=-1
    hello=(U8*512)();length=ctypes.c_uint32(123)
    assert lib.tls12_handshake_start(lib.test_context(),b'test.invalid',hello,512,ctypes.byref(length))==-2 and length.value==0
    print('PASS RNG failure is fail-closed')
