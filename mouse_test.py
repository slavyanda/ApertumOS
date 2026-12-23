"""Headless end-to-end input checks against freshly built VM/PC Live images.

QEMU std VGA, OVMF, 1280x800. No guest instrumentation, guest disks or network.
"""
import argparse
import json
import os
from pathlib import Path
import socket
import subprocess
import tempfile
import time

from PIL import Image


class Monitor:
    def __init__(self, sock, directory):
        self.socket = sock
        self.stream = sock.makefile('rb')
        self.frame = str(directory / 'frame.ppm')
        if 'QMP' not in json.loads(self.stream.readline()):
            raise RuntimeError("Missing QMP greeting")
        self.request('qmp_capabilities')

    def request(self, command, **args):
        msg = {'execute': command, 'arguments': args}
        self.socket.sendall(json.dumps(msg).encode() + b'\n')
        while True:
            result = json.loads(self.stream.readline())
            if 'error' in result:
                raise RuntimeError(result['error'])
            if 'return' in result:
                return result['return']

    def hmp(self, command):
        result = self.request('human-monitor-command', **{'command-line': command})
        if result.strip():
            raise RuntimeError(result)

    def wait(self, label, check, timeout=10):
        deadline = time.monotonic() + timeout
        while True:
            self.request('screendump', filename=self.frame)
            with Image.open(self.frame) as image:
                if image.size == (1280, 800) and check(image.getpixel):
                    return
                if time.monotonic() >= deadline:
                    raise AssertionError(f'{label} timeout, last frame {image.size}')
            time.sleep(.12)

    def move(self, x, y, absolute=False):
        if absolute:
            self.request('input-send-event', events=[
                {'type': 'abs', 'data': {'axis': a, 'value': round(v * 32767 / hi)}}
                for a, v, hi in [('x', x, 1279), ('y', y, 799)]])
        else:
            while x or y:
                dx, dy = [max(-95, min(95, value)) for value in (x, y)]
                self.hmp(f'mouse_move {dx} {dy}')
                x -= dx
                y -= dy
                time.sleep(.09)
        time.sleep(.2)

    def button(self, button, down):
        self.request('input-send-event', events=[
            {'type': 'btn', 'data': {'button': button, 'down': down}}])
        time.sleep(.22)

    def click(self, button='left'):
        self.button(button, True)
        self.button(button, False)


def check_input(q, device):
    tablet = device in ('tablet', 'virtio')
    usb = device in ('mouse', 'tablet')
    blue = (18, 101, 197)
    active = (23, 49, 75)
    if usb:
        q.wait('PC picker', lambda p: p((300, 410)) == active, 30)
        name = 'QEMU HID Tablet' if tablet else 'QEMU HID Mouse'
        index = next(m['index'] for m in q.request('query-mice') if m['name'] == name)
        q.hmp(f'mouse_set {index}')
        if not any(m['current'] and m['index'] == index for m in q.request('query-mice')):
            raise AssertionError(f'Could not select {name}')
        # Hover tile 2, then boot tile 1 using only the selected USB pointer.
        if tablet:
            q.move(420, 449, True)
        else:
            q.move(-220, 49)
        q.wait('hover Safe graphics', lambda p: p((448, 410)) == active)
        if tablet:
            q.move(280, 449, True)
        else:
            q.move(-140, 0)
        q.wait('hover Live', lambda p: p((300, 410)) == active)
        q.click()
    q.wait('Live Files window', lambda p: p((850, 310)) == blue, 30)
    if tablet:
        q.move(800, 420, True)
    else:
        q.move(-266, -113)
    q.wait('cursor at (800,420)', lambda p: p((800, 420)) == (244, 248, 252)
           and p((802, 427)) == (20, 40, 68))
    q.click('wheel-down')
    q.wait('select second file', lambda p: p((850, 350)) == blue and p((850, 310)) != blue)
    q.click('wheel-up')
    q.wait('return to first file', lambda p: p((850, 310)) == blue)
    # Grab the title bar and move it by (-100,-50). The selected row
    # follows the window and stays put after the button is released.
    if tablet:
        q.move(800, 200, True)
    else:
        q.move(0, -220)
    q.button('left', True)
    if tablet:
        q.move(700, 150, True)
    else:
        q.move(-100, -50)
    q.button('left', False)
    q.wait('drag Files', lambda p: p((750, 260)) == blue)
    if tablet:
        q.move(10, 10, True)
    else:
        q.move(-900, -500)
    q.click()
    q.wait('launcher open', lambda p: p((120, 270)) == (228, 237, 247))
    q.click()
    q.wait('launcher closed', lambda p: p((120, 270)) != (228, 237, 247))
    if tablet:
        q.move(110, 150, True)
    else:
        q.move(110, 150)
    q.click('right')
    q.wait('context menu after release', lambda p: p((750, 260)) == blue
           and p((320, 175)) == (228, 237, 247))
    print(f'PASS {device}: Live, movement, wheel, drag, launcher open/close, right click',
          flush=True)


def run(device):
    ovmf = Path(os.environ.get('OVMF', '/usr/share/OVMF'))
    cmd = ['qemu-system-x86_64', '-machine', 'q35', '-m', '1536',
           '-vga', 'std', '-display', 'none', '-net', 'none',
           '-drive', f'if=pflash,readonly=on,format=raw,file={ovmf}/OVMF_CODE_4M.fd',
           '-drive', f'if=pflash,snapshot=on,format=raw,file={ovmf}/OVMF_VARS_4M.fd']
    for key in ('BIOS', 'QDIR'):
        if os.getenv(key):
            cmd.extend(['-L', os.environ[key]])
    if device in ('ps2', 'virtio'):
        if device == 'virtio':
            cmd += ['-device', 'virtio-tablet-pci']
        cmd += ['-cdrom', 'ApertumOS-0.7.7.1-Live-x86_64.iso']
    else:
        image = 'pc/outputs/ApertumOS-0.7.8-PC-USB-x64.img'
        cmd += ['-drive', f'file={image},format=raw,if=none,snapshot=on,id=usb',
                '-device', 'qemu-xhci', '-device', 'usb-storage,drive=usb',
                '-device', 'usb-' + device]
    with tempfile.TemporaryDirectory() as tmp, socket.socket(socket.AF_UNIX) as server:
        path = str(Path(tmp) / 'qmp.sock')
        server.bind(path)
        server.listen(1)
        server.settimeout(10)
        proc = subprocess.Popen(cmd + ['-qmp', 'unix:' + path])
        try:
            sock, _ = server.accept()
            with sock:
                sock.settimeout(10)
                monitor = Monitor(sock, Path(tmp))
                check_input(monitor, device)
                monitor.request('quit')
        finally:
            if proc.poll() is None:
                proc.terminate()
            proc.wait(timeout=10)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('device', choices=('ps2', 'virtio', 'mouse', 'tablet', 'all'),
                        nargs='?', default='ps2')
    target = parser.parse_args().device
    for device in (['ps2', 'virtio', 'mouse', 'tablet'] if target == 'all' else [target]):
        run(device)
