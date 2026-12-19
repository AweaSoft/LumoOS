#!/usr/bin/env python3
"""Boot image as USB mass storage and test imported apps and HTTP over QEMU."""
import argparse, os, shlex, shutil, socket, struct, subprocess, tempfile, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
root=Path(__file__).resolve().parent.parent
helper=(root/'tools/check_tls12_guest_probe.py').read_text();ctx={'__file__':str(root/'tools/check_tls12_guest_probe.py')};exec(helper[:helper.index('\ndef server(')],ctx)
a=argparse.ArgumentParser();a.add_argument('image');a.add_argument('--card',choices=['e1000','rtl8139'],default='rtl8139');a.add_argument('--public',action='store_true',help='also fetch the public user test page');args=a.parse_args()
qemu=os.environ.get('QEMU_BINARY') or shutil.which('qemu-system-i386')
if not qemu:raise SystemExit('qemu-system-i386 missing')
if not (root/'kernel.elf').is_file():raise SystemExit('kernel.elf is required for GDB symbols')
class Handler(BaseHTTPRequestHandler):
 def do_GET(self):
  body=b'<html><h1>Lumo USB network test</h1></html>';self.send_response(200);self.send_header('Content-Length',str(len(body)));self.end_headers();self.wfile.write(body)
 def log_message(self,*args):pass
server=ThreadingHTTPServer(('127.0.0.1',0),Handler);threading.Thread(target=server.serve_forever,daemon=True).start()
with tempfile.TemporaryDirectory(prefix='lumo-usb-check-') as td:
 mon=str(Path(td)/'monitor.sock');port=ctx['free_port']()
 cmd=[qemu]+shlex.split(os.environ.get('QEMU_EXTRA_ARGS',''))+['-display','none','-snapshot','-cpu','max,+rdrand','-m','64M','-vga','std','-rtc','base=utc','-boot','order=c','-usb','-drive','if=none,id=usb,file='+str(Path(args.image).resolve())+',format=raw','-device','usb-storage,drive=usb,bootindex=1','-netdev','user,id=net0','-device',args.card+',netdev=net0,romfile=','-gdb','tcp:127.0.0.1:%d'%port,'-monitor','unix:'+mon+',server=on,wait=off']
 vm=subprocess.Popen(cmd,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
 try:
  time.sleep(22)
  if vm.poll() is not None:raise RuntimeError(vm.stderr.read().decode(errors='replace'))
  g=ctx['Gdb'](port,root)
  assert g.read(0x6810,4)==b'LUSB'
  count=struct.unpack('<H',g.read(0x6814,2))[0];assert 33<=count<=640
  name=0x1c01000;buf=0x1c20000;result=0x1c10000
  for path in ['/Programs/libo.lxe','/Programs/imgdec.mod','/Programs/viewer.lxe','/Programs/netrtl.mod']:
   g.write(name,path.encode()+b'\0');assert g.call('fs_read',[name,buf,64])==64,path
  assert g.call('e1000_status',[])==0
  urls=['http://10.0.2.2:%d/'%server.server_port]
  if args.public:urls.append('http://aweasoft.xsph.ru/news/')
  for url in urls:
   g.write(name,url.encode()+b'\0');g.write(result,bytes(256));status=g.call('net_http_get_into',[name,result,buf,65536]);headers=g.read(result,128)
   assert status==0 and b'200 OK' in headers,(url,status,headers)
  g.close();print('PASS QEMU USB boot, RAM apps, '+args.card+' HTTP'+('/public DNS' if args.public else '')+' using RDRAND')
 finally:
  vm.terminate()
  try:vm.wait(timeout=5)
  except subprocess.TimeoutExpired:vm.kill();vm.wait()
server.shutdown();server.server_close()
