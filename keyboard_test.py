"""Test Native keyboard shortcuts through USB HID and PS/2 using private disks."""
import argparse
import mmap
from pathlib import Path
import shutil
import tempfile
import time

from PIL import Image

from desktop_test import BLUE, LIGHT, PAPER
from export import latest
from ssd_test import capture, guest


def windows_key(q, device):
    def launcher(p):
        return p((120, 270)) == LIGHT

    q.wait('Files at boot', lambda p: p((850, 310)) == BLUE, 45)
    time.sleep(.8)
    q.keys('meta_l')
    q.wait('left Win opens menu', launcher)
    capture(q, device + '-win')
    q.keys('meta_r')
    q.wait('right Win closes menu', lambda p: not launcher(p))
    q.keys('meta_l-d')
    q.wait('Win+D hides windows without menu', lambda p: not launcher(p) and p((850, 310)) != BLUE)
    q.keys('meta_l-d')
    q.wait('Win+D restores windows without menu', lambda p: not launcher(p) and p((850, 310)) == BLUE)
    print('PASS', device, 'left and right Win, Win+D', flush=True)


def held_delete(q, device):
    # The maximized terminal at 1280x800 has a 9x18 font. Moving the
    # caret to column zero leaves the rightmost intact glyph easy to find.
    def count(p):
        return sum(any(p((48 + col*9 + x, y)) != PAPER
                       for x in range(2, 9) for y in range(640, 658))
                   for col in range(12))

    def event(down):
        q.request('input-send-event', events=[
            {'type': 'key', 'data': {'down': down, 'key': {'type': 'qcode', 'data': 'delete'}}}])

    def hold(label, check):
        event(True)
        try:
            q.wait(label, lambda p: p((48, 640)) == BLUE and check(count(p)))
        finally:
            event(False)

    q.keys(*'xxxxxxxxxxxx', 'ctrl-a')
    q.wait('twelve letters', lambda p: p((48, 640)) == BLUE and count(p) == 12)
    hold('plain Delete repeats', lambda n: 0 < n <= 9)
    # Allow for in-flight keyboard reports on a loaded TCG host. After
    # settling, the remaining text must survive multiple repeat intervals.
    time.sleep(.4)
    q.wait('some letters left on release', lambda p: 0 < count(p) <= 9)
    with Image.open(q.frame) as frame:
        remaining = count(frame.getpixel)
    time.sleep(.7)
    q.wait('release stops deletion', lambda p: count(p) == remaining, 1)
    hold('second hold empties the line', lambda n: n == 0)
    print('PASS', device, 'held Delete, release mid-line and repeat', flush=True)


def write_samples(q, device):
    q.keys('f4', 'f11')
    def caret(label, text):
        q.wait(label, lambda p: p((48 + 9*len(text), 640)) == BLUE)
    caret('maximized terminal', '')
    held_delete(q, device)
    # F7 must leave English active. Caps Lock reverses letter case only,
    # including Cyrillic letters mapped to punctuation keys, such as Ё.
    q.keys(*'write alpha ', 'a', 'shift-a', 'caps_lock', 'a', 'shift-a', '1',
           'shift-1', 'caps_lock', 'a', 'f7', 'g', 'alt-shift', 'g',
           'shift_r-g', 'caps_lock', 'g', 'shift-g', 'grave_accent',
           'shift-grave_accent', 'caps_lock', 'g')
    caret('complete Russian sample', 'write alpha aAAa1!agпППпЁёп')
    capture(q, device + '-russian')
    q.keys('shift_r-alt_r', 'a', 'ret')
    # One plain Delete removes exactly one UTF-8 character.
    q.keys(*'write single ', 'alt-shift', 'g', 'grave_accent', 'semicolon',
           'alt-shift', 'left', 'left', 'delete', 'ret')
    # At the start of a word Ctrl+Delete removes that word and the
    # following separator. At end of input it removes the previous word.
    q.keys(*'write forward ', 'alt-shift', *'g ghbdtn ', 'alt-shift', 'y',
           'ctrl-left', 'ctrl-left', 'ctrl-delete', 'ret')
    q.keys(*'write last ok junk', 'ctrl_r-delete', 'x')
    caret('right Ctrl+Delete and insertion', 'write last okx')
    q.keys('ret', *'sync')
    caret('ready to sync', 'sync')
    q.keys('ret')
    caret('prompt after sync', '')
    capture(q, device + '-words')
    q.request('quit')


def run(device):
    with tempfile.TemporaryDirectory() as work:
        folder = Path(work)
        disk = folder / 'keyboard.raw'
        shutil.copyfile('reference.raw', disk)
        with guest(folder, 'ahci', disk, tablet=True, ps2=device == 'ps2') as q:
            q.key_delay = .3
            windows_key(q, device)
            write_samples(q, device)
        with disk.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as raw:
            entries = latest(raw)[1]
            for name, value in {'alpha': 'aAAa1!agпППпЁёпa', 'single': 'пж',
                                'forward': 'п y', 'last': 'okx'}.items():
                assert name in entries, (device, name, list(entries))
                start, size = entries[name]
                data = raw[start:start+size]
                assert data == value.encode(), (device, name, data, value)
        print('PASS', device, 'stored UTF-8 bytes for Caps Lock, Shift, Alt+Shift, Delete and Ctrl+Delete')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('device', choices=('xhci', 'ps2', 'all'), nargs='?', default='all')
    device = parser.parse_args().device
    for target in ('xhci', 'ps2') if device == 'all' else [device]:
        run(target)
