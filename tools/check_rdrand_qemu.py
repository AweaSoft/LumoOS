"""Check crypto_random with/without CPU RDRAND and without virtio-rng.
Requires a built kernel. QEMU_BINARY can point to qemu-system-i386; custom
QEMU_EXTRA_ARGS may supply e.g. its -L firmware directory.
"""
import os, shlex, shutil, subprocess, time
from pathlib import Path
root = Path(__file__).resolve().parent.parent
helper = root / 'tools/check_tls12_guest_probe.py'
namespace = {'__file__': str(helper)}
text = helper.read_text()
exec(text[:text.index('\ndef server(')], namespace)
qemu = os.environ.get('QEMU_BINARY') or shutil.which('qemu-system-i386')
if not qemu: raise SystemExit('qemu-system-i386 is required')
if not (root/'kernel.elf').exists() or not (root/'lumo.img').exists():
    raise SystemExit('Build kernel.elf and lumo.img before running this test')
for cpu, expected in [('max,+rdrand', 0), ('max,-rdrand', -1)]:
    port = namespace['free_port']()
    cmd = [qemu] + shlex.split(os.environ.get('QEMU_EXTRA_ARGS', '')) + [
        '-display','none','-snapshot','-cpu',cpu,'-m','64M','-vga','std','-boot','c',
        '-drive','file='+str(root/'lumo.img')+',format=raw,if=ide,index=0',
        '-gdb','tcp:127.0.0.1:'+str(port)]
    vm = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    try:
        time.sleep(12)
        if vm.poll() is not None: raise RuntimeError(vm.stderr.read().decode(errors='replace'))
        g = namespace['Gdb'](port, root)
        addr = 0x1c20000
        g.write(addr, bytes([0xaa])*33)
        result = g.call('crypto_random',[addr,33])
        data = g.read(addr,33)
        assert result == expected, (cpu,result)
        if expected: assert data == bytes(33), (cpu,data.hex())
        else: assert data not in (bytes(33), bytes([0xaa])*33)
        g.close()
        print('PASS QEMU',cpu, 'result',result, 'output', 'wiped' if expected else 'filled')
    finally:
        vm.terminate()
        try: vm.wait(timeout=5)
        except subprocess.TimeoutExpired: vm.kill(); vm.wait()
