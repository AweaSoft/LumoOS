import socket,struct,time,subprocess,sys
if len(sys.argv) != 2 or sys.argv[1] != "--isolated-test-vm":
 print("Requires a disposable, already-running QEMU VM with GDB port 12346; pass --isolated-test-vm")
 raise SystemExit(2)
symbols={}
for line in subprocess.check_output(['nm','-n','kernel.elf'],text=True).splitlines():
 p=line.split()
 if len(p)==3: symbols[p[2]]=int(p[0],16)
time.sleep(12)
s=socket.create_connection(('127.0.0.1',12346));s.settimeout(20)
def recv_packet():
 while True:
  c=s.recv(1)
  if c==b'$':break
  if not c:raise EOFError
 data=b''
 while True:
  c=s.recv(1)
  if c==b'#':break
  data+=c
 ck=s.recv(2)
 if int(ck,16)!=sum(data)%256:raise ValueError('checksum')
 s.sendall(b'+')
 return data.decode()
def req(data):
 raw=data.encode();s.sendall(b'$'+raw+b'#'+('%02x'%(sum(raw)%256)).encode())
 ack=s.recv(1)
 if ack!=b'+':raise RuntimeError(('ack',ack,data))
 return recv_packet()
print('stop',req('?'))
original=req('g');print('register bytes',len(original)//2)
raw=bytearray.fromhex(original)
def putreg(i,n):raw[i*4:i*4+4]=struct.pack('<I',n)
def write(addr,data):
 for off in range(0,len(data),512):
  chunk=data[off:off+512];out=req('M%x,%x:%s'%(addr+off,len(chunk),chunk.hex()));assert out=='OK',out
def read(addr,length):
 result=b''
 for off in range(0,length,512):result+=bytes.fromhex(req('m%x,%x'%(addr+off,min(512,length-off))))
 return result

def call(name,args):
 global raw
 stack=0x1c0fff0;trap=0x1c00000
 write(trap,b'\x90');assert req('Z0,1c00000,1')=='OK'
 write(stack,struct.pack('<'+'I'*(len(args)+1),trap,*args))
 raw=bytearray.fromhex(original);putreg(4,stack);putreg(8,symbols[name])
 flags=struct.unpack_from('<I',raw,9*4)[0];putreg(9,flags | 0x200)
 assert req('G'+raw.hex())=='OK'
 r=req('c');assert r.startswith('T05') or r.startswith('S05'),r
 regs=bytes.fromhex(req('g'));eax=struct.unpack_from('<I',regs,0)[0]
 assert req('z0,1c00000,1')=='OK'
 return eax

from pathlib import Path
base=0x1c01000
chainaddr=0x1c03000
hostname=0x1c03200
utcaddr=0x1c03400
out=0x1c03600
detail=0x1c03a00
write(hostname,b'letsencrypt.org\x00')
write(utcaddr,struct.pack('<HBBBBBB',2026,12,12,12,0,0,0))
entries=[]
for i in range(4):
 data=Path('tools/fixtures/x509/isrg-chain-%d.der'%i).read_bytes()
 addr=base+i*0x800
 write(addr,data)
 entries.append((addr,len(data)))
write(chainaddr,b''.join(struct.pack('<II',*e) for e in entries))
def verify(confirm):
 write(out,b'\xa5'*544);write(detail,b'\xff'*4)
 result=call('x509_verify_server',[hostname,chainaddr,4,utcaddr,confirm,out,detail])
 return struct.unpack('<i',struct.pack('<I',result))[0],struct.unpack('<i',read(detail,4))[0]
r,d=verify(1); assert (r,d)==(0,0),(r,d)
type,curve,n,e=struct.unpack('<IIII',read(out,16));assert (type,curve,n,e)==(2,23,65,0),(type,curve,n,e)
print('PASS i386: genuine ISRG chain verified, ECDSA public key extracted')
write(hostname,b'wrong.letsencrypt.org\x00')
r,d=verify(1); assert (r,d)==(-5,56),(r,d)
assert read(out,544)==bytes(544)
print('PASS i386: wrong host rejected, output wiped')
write(hostname,b'letsencrypt.org\x00')
r,d=verify(0);assert r==-2,(r,d)
print('PASS i386: unconfirmed UTC rejected')
addr,length=entries[0];last=read(addr+length-1,1);write(addr+length-1,bytes([last[0]^1]))
r,d=verify(1);assert r==-5,(r,d)
print('PASS i386: corrupted leaf signature rejected')
assert req('G'+original)=='OK';print('restore',req('D'));s.close()
