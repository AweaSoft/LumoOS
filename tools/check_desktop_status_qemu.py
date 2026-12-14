from pathlib import Path
import os
import re
import shlex
import socket
import subprocess
import tempfile
import time

root = Path(__file__).resolve().parent.parent
symbols = {}
for line in subprocess.check_output(['nm', '-n', str(root / 'kernel.elf')], text=True).splitlines():
    parts = line.split()
    if len(parts) == 3:
        symbols[parts[2]] = int(parts[0], 16)

with tempfile.TemporaryDirectory() as temp:
    monitor = str(Path(temp) / 'monitor.sock')
    env = os.environ.copy()
    command = [os.environ.get('QEMU_BINARY', 'qemu-system-i386')] + shlex.split(os.environ.get('QEMU_EXTRA_ARGS', '')) + [
        '-display', 'none', '-snapshot', '-m', '64M', '-vga', 'std', '-rtc', 'base=utc',
        '-boot', 'order=c', '-drive', 'file=' + str(root / 'lumo.img') + ',format=raw,if=ide,index=0',
        '-drive', 'file=' + str(root / 'lumo-data.img') + ',format=raw,if=ide,index=1',
        '-object', 'rng-random,id=hostrng,filename=/dev/urandom', '-device', 'virtio-rng-pci,rng=hostrng,disable-modern=on',
        '-netdev', 'user,id=net0', '-device', 'e1000,id=nic0,netdev=net0,romfile=',
        '-monitor', 'unix:' + monitor + ',server=on,wait=off']
    proc = subprocess.Popen(command, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    try:
        time.sleep(15)
        assert proc.poll() is None
        conn = socket.socket(socket.AF_UNIX)
        conn.settimeout(10)
        conn.connect(monitor)
        def receive():
            output = b''
            while b'(qemu)' not in output:
                data = conn.recv(4096)
                if not data:
                    raise RuntimeError('monitor disconnected')
                output += data
            return output.decode(errors='replace')
        receive()
        def send(command):
            conn.sendall((command + '\n').encode())
            return receive()
        def value(name):
            output = send('xp /1bx 0x%x' % symbols[name])
            match = re.search(r'(?:0x)?[0-9a-f]+:\s+0x([0-9a-f]+)', output)
            assert match, output
            return int(match.group(1), 16)
        assert value('network_known') == 1 and value('network_link') == 1
        result = send('set_link nic0 off')
        assert 'not found' not in result.lower(), result
        time.sleep(6)
        assert value('network_link') == 0
        send('set_link nic0 on')
        time.sleep(6)
        assert value('network_link') == 1
        print('PASS QEMU: adapter up, down, up; status updates within 5-second poll')
        conn.close()
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
