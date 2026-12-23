"""Verify tab membership, Explorer selection and editor actions via QMP."""
import mmap
from pathlib import Path
import tempfile
import time

from desktop_test import BLUE, click
from export import latest
from ssd_test import capture, guest
from windows_test import drag, endpoint, inbox, prepare


def contents(disk, name):
    with disk.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as raw:
        start, size = latest(raw)[1][name]
        return raw[start:start+size]


def check(q, disk):
    def selected(p):
        return p((494, 358)) == BLUE and endpoint(p, 563) and all(
            p((850, 311+36*i)) == BLUE for i in range(8))

    def caret(col, second=False):
        x, y = (524, 362) if second else (480, 320)
        q.wait('editor caret at column '+str(col), lambda p:
               p((x+9*col, y)) == BLUE and p((x+9*col, y+17)) == BLUE)

    q.key_delay = .33
    q.wait('boot to Files', lambda p: p((850, 310)) == BLUE, 45)
    time.sleep(.8)
    q.wait('initially no second tab', lambda p: p((672, 219)) != BLUE)
    click(q, 555, 355)
    q.wait('open inbox', lambda p: p((494, 358)) == BLUE and endpoint(p, 311))
    drag(q, False)
    # AFS3 reference disks commit the initial generation on first boot.
    q.request('stop')
    try:
        welcome = contents(disk, 'welcome.txt')
    finally:
        q.request('cont')
    q.keys('ret')  # z.txt from the end of the range
    caret(5)
    capture(q, 'open-file')
    click(q, 795, 258)  # New file in a writable folder
    caret(0)
    q.keys('a', 'b', 'left')
    caret(1)
    q.keys('f5')
    q.wait('Settings appears as third tab', lambda p: p((861, 219)) == BLUE)
    click(q, 521, 198)
    q.wait('reveal original Files selection', selected)
    capture(q, 'tab-selection')
    q.keys('ctrl-tab')
    caret(1)
    q.keys('x', 'ctrl-tab')
    q.wait('forward to Settings', lambda p: p((861, 219)) == BLUE)
    q.keys('ctrl-shift-tab')
    caret(2)
    click(q, 542, 258)  # Save
    capture(q, 'toolbar')
    print('PASS open z.txt, preserve selection across tabs and restore editor cursor', flush=True)

    click(q, 952, 258)  # New window
    caret(0, True)
    q.keys(*'other', 'ctrl-s')
    caret(5, True)
    capture(q, 'two-editors')
    click(q, 1115, 240)  # Close second editor
    caret(2)
    q.keys('i', 'ctrl-s')
    caret(3)
    click(q, 650, 258)  # Open
    q.wait('picker', lambda p: p((970, 334)) == BLUE)
    capture(q, 'picker')
    click(q, 651, 335)  # welcome.txt
    q.wait('welcome opened', lambda p: p((970, 334)) != BLUE and p((590, 258)) == BLUE)
    q.keys('ctrl-o')
    q.wait('reopen picker', lambda p: p((970, 334)) == BLUE)
    q.keys('esc', 'ctrl-n')
    caret(0)
    q.keys(*'third', 'ctrl-shift-n')
    caret(0, True)
    q.keys(*'fourth', 'ctrl-s', 'ctrl-w')
    caret(5)
    q.keys('ctrl-w')
    q.wait('close tab returns to Settings', lambda p: p((666, 219)) == BLUE)
    click(q, 527, 198)
    q.wait('selection after editor close', selected)
    print('PASS four toolbar actions, picker, shortcuts and independent editor drafts', flush=True)

    # Drag the shared title bar. The currently hidden tab must follow.
    q.move(1040, 198, True)
    q.button('left', True)
    q.move(940, 148, True)
    q.button('left', False)
    q.wait('moved selected Files rows', lambda p: endpoint(p, 513))
    click(q, 585, 148)
    q.wait('Settings in moved frame', lambda p: p((566, 169)) == BLUE)
    capture(q, 'moved-tab')
    click(q, 686, 148)  # Close the Settings tab
    q.wait('Files in moved frame', lambda p: endpoint(p, 513) and p((566, 169)) != BLUE)
    capture(q, 'after-close')

    # Ctrl+Delete belongs to text editing. Pressing it over a range must
    # never turn the following Enter into a destructive confirmation.
    q.keys('ctrl-delete', 'ret')
    def original(p):
        return p((425, 270)) == BLUE and p((570, 169)) == BLUE
    q.wait('z.txt still opens in the moved frame', original)
    click(q, 286, 761, 'right')
    click(q, 260, 605)  # second Files frame
    q.wait('new Files frame at root', lambda p: p((850, 303)) == BLUE)
    q.keys('ret')
    q.wait('welcome opens in the second frame', lambda p:
           p((620, 211)) == BLUE and p((534, 249)) == BLUE and p((570, 169)) != BLUE)
    capture(q, 'two-frames')
    q.keys('ctrl-w')
    q.wait('second Files frame with one tab', lambda p: p((850, 303)) == BLUE)
    q.keys('ctrl-w')
    q.wait('first editor retained z.txt', original)
    q.keys('ctrl-tab')
    q.wait('first frame retained selected rows', lambda p: endpoint(p, 513))
    print('PASS two independent tab groups and Ctrl+Delete protection in Files', flush=True)
    q.request('quit')
    return welcome


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as work:
        folder = Path(work)
        disk, expected = prepare(folder)
        with guest(folder, 'ahci', disk, tablet=True) as q:
            welcome = check(q, disk)
        assert contents(disk, 'welcome.txt') == welcome
        assert inbox(disk) == expected
        for n, value in enumerate((b'axib', b'other', b'third', b'fourth'), 1):
            assert contents(disk, f'note-{n}.txt') == value
        print('PASS move and close tabs, 16 input files and welcome intact, four exact notes')
