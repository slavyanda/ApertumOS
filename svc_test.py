"""Check actual A1 suspension via the Native service manager in QEMU."""
from pathlib import Path
import tempfile
import time

from PIL import Image

from desktop_test import BLUE, click
from pause_test import prepare
from ssd_test import capture, desktop, guest, line


def check(q):
    desktop(q)
    q.key_delay = .33

    def panel(p, running):
        # No NIC on this VM. The first two status bars are net and http.
        muted = (69, 91, 115)
        return (p((280, 147)) == p((280, 211)) == muted and
                p((280, 275)) == (BLUE if running else muted) and
                p((280, 339)) == BLUE)

    def counters(p):
        return tuple(p((x + i, y + j)) for x, y in ((266, 257), (383, 477))
                     for i in range(99) for j in range(18))

    def sample():
        q.request('screendump', filename=q.frame)
        with Image.open(q.frame) as image:
            return counters(image.getpixel)

    line(q, 'svc stop apps')
    line(q, 'svc')
    q.wait('scheduler stopped via terminal', lambda p: panel(p, False))
    click(q, 792, 275)
    q.wait('scheduler started via panel', lambda p: panel(p, True))
    capture(q, 'services')
    q.keys('esc')

    line(q, 'pkg install spin')
    line(q, 'run spin')
    q.wait('A1 counter is visible', lambda p: len(set(counters(p))) > 3)
    current = sample()
    q.wait('A1 process advances', lambda p: counters(p) != current)
    q.keys('meta_l-r')
    line(q, 'services.msc')
    q.wait('service panel from Run', lambda p: panel(p, True))
    click(q, 792, 275)
    q.wait('scheduler stopped via panel', lambda p: panel(p, False))
    q.keys('esc')
    q.wait('back to A1 window', lambda p: not panel(p, False))
    frozen = sample()
    time.sleep(1)
    assert sample() == frozen, 'scheduler dispatched a stopped task'

    q.keys('meta_l-r')
    line(q, 'svc')
    q.wait('stop survives panel close', lambda p: panel(p, False))
    click(q, 920, 275)
    q.wait('restart from panel', lambda p: panel(p, True))
    q.keys('esc')
    q.wait('A1 resumed', lambda p: not panel(p, True) and counters(p) != frozen)
    print('PASS service CLI, Run, panel, A1 stop and resume', flush=True)
    q.request('quit')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as work:
        folder = Path(work)
        with guest(folder, 'ahci', prepare(folder), tablet=True) as q:
            check(q)
