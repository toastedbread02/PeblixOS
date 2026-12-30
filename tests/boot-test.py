#!/usr/bin/env python3
"""Boots the ISO in QEMU, saves screenshots, passes when the OS reports a successful boot."""
import os, socket, subprocess, sys, time
iso = sys.argv[1]; out = sys.argv[2] if len(sys.argv) > 2 else 'test-output'
timeout = int(os.environ.get('TIMEOUT', 240)); os.makedirs(out, exist_ok=True)
log, sock = f'{out}/serial.log', '/tmp/peblix-qemu.sock'
accel = ['-enable-kvm'] if os.access('/dev/kvm', os.W_OK) else []
fw = ['-bios', os.environ['BIOS']] if os.environ.get('BIOS') else []
q = subprocess.Popen(['qemu-system-x86_64', '-m', '2048', '-cdrom', iso, '-vga', 'none', '-device', 'virtio-vga',
    '-display', 'none', '-serial', f'file:{log}', '-monitor', f'unix:{sock},server,nowait', '-no-reboot', *accel, *fw])
time.sleep(2); m = socket.socket(socket.AF_UNIX); m.connect(sock)
start, n, ok, after = time.time(), 0, False, 0
try:
    while time.time() - start < timeout and after < 3:
        time.sleep(float(os.environ.get('EVERY', 3)))
        m.sendall(f'screendump {os.path.abspath(out)}/{n:03}.ppm\n'.encode()); n += 1
        ok = ok or (os.path.exists(log) and b'PEBLIX-BOOT-OK' in open(log, 'rb').read())
        after += ok
finally:
    q.kill()
print(('PASS' if ok else 'FAIL') + f' after {time.time()-start:.0f}s, {n} screenshots in {out}/')
sys.exit(0 if ok else 1)
