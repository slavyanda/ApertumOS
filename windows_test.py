"""Drive Native's window manager and long file selections via QMP.

Build reference.raw with --setup first. The guest sees only a private copy.
"""
import mmap
from pathlib import Path
import shutil
import tempfile
from mouse_test import boot_files
import time

from PIL import Image

from desktop_test import BLUE, LIGHT, click
from export import latest
from inbox import stage
from ssd_test import capture, guest


def prepare(folder):
    disk = folder / 'selection.raw'
    shutil.copyfile('reference.raw', disk)
    # Only the endpoints have short names. Their widths let us tell when
    # the last scroll step has occurred without reading desktop state.
    names = ['a.txt', *(f'member-{n:02}.txt' for n in range(1, 15)), 'z.txt']
    files = [folder / name for name in names]
    for path in files:
        path.write_bytes(path.name.encode())
    with disk.open('r+b') as f, mmap.mmap(f.fileno(), 0) as raw:
        stage(raw, files)
    return disk, {'inbox/' + name: name.encode() for name in names}


def inbox(disk):
    with disk.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as raw:
        entries = latest(raw)[1]
        assert 'inbox/' in entries and 'welcome.txt' in entries
        return {name: raw[start:start+size] for name, (start, size) in entries.items()
                if name.startswith('inbox/') and not name.endswith('/')}


def endpoint(pixel, y):
    return pixel((850, y)) == BLUE and all(
        pixel((x, v)) == BLUE for v in range(y-8, y+9) for x in range(744, 786))


def drag(q, upwards):
    start, end = (563, 311) if upwards else (311, 563)
    direction = 'up' if upwards else 'down'

    def reached(p):
        return endpoint(p, end) and all(p((850, 311+36*i)) == BLUE for i in range(8))

    q.move(885, start, True)
    q.button('left', True)
    try:
        q.wait('pressed first endpoint', lambda p: endpoint(p, start) and not endpoint(p, end))
        # One motion only. All subsequent scrolling must come from guest ticks.
        q.move(930, 296 if upwards else 578, True)
        q.wait('autoscroll ' + direction, reached, 20)
        capture(q, 'scroll-' + direction)
    finally:
        q.button('left', False)
    q.wait('range kept after release', reached)


def switch_folders(q):
    def action(y):
        click(q, 655, 772, 'right')
        q.wait('Files context menu', lambda p: p((756, 701)) == LIGHT and p((756, 661)) == LIGHT)
        click(q, 640, y+16)

    def root(p):
        return p((850, 353)) == BLUE and p((850, 389)) != BLUE

    def inbox_selected(p):
        return p((494, 358)) == BLUE and endpoint(p, 563) and all(
            p((850, 311+36*i)) == BLUE for i in range(8))

    action(605)  # New window
    q.wait('second Files window opens at root', root)
    action(565)  # Next window
    q.wait('return to scrolled inbox', inbox_selected)
    capture(q, 'folders')
    action(565)
    q.wait('root is independent of inbox', root)
    action(685)  # Close window
    q.wait('inbox still selected', inbox_selected)
    print('PASS folder, selection and scroll state across two Files windows', flush=True)


def select_files(q, disk, expected):
    boot_files(q)
    time.sleep(.8)
    click(q, 555, 355)  # Downloads (inbox)
    q.wait('imported entries', lambda p: p((494, 358)) == BLUE and endpoint(p, 311))
    drag(q, False)
    switch_folders(q)
    q.keys('delete')
    q.wait('group confirmation', lambda p: p((568, 445)) == BLUE)
    capture(q, 'batch')
    q.keys('ret')
    q.wait('empty inbox', lambda p: p((494, 358)) == BLUE and p((850, 311)) != BLUE)
    q.request('stop')
    try:
        assert inbox(disk) == {}, 'some files were not moved to trash'
    finally:
        q.request('cont')
    q.keys('b')
    q.wait('trash first page', lambda p: p((494, 538)) == BLUE and endpoint(p, 311))
    q.keys('pgdn', 'pgdn')
    q.wait('trash last page', lambda p: endpoint(p, 563))
    drag(q, True)
    q.keys('ret')
    q.wait('empty trash', lambda p: p((494, 538)) == BLUE and p((850, 311)) != BLUE)
    q.request('stop')
    try:
        assert inbox(disk) == expected, 'not all files were restored intact'
    finally:
        q.request('cont')
    print('PASS 16 files, edge autoscroll both ways, recycle and restore', flush=True)


def draft(p):
    # Find the active title underline next to the terminal icon. The
    # compositor may reposition a new window to fit the available space.
    for y in range(40, 330):
        for sample in range(120, 1120, 120):
            if p((sample, y+43)) != BLUE or p((sample, y+44)) != BLUE:
                continue
            left = sample
            while left > 0 and p((left-1, y+43)) == BLUE:
                left -= 1
            if left < 12 or p((left+2, y+18)) != (128, 218, 251):
                continue
            # Primary Terminal is the second tab of the Files frame.
            # New windows have a single tab at the origin of their frame.
            x = left - 12
            if (x, y) == (452 + 174, 176):
                x -= 174
            if p((x+48, y+340)) == BLUE:  # caret at column 0
                return ()
            if p((x+57, y+340)) == BLUE:  # one glyph and the caret
                return tuple(p((u, v)) for v in range(y+340, y+358) for u in range(x+48, x+57))
    return None


def current(q, accepted):
    q.wait('independent terminal draft', lambda p: accepted(draft(p)), 15)
    with Image.open(q.frame) as frame:
        return draft(frame.getpixel)


def dock(q, y):
    click(q, 751, 772, 'right')
    q.wait('terminal context menu', lambda p: p((852, 701)) == LIGHT and p((852, 661)) == LIGHT)
    click(q, 742, y+16)
    q.wait('terminal menu dismissed', lambda p: p((852, 701)) != LIGHT or p((852, 661)) != LIGHT)


def terminals(q):
    saved = set()
    q.keys('f4')
    for key in 'abcdef':
        if saved:
            dock(q, 645)  # New window
        current(q, lambda d: d == ())
        q.keys(key)
        active = current(q, lambda d: bool(d) and d not in saved)
        saved.add(active)
    capture(q, 'six-terminals')
    dock(q, 605)  # Next window
    active = current(q, lambda d: d in saved and d != active)
    while len(saved) > 1:
        saved.remove(active)
        dock(q, 685)
        # Closing the first Terminal tab reveals its Files sibling. Bring
        # the remaining terminal back to the front before reading its draft.
        q.keys('f4')
        active = current(q, lambda d: d in saved)
    capture(q, 'last-terminal')
    print('PASS six terminals, next window, close and retain each distinct draft', flush=True)


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as directory:
        folder = Path(directory)
        disk, expected = prepare(folder)
        with guest(folder, 'ahci', disk, tablet=True) as q:
            q.key_delay = .33
            select_files(q, disk, expected)
            terminals(q)
            q.request('quit')
        assert inbox(disk) == expected
