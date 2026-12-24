"""Check actual scrollbar gestures on a private FAT-independent AFS3 disk."""
import mmap
from pathlib import Path
import shutil
import tempfile

from PIL import Image

from account_test import output
from desktop_test import BLUE, click
from export import latest
from inbox import stage
from mouse_test import wait_shell
from ssd_test import capture, guest, line

THUMB = (69, 91, 115)


def expect_thumb(q, x, y, label):
    q.wait(label, lambda p: p((x, y)) in (THUMB, BLUE) and
           p((x - 2, y + 3)) in (THUMB, BLUE), 18)


def drag(q, x, y, dest_x, dest_y, target_y):
    q.move(x, y, True)
    q.button('left', True)
    try:
        q.wait('thumb captured', lambda p: p((x-2, y)) == BLUE, 12)
        q.move(dest_x, dest_y, True)
        expect_thumb(q, x, target_y, 'thumb follows drag outside track')
    finally:
        q.button('left', False)
    q.move(275, 675, True)
    q.wait('thumb released', lambda p: p((x, target_y)) == THUMB, 15)


def frame(q, rect):
    q.request('screendump', filename=q.frame)
    with Image.open(q.frame) as img:
        return img.crop(rect).tobytes()


def check(q):
    wait_shell(q)
    q.key_delay = .27
    q.keys('meta_l-r', *'browser', 'ret')
    # Browser on its own frame. Home is rendered offline.
    x = 944
    expect_thumb(q, x, 295, 'local browser home')
    q.wait('opening animation finished', lambda p: p((x, 287)) == THUMB)
    before = frame(q, (347, 290, 920, 509))
    capture(q, 'web-home')
    click(q, x, 500)
    expect_thumb(q, x, 400, 'page down via track')
    q.keys('home')
    expect_thumb(q, x, 295, 'browser Home')
    drag(q, x, 313, 1200, 675, 522)
    assert frame(q, (347, 290, 920, 509)) != before
    capture(q, 'web-end')
    q.keys('home')
    expect_thumb(q, x, 295, 'return to first line')
    assert frame(q, (347, 290, 920, 509)) == before
    q.keys('end')
    expect_thumb(q, x, 522, 'browser End')
    click(q, 685, 385, 'wheel-up')
    q.wait('wheel moves from bottom', lambda p: p((x, 530)) != THUMB)
    q.keys('alt-f4')
    print('PASS browser page, drag outside, Home, End, wheel and text pixels')

    q.keys('meta_l-s', *'row')
    expect_thumb(q, 965, 284, 'two pages of search results')
    drag(q, 965, 320, 1124, 710, 626)
    capture(q, 'search-page-2')
    q.keys('esc')
    print('PASS Start search page drag across menu boundary')

    q.keys('f2')
    q.wait('Files', lambda p: p((850, 311)) == BLUE)
    click(q, 555, 355)
    x = 1235
    expect_thumb(q, x, 305, '16 files')
    q.keys('ctrl-a')
    q.wait('range before scrolling', lambda p: all(p((850, 311+36*r)) == BLUE for r in range(8)))
    drag(q, x, 324, 1220, 712, 566)
    q.wait('last page still selected', lambda p: all(p((850, 311+36*r)) == BLUE for r in range(8)))
    capture(q, 'file-scroll')
    drag(q, x, 525, 1040, 106, 305)
    click(q, 858, 360, 'wheel-down')
    q.wait('wheel preserves selection', lambda p: p((x, 301)) != THUMB and
           all(p((850, 311+36*r)) == BLUE for r in range(8)))
    q.keys('end')
    q.wait('only last selected', lambda p: p((850, 563)) == BLUE and p((850, 311)) != BLUE)
    q.keys('ctrl-home')
    q.wait('first only', lambda p: p((850, 563)) != BLUE and p((850, 311)) == BLUE)
    print('PASS independent scrolling of 16 selected entries, wheel, End, Ctrl+Home')

    q.keys('ret')
    expect_thumb(q, x, 541, 'editor at end of long document')
    drag(q, x, 527, 1060, 90, 329)
    capture(q, 'editor-start')
    # Scrolling must not relocate the insertion point. Append one byte and
    # compare the entire saved file after a clean guest shutdown.
    q.keys('x')
    expect_thumb(q, x, 541, 'editor follows cursor when typing')
    q.keys('ctrl-o')
    expect_thumb(q, x, 332, 'picker start')
    drag(q, x, 368, 1200, 649, 526)
    capture(q, 'picker-end')
    q.keys('esc')
    expect_thumb(q, x, 541, 'picker preserves editor')
    q.keys('ctrl-home')
    expect_thumb(q, x, 329, 'editor Home')
    click(q, 750, 430, 'wheel-down')
    q.wait('manual text scroll', lambda p: p((x, 322)) != THUMB)
    q.keys('ctrl-end')
    expect_thumb(q, x, 541, 'editor End')
    print('PASS long note, input after scroll, picker, wheel and keyboard')

    # Leave the pointer outside the comparison area in both samples.
    q.move(275, 675, True)
    q.keys('f4')
    line(q, 'help')
    line(q, 'help')
    expect_thumb(q, x, 489, 'terminal scrollback')
    # Help expands as commands are added and long rows wrap. Capture
    # the actual last page and compare all ten lines after navigating.
    region=(480,241,1150,501)
    output(q,'usb ls | usb get NAME.TXT | usb put NAME.TXT')
    capture(q, 'terminal-latest')
    latest=frame(q,region)
    drag(q, x, 474, 1030, 90, 250)
    capture(q, 'terminal-start')
    assert frame(q,region)!=latest
    q.keys('pgdn')
    q.wait('first Page Down moves the thumb',lambda p:p((x,250))!=THUMB)
    # 80 saved rows, 10 visible, 9 rows of progress per key.
    for _ in range(7):
        if frame(q,region)==latest:
            break
        q.keys('pgdn')
    expect_thumb(q, x, 489, 'terminal latest')
    output(q,'usb ls | usb get NAME.TXT | usb put NAME.TXT')
    capture(q, 'terminal-end')
    assert frame(q,region)==latest
    line(q, 'shutdown')
    q.keys('ret')
    print('PASS terminal history drag and Page Down')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as name:
        folder = Path(name)
        disk = folder / 'scroll.raw'
        shutil.copyfile('reference.raw', disk)
        files = [folder / f'row-{i:02}.txt' for i in range(16)]
        text = ''.join(f'Строка {i:02} - Apertum\n' for i in range(1, 41)).encode()
        for i, path in enumerate(files):
            path.write_bytes(text if not i else path.name.encode())
        with disk.open('r+b') as f, mmap.mmap(f.fileno(), 0) as raw:
            stage(raw, files)
        with guest(folder, 'ahci', disk, tablet=True) as q:
            check(q)
        with disk.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as raw:
            entries = latest(raw)[1]
            for i, path in enumerate(files):
                start, size = entries['inbox/'+path.name]
                assert raw[start:start+size] == path.read_bytes() + (b'' if i else b'x')
        print('PASS exact bytes of all 16 files after shutdown')
