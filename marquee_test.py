"""Live desktop selection via USB tablet and keyboard, with a scratch disk."""
from pathlib import Path
import tempfile
import time

from desktop_test import BLUE, LIGHT
from mouse_test import wait_pointer, wait_shell
from ssd_test import capture, guest


EDGE = (158, 219, 255)
MARK = (192, 234, 255)


def check(q):
    q.key_delay = .33
    wait_shell(q)

    def move(x, y):
        q.move(x, y, True)
        wait_pointer(q, x, y)

    def click(x, y):
        move(x, y)
        q.click()

    def hold(key, pressed):
        q.request('input-send-event', events=[
            {'type': 'key', 'data': {'down': pressed, 'key': {'type': 'qcode', 'data': key}}}])
        time.sleep(.2)

    def selected(p):
        return {i for i in range(6) if p((59, 97 + i*94)) == MARK}

    def expect(*ids):
        q.wait(f'selected shortcuts {ids}', lambda p: selected(p) == set(ids))

    def files(p):
        return p((850, 311)) == BLUE and p((496, 219)) == BLUE

    def begin(x, y):
        move(x, y)
        q.button('left', True)

    expect()
    begin(2, 6)
    move(268, 286)
    q.wait('marquee top, bottom and sides', lambda p: all(
        p(pos) == EDGE for pos in [(2, 178), (201, 6), (268, 52), (110, 286)]))
    capture(q, 'marquee')
    q.button('left', False)
    expect(0, 1, 2)
    q.wait('border removed', lambda p: p((2, 178)) != EDGE)
    capture(q, 'shortcuts')
    hold('ctrl', True)
    click(64, 144)
    expect(0, 2)
    begin(216, 198)
    move(2, 6)
    q.wait('reverse marquee', lambda p: p((216, 98)) == EDGE)
    q.button('left', False)
    hold('ctrl', False)
    expect(1, 2)
    print('PASS desktop rectangle, Ctrl+click and reverse Ctrl+drag', flush=True)

    hold('shift', True)
    begin(2, 288)
    move(168, 470)
    q.wait('additive marquee', lambda p: p((100, 470)) == EDGE)
    q.button('left', False)
    hold('shift', False)
    expect(1, 2, 3, 4)
    begin(180, 638)
    move(2, 6)
    q.wait('extend to all icons', lambda p: p((180, 130)) == EDGE)
    move(2, 772)
    q.wait('clipped at taskbar', lambda p: p((100, 743)) == EDGE and p((100, 744)) == LIGHT)
    q.keys('esc')
    expect(1, 2, 3, 4)
    q.button('left', False)
    expect(1, 2, 3, 4)
    q.keys('ctrl-a')
    expect(*range(6))
    q.keys('ret', 'delete')
    expect(*range(6))
    q.keys('esc')
    expect()
    q.keys('down', 'shift-down', 'shift-down')
    expect(0, 1, 2)
    click(321, 613)
    expect()
    print('PASS Shift+drag, taskbar clipping, Esc rollback, Ctrl+A, group safety, Shift+arrows and background', flush=True)

    move(64, 44)
    for pressed in (True, False, True, False):
        q.request('input-send-event', events=[
            {'type': 'btn', 'data': {'button': 'left', 'down': pressed}}])
        time.sleep(.11)
    q.wait('double-click This PC', files)
    expect()
    begin(2, 6)
    move(999, 311)
    q.wait('marquee behind Files', lambda p: p((321, 311)) == EDGE and files(p))
    capture(q, 'marquee-window')
    q.button('left', False)
    expect(0, 1, 2, 3)
    q.keys('ctrl-a', 'down', 'delete')
    expect(1)
    q.wait('Files receives no selection keys', files)
    click(811, 320)
    expect()
    q.keys('down')
    q.wait('Files keyboard focus restored', lambda p: p((850, 347)) == BLUE)
    click(64, 42)
    expect(0)
    q.keys('ctrl-meta_l-right')
    q.wait('fresh desktop', lambda p: not files(p) and not selected(p) and p((655, 791)) != BLUE)
    click(64, 42)
    expect(0)
    q.keys('ret')
    q.wait('Enter opens Files on another desktop', lambda p: p((655, 791)) == BLUE)
    expect()
    print('PASS double-click, foreground layering, keyboard focus, desktop switch and Enter', flush=True)
    q.request('quit')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as name:
        tmp = Path(name)
        disk = tmp / 'unused.raw'
        with disk.open('xb') as f:
            f.truncate(128 << 20)
        with guest(tmp, 'ahci', disk, live=True, tablet=True) as q:
            check(q)
