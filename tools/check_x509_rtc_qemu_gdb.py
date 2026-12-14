import socket,struct,time,subprocess,sys
if len(sys.argv) != 3 or sys.argv[1] != "--isolated-test-vm" or sys.argv[2] not in ("accept", "expired", "notyet", "disabled"):
 print("Requires a disposable VM on GDB port 12346: --isolated-test-vm accept|expired|notyet|disabled")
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
out=0x1c03600
detail=0x1c03a00
write(hostname,b'letsencrypt.org\x00')
entries=[]
for i in range(4):
 data=Path('tools/fixtures/x509/isrg-chain-%d.der'%i).read_bytes()
 addr=base+i*0x800
 write(addr,data)
 entries.append((addr,len(data)))
write(chainaddr,b''.join(struct.pack('<II',*e) for e in entries))
def verify():
 write(out,b'\xa5'*544);write(detail,b'\xff'*4)
 result=call('x509_verify_server_qemu_rtc',[hostname,chainaddr,4,out,detail])
 result=struct.unpack('<i',struct.pack('<I',result))[0]
 error=struct.unpack('<i',read(detail,4))[0]
 if result: assert read(out,544)==bytes(544)
 return result,error
mode=sys.argv[2]
expected={'accept':(0,0),'expired':(-5,54),'notyet':(-5,54),'disabled':(-2,0)}[mode]
actual=verify();assert actual==expected,(actual,expected)
print('PASS i386 RTC-policy result',mode,actual)
if mode=='accept':
 type,curve,n,e=struct.unpack('<IIII',read(out,16));assert (type,curve,n,e)==(2,23,65,0)
 offset=symbols['clock_display_offset']
 saved=read(offset,4)
 write(offset,struct.pack('<I',86400-60))
 actual=verify();assert actual==(0,0),actual
 write(offset,saved)
 print('PASS i386 RTC-policy unchanged by screen-clock offset')
 write(hostname,b'wrong.letsencrypt.org\x00')
 actual=verify();assert actual==(-5,56),actual
 print('PASS i386 RTC-policy rejects wrong hostname')
 write(hostname,b'letsencrypt.org\x00')
 addr,length=entries[0];last=read(addr+length-1,1);write(addr+length-1,bytes([last[0]^1]))
 actual=verify();assert actual[0]==-5,actual
 print('PASS i386 RTC-policy rejects corrupted signature')
assert req('G'+original)=='OK';print('restore',req('D'));s.close()
