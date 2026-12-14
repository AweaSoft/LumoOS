import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile
import time
root=Path(__file__).resolve().parent.parent
helper=(root/'tools/check_tls12_guest_probe.py').read_text();context={'__file__':str(root/'tools/check_tls12_guest_probe.py')};exec(helper[:helper.index('\ndef server(')],context)
with tempfile.TemporaryDirectory(prefix='lumo-desktop-floppy-') as directory:
 d=Path(directory);src=d/'project';fake=d/'fake';fake.mkdir()
 def ignore(path,names):return {n for n in names if Path(n).suffix.lower() in {'.img','.o','.elf','.bin','.lxe','.pcap','.pyc'} or n=='__pycache__'}
 shutil.copytree(root,src,ignore=ignore);(fake/'qemu-system-i386').write_text('#!/bin/sh\nexit 0\n');(fake/'qemu-system-i386').chmod(0o755)
 env=os.environ.copy();env['PATH']=str(fake)+os.pathsep+env.get('PATH','')
 subprocess.run(['sh','run.sh'],cwd=src,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,check=True,timeout=120)
 port=context['free_port']();qemu=os.environ.get('QEMU_BINARY') or shutil.which('qemu-system-i386')
 cmd=[qemu]+shlex.split(os.environ.get('QEMU_EXTRA_ARGS',''))+['-display','none','-snapshot','-m','64M','-vga','std','-rtc','base=utc','-boot','order=c','-drive','file='+str(src/'lumo.img')+',format=raw,if=ide,index=0','-drive','file='+str(src/'lumo-data.img')+',format=raw,if=ide,index=1','-drive','file='+str(src/'lumo-floppy-rng.img')+',format=raw,if=floppy','-object','rng-random,id=hostrng,filename=/dev/urandom','-device','virtio-rng-pci,rng=hostrng,disable-modern=on','-netdev','user,id=net0','-device','e1000,netdev=net0,romfile=','-gdb','tcp:127.0.0.1:%d'%port]
 vm=subprocess.Popen(cmd,env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
 try:
  time.sleep(17);assert vm.poll() is None
  g=context['Gdb'](port,src);name=0x1c01000;buffer=0x1c20000
  for target,source in [('/Programs/libo.lxe','libo.lxe'),('/Programs/lext.lxe','lext.lxe'),('/Programs/lumtab.lxe','lumtab.lxe'),('/Programs/fileman.lxe','fileman.lxe'),('/Programs/calc.lxe','calc.lxe'),('/Programs/clock.lxe','clock.lxe'),('/Programs/netcfg.lxe','netcfg.lxe'),('/Programs/viewer.lxe','viewer.lxe'),('/Programs/imgdec.mod','imgdec.mod')]:
   expected=(src/source).read_bytes();g.write(name,target.encode()+b'\0');size=g.call('fs_read',[name,buffer,65536]);assert size==len(expected) and g.read(buffer,size)==expected,(target,size)
  g.write(name,b'tabpoint.lxe\0');assert g.call('fat12_import',[name])==0
  expected=(src/'tabpoint.lxe').read_bytes();size=g.call('fs_read',[name,buffer,65536]);assert size==len(expected) and g.read(buffer,size)==expected
  g.close();print('PASS fresh QEMU floppy: current Libo/Lext/LumTab/FileMan/Calculator/Clock/Network Settings/Image Viewer/decoder imported and TabPoint manually imported byte-for-byte',flush=True)
 finally:
  vm.terminate()
  try:vm.wait(timeout=5)
  except subprocess.TimeoutExpired:vm.kill();vm.wait()
