import socket,struct,time,subprocess,sys
if len(sys.argv) != 2 or sys.argv[1] != "--isolated-test-vm":
 print("Requires a disposable VM on GDB port 12346: --isolated-test-vm")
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
plain=0x1c06000
wire=0x1c06200
output=0x1c06400
length=0x1c06600
typeaddr=0x1c06700
frame=0x1c07000
framebuf=0x1c08000
consumed=0x1c09000
key=bytes(range(16));iv=bytes([32,33,34,35])
record=struct.pack('<B3xII16s16s4s4s',1,0,0,key,key,iv,iv)
message=bytes([20,0,0,12,0,1,2,3,4,5,6,7,8,9,10,11])
expected=bytes.fromhex('1603030028000000000000000026b876dea12caebaf87db37d1020fd44a04095d519b6dc1fdcc1e9f28ee74968')
write(ctx,record);write(plain,message);write(wire,bytes(128));write(length,bytes(4))
result=call('tls12_record_seal',[ctx,22,plain,16,wire,128,length])
assert result==0 and struct.unpack('<I',read(length,4))[0]==len(expected)
assert read(wire,len(expected))==expected
print('PASS i386 encrypt record matches independent OpenSSL EVP vector')
write(output,b'\xa5'*32);write(length,b'\xff'*4);write(typeaddr,b'\xff')
result=call('tls12_record_open',[ctx,wire,len(expected),typeaddr,output,32,length])
assert result==0 and read(typeaddr,1)==b'\x16' and read(output,16)==message
assert struct.unpack('<I',read(length,4))[0]==16
print('PASS i386 authenticated decrypt')
write(ctx,record);write(wire,expected[:-1]+bytes([expected[-1]^1]));write(output,b'\xa5'*32)
result=call('tls12_record_open',[ctx,wire,len(expected),typeaddr,output,32,length])
assert result==(-4)%2**32 and read(ctx,1)==b'\xff' and read(output,32)==bytes(32)
assert read(length,4)==bytes(4) and read(typeaddr,1)==bytes(1)
print('PASS i386 rejects modified tag, wipes plaintext and keys')
write(frame,bytes(32));write(framebuf,bytes(128));write(wire,expected)
assert call('tls12_frame_init',[frame,1,framebuf,128])==0
result=call('tls12_frame_feed',[frame,wire,7,consumed]);assert result==0 and struct.unpack('<I',read(consumed,4))[0]==7
result=call('tls12_frame_feed',[frame,wire+7,len(expected)-7,consumed]);assert result==1
assert read(framebuf,len(expected))==expected
assert call('tls12_frame_release',[frame])==0 and read(framebuf,len(expected))==bytes(len(expected))
print('PASS i386 record framing across fragmented inputs')
assert req('G'+original)=='OK';print('restore',req('D'));s.close()
