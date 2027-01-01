#!/usr/bin/env python3
"""Boots the ISO in QEMU, saves screenshots. Passes when the OS reports a successful boot,
the desktop appears, its terminal window can be dragged, the dock icon opens a second one, a window edge resizes it, and Files and Settings open from the dock.
It first clicks through the setup screen."""
import json, os, re, socket, subprocess, sys, time
iso = sys.argv[1]; out = sys.argv[2] if len(sys.argv) > 2 else 'test-output'
timeout = int(os.environ.get('TIMEOUT', 240)); os.makedirs(out, exist_ok=True)
log, sock = f'{out}/serial.log', '/tmp/peblix-qemu.sock'
accel = ['-enable-kvm'] if os.access('/dev/kvm', os.W_OK) else []
fw = ['-bios', os.environ['BIOS']] if os.environ.get('BIOS') else []
q = subprocess.Popen(['qemu-system-x86_64', '-m', '2048', '-cdrom', iso, '-vga', 'none', '-device', 'virtio-vga',
    '-display', 'none', '-serial', f'file:{log}', '-no-reboot', '-device', 'qemu-xhci', '-device', 'usb-tablet',
    '-qmp', f'unix:{sock}.qmp,server,nowait', *accel, *fw])
time.sleep(2)
p = socket.socket(socket.AF_UNIX); p.connect(sock + '.qmp'); qmp = p.makefile('rw')

def command(name, **args):
    qmp.write(json.dumps({'execute': name, 'arguments': args}) + '\n'); qmp.flush()
    while True:
        reply = json.loads(qmp.readline())
        if 'return' in reply or 'error' in reply:
            assert 'error' not in reply, reply
            return

qmp.readline(); command('qmp_capabilities')
TITLEBAR = bytes((95, 143, 153))
BUTTON = bytes((212, 244, 246))
NEXT = bytes((120, 205, 214))
n = 0

def screen():
    """(width, height, rgb) of a fresh screenshot."""
    global n
    path = f'{os.path.abspath(out)}/{n:03}.ppm'; n += 1
    command('screendump', filename=path)
    data = open(path, 'rb').read()
    head = re.match(rb'P6\s+(\d+)\s+(\d+)\s+255\s', data)
    return int(head[1]), int(head[2]), data[head.end():]

def window(shot):
    """Top-left corner of the title bar, or None if there's no desktop with a window."""
    w, h, rgb = shot
    for y in range(h):
        row = rgb[y*w*3:(y+1)*w*3]
        for x in range(w):
            if row[x*3:x*3+3] == TITLEBAR and row[x*3:x*3+60] == TITLEBAR*20: return x, y

def next_button(shot):
    """A point inside the setup screen's Next/Start button, or None."""
    w, _, rgb = shot
    at = rgb.rfind(NEXT * 60)  # lowest match: selected list entries share the accent colour
    if at >= 0: return at // 3 % w + 5, at // 3 // w - 5

def title_width(shot, corner):
    w, _, rgb = shot
    x, y = corner
    return rgb[(y*w+x)*3:(y+1)*w*3].count(TITLEBAR)

def panel_button(shot):
    """A point inside the dock's Terminal icon, or None."""
    w, h, rgb = shot
    top = h - 100
    at = rgb[w*top*3:].find(BUTTON * 40)
    if at >= 0: return at // 3 % w + 8, top + at // 3 // w + 3

def mouse(shot, x, y, down=None):
    w, h, _ = shot
    events = [{'type': 'abs', 'data': {'axis': a, 'value': int(v * 32767 / size)}} for a, v, size in (('x', x, w), ('y', y, h))]
    if down is not None: events.append({'type': 'btn', 'data': {'down': down, 'button': 'left'}})
    command('input-send-event', events=events); time.sleep(1)

start, booted, ok = time.time(), False, False
try:
    while time.time() - start < timeout and not ok:
        time.sleep(float(os.environ.get('EVERY', 3)))
        shot = screen()
        booted = booted or (os.path.exists(log) and b'PEBLIX-BOOT-OK' in open(log, 'rb').read())
        spot = next_button(shot) if booted else None
        if spot:
            mouse(shot, *spot); mouse(shot, *spot, True); mouse(shot, *spot, False); time.sleep(3)
            continue
        before = booted and window(shot)
        if before:
            time.sleep(5); shot = screen(); before = window(shot)
            x, y = before[0] + 60, before[1] + 12
            mouse(shot, x, y); mouse(shot, x, y, True); mouse(shot, x + 100, y + 50); mouse(shot, x + 200, y + 100)
            mouse(shot, x + 200, y + 100, False); time.sleep(3)
            after = window(screen())
            print(f'window title bar: {before} -> {after}')
            ok = bool(after) and abs(after[0]-before[0]-200) <= 4 and abs(after[1]-before[1]-100) <= 4
            shot = screen(); spot = panel_button(shot)
            print(f'dock icon: {spot}')
            if ok and spot:
                old = window(shot)
                mouse(shot, *spot); mouse(shot, *spot, True); mouse(shot, *spot, False); time.sleep(10)
                new = window(screen())  # only the focused window has the bright title bar
                print(f'focused window after dock click: {old} -> {new}')
                ok = bool(new) and abs(new[0]-old[0]) + abs(new[1]-old[1]) > 40
            else: ok = False
            if ok:
                shot = screen(); corner = window(shot); wide = title_width(shot, corner)
                x, y = corner[0] + wide + 2, corner[1] + 150
                mouse(shot, x, y); mouse(shot, x, y, True); mouse(shot, x + 60, y); mouse(shot, x + 120, y)
                mouse(shot, x + 120, y, False); time.sleep(8)
                shot = screen(); now = window(shot)
                grown = title_width(shot, now) - wide if now else 0
                print(f'resize: width grew by {grown}, corner {corner} -> {now}')
                ok = bool(now) and grown > 80 and abs(now[0]-corner[0]) <= 2 and abs(now[1]-corner[1]) <= 2
                if ok:  # second dock icon
                    spot = (spot[0] + 68, spot[1])
                    mouse(screen(), *spot); mouse(screen(), *spot, True); mouse(screen(), *spot, False); time.sleep(20)
                    files = window(screen())
                    print(f'Files window: {now} -> {files}')
                    ok = bool(files) and files != now
                if ok:  # third dock icon
                    spot = (spot[0] + 68, spot[1])
                    mouse(screen(), *spot); mouse(screen(), *spot, True); mouse(screen(), *spot, False); time.sleep(20)
                    settings = window(screen())
                    print(f'Settings window: {files} -> {settings}')
                    ok = bool(settings) and settings != files
            if not ok: break
finally:
    q.kill()
print(('PASS' if ok else 'FAIL') + f' after {time.time()-start:.0f}s, booted={booted}, {n} screenshots in {out}/')
sys.exit(0 if ok else 1)
