import socket,struct,time,subprocess,sys
if len(sys.argv) != 3 or sys.argv[1] != "--isolated-test-vm" or sys.argv[2] not in ("rng", "no-rng"):
 print("Requires a disposable VM on GDB port 12346: --isolated-test-vm rng|no-rng")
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

ctx=0x1c05000
hostname=0x1c06000
output=0x1c06200
length=0x1c06500
detail=0x1c06600
message=0x1c06700
write(ctx,bytes(2048));write(hostname,b'test.invalid\x00');write(output,bytes(512));write(length,b'\xa5'*4)
result=call('tls12_handshake_start',[ctx,hostname,output,512,length])
result=struct.unpack('<i',struct.pack('<I',result))[0]
if sys.argv[2]=='no-rng':
 assert result==-2,(result,read(ctx,1))
 assert read(ctx,1)==b'\xff' and read(length,4)==bytes(4)
 print('PASS i386 no RNG: ClientHello fails closed')
else:
 assert result==0,result
 size=struct.unpack('<I',read(length,4))[0];hello=read(output,size)
 assert hello[0]==1 and int.from_bytes(hello[1:4],'big')==size-4
 assert hello[4:6]==b'\x03\x03' and b'test.invalid' in hello and size<512
 assert read(ctx,1)==b'\x01'
 write(message,b'\x0e\x00\x00\x00')
 result=call('tls12_handshake_server_message',[ctx,message,4,detail])
 result=struct.unpack('<i',struct.pack('<I',result))[0]
 assert result==-6 and read(ctx,1)==b'\xff',result
 print('PASS i386 real virtio RNG ClientHello, malformed ordering fails closed')
assert req('G'+original)=='OK';print('restore',req('D'));s.close()
