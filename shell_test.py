"""Drive the Native 11 shell through xHCI. Use the Live ISO and an empty scratch disk."""
from pathlib import Path
import tempfile
import time

from PIL import Image

from desktop_test import BLUE, LIGHT, click
from mouse_test import wait_shell
from ssd_test import capture, guest


def check(q):
    q.key_delay = .36
    wait_shell(q)

    def title(x, y):
        return lambda p: p((x+44, y+43)) == p((x+120, y+44)) == BLUE

    def files(p):
        return title(452, 176)(p) and p((850, 311)) == BLUE

    def start(p):
        return p((640, 207)) == BLUE

    def overview(p):
        return p((280, 525)) == BLUE

    def desktop(p):
        return not any(p((x, 791)) == BLUE for x in range(655, 902, 48))

    def region(rect):
        with Image.open(q.frame) as frame:
            return frame.crop(rect).tobytes()

    def compare(rect, expected, same):
        def match(pixel):
            left, top, right, bottom = rect
            data = bytes(c for y in range(top, bottom) for x in range(left, right) for c in pixel((x, y)))
            return (data == expected) == same
        return match

    q.wait('clean desktop', lambda p: desktop(p) and not files(p) and not start(p))
    capture(q, 'desktop')
    click(q, 385, 772)
    q.wait('Start button', start)
    capture(q, 'start')
    click(q, 855, 245)
    q.wait('All apps', lambda p: start(p) and p((330, 291)) == BLUE)
    capture(q, 'apps')
    click(q, 855, 245)
    q.wait('back to pinned', lambda p: start(p) and p((330, 291)) != BLUE)
    click(q, 484, 311)
    q.wait('pinned Files', files)
    capture(q, 'files')
    print('PASS empty desktop, Start, All apps, pinned Files')
    q.move(800, 200, True)
    q.button('left', True)
    q.move(1, 268, True)
    q.wait('edge preview', lambda p: not files(p) and p((18, 660)) != p((1, 660)))
    q.button('left', False)
    q.wait('snap to left edge', title(0, 0))
    capture(q, 'left')
    q.keys('meta_l-right')
    q.wait('snap right', title(640, 0))
    q.keys('meta_l-up')
    q.wait('maximize', lambda p: title(0, 0)(p) and p((980, 100)) == (255, 255, 255))
    q.keys('meta_l-down')
    q.wait('restore snap', title(640, 0))
    q.keys('meta_l-down')
    q.wait('restore floating geometry', files)
    click(q, 1273, 770)
    q.wait('show desktop', lambda p: desktop(p) and not files(p))
    click(q, 1273, 770)
    q.wait('restore Files', files)
    print('PASS pointer snap, Win+arrows, previous geometry, desktop corner')
    q.keys('meta_l-r')
    q.wait('Run', lambda p: p((80, 628)) == BLUE)
    q.keys(*'calc')
    q.wait('Run caret after calc', lambda p: p((92, 602)) == BLUE)
    capture(q, 'run')
    q.keys('ret')
    calc = title(626, 176)
    q.wait('calculator in second tab', calc)
    q.keys('meta_l-e')
    q.wait('separate Files', lambda p: p((655, 791)) == BLUE and not calc(p))
    q.keys('meta_l-tab')
    q.wait('overview on first desktop', overview)
    capture(q, 'view')
    click(q, 890, 534)
    q.wait('third desktop', lambda p: desktop(p) and not overview(p))
    q.keys('ctrl-meta_l-right')
    q.wait('back on first desktop', lambda p: p((655, 791)) == BLUE)
    q.keys('alt-tab')
    q.wait('Alt+Tab to calculator', calc)
    q.keys('meta_l-left')
    q.wait('calculator on left', title(174, 0))
    q.keys('alt-tab')
    q.wait('Alt+Tab to Files', lambda p: p((655, 791)) == BLUE)
    q.keys('meta_l-right')
    q.wait('side by side', lambda p: title(640, 0)(p) and p((220, 43)) != BLUE)
    capture(q, 'snap')
    print('PASS Run alias, Win+E, task view, desktop routing, Alt+Tab, two frames')
    q.keys('meta_l-d')
    q.wait('clear workspace', desktop)
    lang = (1025, 757, 1072, 784)
    english = region(lang)
    q.keys('meta_l-spc')
    q.wait('layout toggled', compare(lang, english, False))
    click(q, 1045, 764)
    q.move(500, 699, True)
    time.sleep(.4)
    q.wait('language button', compare(lang, english, True))
    q.keys('meta_l-a')
    q.wait('quick settings', lambda p: p((935, 625)) == BLUE)
    capture(q, 'quick')
    click(q, 1170, 568)
    q.wait('dark theme', lambda p: p((100, 744)) != LIGHT)
    capture(q, 'dark')
    for _ in range(2):
        before = region((100, 744, 105, 745))
        click(q, 1170, 568)
        q.wait('next theme', lambda p: bytes(p((100, 744))) != before[:3])
    q.wait('back to light', lambda p: p((100, 744)) == LIGHT)
    q.keys('meta_l-n')
    q.wait('notifications', lambda p: p((1228, 163)) == LIGHT)
    capture(q, 'calendar')
    header = (890, 412, 1030, 444)
    month = region(header)
    click(q, 1222, 421)
    q.wait('next month', compare(header, month, False))
    click(q, 1077, 421)
    q.wait('today', compare(header, month, True))
    click(q, 1196, 772)
    q.wait('close clock panel', lambda p: p((1228, 163)) != LIGHT)
    click(q, 64, 42)
    q.keys('ret')
    q.wait('shortcut opens Files', lambda p: p((655, 791)) == BLUE)
    print('PASS tray, layout, quick settings, themes, calendar and shortcut')
    q.request('quit')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as name:
        tmp = Path(name)
        disk = tmp / 'unused.raw'
        with disk.open('xb') as f:
            f.truncate(128 << 20)
        with guest(tmp, 'ahci', disk, live=True, tablet=True) as q:
            check(q)
