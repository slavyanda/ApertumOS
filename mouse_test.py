"""Headless end-to-end input checks against freshly built VM/PC images.

QEMU std VGA, OVMF, 1280x800. No guest instrumentation or network.
The optional xhci-ide target uses a temporary snapshot of reference.raw.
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
    key_delay = .19

    def __init__(self, sock, directory):
        self.socket = sock
        self.stream = sock.makefile('rb')
        self.removed = set()
        self.resets = 0
        self.frame = str(directory / 'frame.ppm')
        if 'QMP' not in json.loads(self.stream.readline()):
            raise RuntimeError("Missing QMP greeting")
        self.request('qmp_capabilities')

    def request(self, command, **args):
        msg = {'execute': command, 'arguments': args}
        self.socket.sendall(json.dumps(msg).encode() + b'\n')
        while True:
            result = json.loads(self.stream.readline())
            if result.get('event') == 'RESET' and result['data']['guest']:
                self.resets += 1
            if result.get('event') == 'DEVICE_DELETED':
                self.removed.add(result['data'].get('device'))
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

    def detach(self, device):
        self.request('device_del', id=device)
        deadline = time.monotonic() + 5
        while device not in self.removed:
            if time.monotonic() >= deadline:
                raise AssertionError(f'No deletion event for {device}')
            time.sleep(.1)
            self.request('query-status')

    def keys(self, *names):
        for name in names:
            if name == ' ':
                name = 'spc'
            self.hmp(f'sendkey {name} 65')
            time.sleep(self.key_delay)

    def click(self, button='left'):
        self.button(button, True)
        self.button(button, False)


def wait_shell(q, before=None):
    # The RESET event can arrive before firmware has cleared the previous
    # desktop. On a cold desktop the two running-app indicators are absent.
    def ready(p):
        return ((before is None or q.resets > before)
                and p((100, 744)) == p((1100, 744)) == (228, 237, 247)
                and all(p((x, 791))[0] > 170 for x in (655, 751)))
    q.wait('desktop taskbar', ready, 90)
    time.sleep(.5)


def boot_files(q, before=None):
    wait_shell(q, before)
    q.keys('f2')
    q.wait('open Files', lambda p: p((850, 310)) == (18, 101, 197))
    time.sleep(.5)


def wait_pointer(q, x, y):
    # The emulated USB mouse may merge adjacent relative motion reports.
    # Check that the pointer arrived before starting a new gesture.
    q.wait(f'cursor at ({x},{y})', lambda p: p((x, y)) == (244, 248, 252)
           and p((x+2, y+7)) == (20, 40, 68))


def check_input(q, device):
    tablet = device in ('tablet', 'virtio', 'xhci-tablet')
    usb = device in ('mouse', 'tablet')
    blue = (18, 101, 197)
    active = (23, 49, 75)
    if usb:
        # Firmware can spend tens of seconds at the TianoCore splash
        # on shared hosts using software emulation.
        q.wait('PC picker', lambda p: p((300, 410)) == active, 90)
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
    boot_files(q)
    if tablet:
        q.move(800, 420, True)
    else:
        q.move(-266, -113)
    wait_pointer(q, 800, 420)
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
    wait_pointer(q, 800, 200)
    q.button('left', True)
    if tablet:
        q.move(700, 150, True)
    else:
        q.move(-100, -50)
    wait_pointer(q, 700, 150)
    q.wait('Files moving during drag', lambda p: p((750, 260)) == blue)
    q.button('left', False)
    q.wait('drag Files', lambda p: p((750, 260)) == blue)
    if tablet:
        q.move(385, 772, True)
    else:
        q.move(-315, 622)
    wait_pointer(q, 385, 772)
    q.click()
    q.wait('launcher open', lambda p: p((640, 207)) == blue)
    q.click()
    q.wait('launcher closed', lambda p: p((640, 207)) != blue)
    if tablet:
        q.move(110, 150, True)
    else:
        q.move(-275, -622)
    wait_pointer(q, 110, 150)
    q.click('right')
    q.wait('context menu after release', lambda p: p((750, 260)) == blue
           and p((320, 175)) == (228, 237, 247))
    print(f'PASS {device}: movement, wheel, drag, launcher open/close, right click',
          flush=True)


def check_native(q, device, trace):
    blue = (18, 101, 197)
    # The only input path after ExitBootServices is the guest's xHCI driver.
    q.keys('esc')
    q.wait('USB keyboard', lambda p: p((320, 175)) != (228, 237, 247))
    if device == 'xhci-usb':
        q.detach('stick')
        time.sleep(1)
    if device == 'xhci-mouse':
        # Force both the interrupt ring and the event ring to wrap. Count
        # actual completions (relative motion can be coalesced by QEMU).
        offset = trace.stat().st_size
        for _ in range(320):
            q.hmp('mouse_move 1 0')
            time.sleep(.10)  # Space reports to avoid coalescing under TCG.
        q.wait('cursor after ring wrap', lambda p: p((430, 150)) == (244, 248, 252))
        events = trace.read_bytes()[offset:]
        count = events.count(b'ER_TRANSFER, CC_SUCCESS') + events.count(b'ER_TRANSFER, CC_SHORT_PACKET')
        if count <= 256 or b'idx 0,' not in events:
            raise AssertionError(f'Only {count} transfers or no event ring wrap')
        print(f'PASS ring wrap, {count} transfers', flush=True)
    if device != 'xhci-tablet':
        q.button('left', True)
        q.detach('pointer')
        time.sleep(.8)
        if q.request('query-mice'):
            raise AssertionError('USB mouse was not detached')
        q.request('device_add', driver='usb-mouse', id='pointer', bus='xhci.0')
        time.sleep(1)
        q.move(-600, -300)
        q.move(385, 772)
        wait_pointer(q, 385, 772)
        q.click()
        q.wait('click after reconnect', lambda p: p((640, 207)) == blue)
        q.click()
        q.wait('close after reconnect', lambda p: p((640, 207)) != blue)
        print('PASS unplug with button down, reconnect and click', flush=True)
    q.keys('f4', *'input', 'ret', *'mem', 'ret', *'passed')
    # Compare "passed" in the self-test result to the same word typed at
    # the prompt. The text is rendered by the guest, using its chosen TTF.
    # The terminal occupies the same frame as the dragged Files tab.
    origin = (352, 126)
    def passed(p, column=13):
        def word(x, y):
            return [p((x + i, y + j)) for j in range(18) for i in range(54)]
        left, top = origin
        reference = word(left + 48, top + 340)
        return len(set(reference)) > 2 and word(left + 28 + column*9, top + 300) == reference
    q.wait('mem self-test', passed)
    if device == 'xhci-usb':
        q.keys(*(['backspace'] * 6), *'write proof passed', 'ret',
               *'sync', 'ret', *'cat proof', 'ret', *'passed')
        q.wait('read file in Live RAM', lambda p: passed(p, 0))
        print('PASS boot stick detached, Live file write, sync and read', flush=True)
    q.keys(*(['backspace'] * 6))
    if device == 'xhci-ide':
        q.keys(*'write proof passed', 'ret', *'sync', 'ret')
    if device in ('xhci-tablet', 'xhci-ide'):
        before = q.resets
        q.keys(*'reboot', 'ret', 'ret')
        boot_files(q, before)
        origin = (452, 176)
        q.keys('f4')
        print('PASS guest reset and second boot', flush=True)
    if device == 'xhci-ide':
        q.keys(*'cat proof', 'ret', *'passed')
        q.wait('read file from IDE after reboot', lambda p: passed(p, 0))
        q.keys(*(['backspace'] * 6))
        print('PASS IDE file write, sync, reboot and read via USB keyboard', flush=True)
    q.keys(*'shutdown', 'ret', 'ret')
    while True:
        event = json.loads(q.stream.readline())
        if event.get('event') == 'SHUTDOWN':
            if event['data']['reason'] != 'guest-shutdown':
                raise AssertionError(event)
            break
    print(f'PASS {device}: USB keyboard, memory check, guest ACPI power off', flush=True)


def run(device):
    ovmf = Path(os.environ.get('OVMF', '/usr/share/OVMF'))
    native = device.startswith('xhci-')
    machine = 'q35,i8042=off' if native else 'q35'
    if device == 'xhci-ide':
        machine = 'pc,i8042=off'
    mib = {'xhci-tablet': '4608', 'xhci-usb': '768'}.get(device, '1536')
    cmd = ['qemu-system-x86_64', '-machine', machine, '-m', mib,
           '-vga', 'std', '-display', 'none', '-net', 'none',
           '-drive', f'if=pflash,readonly=on,format=raw,file={ovmf}/OVMF_CODE_4M.fd',
           '-drive', f'if=pflash,snapshot=on,format=raw,file={ovmf}/OVMF_VARS_4M.fd']
    for key in ('BIOS', 'QDIR'):
        if os.getenv(key):
            cmd.extend(['-L', os.environ[key]])
    if native:
        pointer = 'tablet' if device == 'xhci-tablet' else 'mouse'
        cmd += ['-device', 'qemu-xhci,id=xhci',
                '-device', 'usb-kbd,id=keyboard,bus=xhci.0',
                '-device', f'usb-{pointer},id=pointer,bus=xhci.0']
        if device == 'xhci-ide':
            cmd += ['-cpu', 'max', '-drive', 'file=reference.raw,format=raw,if=ide,index=0,snapshot=on']
        elif device == 'xhci-usb':
            cmd += ['-drive', 'file=ApertumOS-Native09-USB.img,format=raw,if=none,snapshot=on,id=usb',
                    '-device', 'usb-storage,id=stick,drive=usb,bus=xhci.0']
        else:
            cmd += ['-cdrom', 'ApertumOS-0.7.7.1-Live-x86_64.iso']
    elif device in ('ps2', 'virtio'):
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
        trace = Path(tmp) / 'trace.log'
        if device == 'xhci-mouse':
            cmd += ['-trace', f'enable=usb_xhci_queue_event,file={trace}']
        proc = subprocess.Popen(cmd + ['-qmp', 'unix:' + path])
        try:
            sock, _ = server.accept()
            with sock:
                sock.settimeout(10)
                monitor = Monitor(sock, Path(tmp))
                check_input(monitor, device)
                if native:
                    mice = monitor.request('query-mice')
                    if len(mice) != 1 or mice[0]['name'] != 'QEMU HID ' + pointer.title():
                        raise AssertionError(mice)
                    check_native(monitor, device, trace)
                    if proc.wait(timeout=10) != 0:
                        raise AssertionError('Unexpected exit status')
                else:
                    monitor.request('quit')
        finally:
            if proc.poll() is None:
                proc.terminate()
            proc.wait(timeout=10)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    devices = ('ps2', 'virtio', 'mouse', 'tablet', 'xhci-mouse', 'xhci-tablet', 'xhci-usb')
    parser.add_argument('device', choices=devices + ('all', 'xhci-ide'),
                        nargs='?', default='ps2')
    target = parser.parse_args().device
    for device in (devices if target == 'all' else [target]):
        run(device)
