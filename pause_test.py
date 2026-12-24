"""Install the SDK busy loop in a private AFS3 image and pause it via F8."""
import json
import mmap
from pathlib import Path
import shutil
import tempfile
import time

from PIL import Image

from desktop_test import BLUE, click
from inbox import stage
from sdk import pack
from ssd_test import capture, desktop, guest, line


def prepare(folder):
    disk = folder / 'pause.raw'
    shutil.copyfile('reference.raw', disk)
    package = folder / 'spin.ospkg'
    package.write_bytes(pack(json.loads(Path('spin.json').read_text(encoding='utf-8-sig'))))
    with disk.open('r+b') as f, mmap.mmap(f.fileno(), 0) as raw:
        stage(raw, [package])
    return disk


def check(q):
    desktop(q)
    q.key_delay = .33
    line(q, 'pkg install spin')
    line(q, 'run spin')

    def pixels(p, x, y, width, height):
        return tuple(p((u, v)) for v in range(y, y+height) for u in range(x, x+width))

    # The Busy loop guest's number and its interpreter step counter.
    def counters(p):
        return pixels(p, 266, 257, 99, 18) + pixels(p, 383, 477, 99, 18)

    def settled(p):
        # Restoring a window animates its vertical position. Require the
        # title border at its final row before comparing fixed pixel grids.
        return p((300, 101)) == (255, 255, 255) and p((300, 102)) == (234, 241, 248)

    def manager(p):
        # Files, Terminal, Busy loop. Only the third row has a Pause button.
        return p((330, 314)) == BLUE and p((610, 595)) == BLUE

    def state(p):
        return pixels(p, 622, 306, 108, 18)

    def paused(p):
        return BLUE in pixels(p, 518, 477, 45, 18)

    def sample(read):
        q.request('screendump', filename=q.frame)
        with Image.open(q.frame) as image:
            return read(image.getpixel)

    q.wait('A1 counter is visible', lambda p: settled(p) and len(set(pixels(p, 266, 257, 99, 18))) > 3)
    current = sample(counters)
    q.wait('A1 counter is changing', lambda p: settled(p) and counters(p) != current)
    q.keys('f8')
    q.wait('A1 controls', manager)
    initial = sample(state)
    q.keys('spc')
    q.wait('pause selected A1', lambda p: manager(p) and state(p) != initial)
    capture(q, 'a1-paused')
    q.keys('esc')
    q.wait('paused program', lambda p: not manager(p) and settled(p) and paused(p))
    capture(q, 'a1-window')
    frozen = sample(counters)
    q.keys('a', 'b')
    time.sleep(.8)
    assert sample(counters) == frozen, 'paused process made progress'

    q.keys('f8')
    q.wait('reopen A1 controls', lambda p: manager(p) and state(p) != initial)
    click(q, 685, 597)
    q.wait('resume selected A1', lambda p: manager(p) and state(p) == initial)
    q.keys('esc')
    q.wait('busy loop resumes', lambda p:
           not manager(p) and settled(p) and not paused(p) and counters(p) != frozen)
    capture(q, 'a1-resumed')
    print('PASS SDK busy loop, keyboard pause, frozen counters, mouse resume', flush=True)
    q.request('quit')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as work:
        folder = Path(work)
        with guest(folder, 'ahci', prepare(folder), tablet=True) as q:
            check(q)
