"""QMP test of the Native desktop through a USB tablet and keyboard."""
from pathlib import Path
import tempfile
import time

from ssd_test import capture, desktop, guest, line, verify_word

BLUE = (18, 101, 197)
LIGHT = (228, 237, 247)
PAPER = (244, 248, 252)


def click(q, x, y, button='left'):
    q.move(x, y, True)
    q.click(button)


def select(q, first, last):
    q.move(785, 311+first*36, True)
    q.button('left', True)
    q.wait('selection starts at pressed row', lambda p: p((875,311+first*36)) == BLUE)
    q.move(1000, 311+last*36, True)
    q.button('left', False)
    q.wait('range retained after release', lambda p: all(
        p((875, 311+row*36)) == BLUE for row in range(min(first,last),max(first,last)+1)))


def check(q):
    desktop(q)
    # Allow software rendering of overlapping translucent windows between
    # keystrokes on hosts using TCG.
    q.key_delay = .31
    q.keys('f5')
    time.sleep(.6)
    capture(q, 'settings')
    click(q, 555, 458)
    click(q, 963, 410)
    q.wait('manual pine', lambda p: p((935, 402)) == (255,209,138))
    click(q, 967, 465)
    q.wait('clock theme', lambda p: p((935, 402)) != (255,209,138))
    click(q, 967, 465)
    q.wait('pine restored', lambda p: p((935, 402)) == (255,209,138))
    click(q, 705, 410)
    q.wait('light restored', lambda p: p((655,402)) == BLUE)
    print('PASS clock theme restores the previous manual selection', flush=True)
    # Files shortcut in the title strip of Settings.
    click(q, 747, 283)
    q.wait('switch to Files', lambda p: p((850,310)) == BLUE)
    select(q, 0, 2)
    capture(q, 'selection')
    q.keys('delete')
    q.wait('protected files not removed', lambda p: p((850,310)) == BLUE)
    q.keys('f12')
    time.sleep(.3)
    q.wait('F12 disabled', lambda p: p((120,270)) != LIGHT)
    q.keys('home')
    q.wait('Home opens launcher', lambda p: p((120,270)) == LIGHT)
    q.keys('f7', *'wel')
    capture(q, 'search')
    q.keys('ret')
    time.sleep(.6)
    q.wait('file search opens editor', lambda p: p((400,238)) == (170,184,255))
    q.keys('home', *'term', 'ret')
    time.sleep(.6)
    q.wait('app search opens terminal', lambda p: p((430,250)) == (128,218,251))
    print('PASS title switch, file selection and unified Home search', flush=True)
    q.keys(*'wrong write proof passed', 'ctrl-a', 'ctrl-delete', 'ret')
    line(q,'cat proof')
    verify_word(q)
    q.keys(*'a b c d e f g h', 'ctrl-a')
    def cleared(p):
        return all(p((x,y)) == PAPER for x in range(468,575) for y in range(573,589))
    q.wait('words visible before repeat', lambda p: not cleared(p))
    # TCG may render far fewer frames per second on loaded hosts. Hold
    # until the guest redraws the cleared line. test_desktop.c checks the
    # exact repeat deadlines independently of host rendering throughput.
    def chord(down):
        keys = ('ctrl','delete') if down else ('delete','ctrl')
        q.request('input-send-event', events=[
            {'type':'key','data':{'down':down,'key':{'type':'qcode','data':key}}}
            for key in keys])
    chord(True)
    try:
        q.wait('holding Ctrl+Delete removes remaining words', cleared)
    finally:
        chord(False)
    time.sleep(.4)
    line(q,'write second passed')
    print('PASS Ctrl+Delete one word, repeat and release', flush=True)
    q.keys('f2')
    q.wait('Files in foreground', lambda p: p((850,310)) == BLUE)
    select(q,5,4)
    q.keys('delete','ret','b')
    select(q,0,1)
    q.keys('ret','b','f4')
    line(q,'cat second')
    verify_word(q)
    line(q,'cat proof')
    verify_word(q)
    print('PASS reverse drag, group recycle and restore', flush=True)
    q.keys(*'draft')
    click(q,365,762,'right')
    capture(q, 'dock')
    click(q,350,645)
    time.sleep(.5)
    capture(q, 'two-terminals')
    q.wait('independent terminal', lambda p: p((474,292)) == (128,218,251))
    click(q,365,762,'right')
    click(q,350,687)
    q.wait('close second terminal, preserve draft', lambda p:
           p((474,292)) != (128,218,251) and p((430,250)) == (128,218,251)
           and len({p((x,y)) for x in range(466,509) for y in range(572,590)})>2)
    click(q,286,761,'right')
    click(q,259,645)
    q.wait('new file from Files dock icon', lambda p: p((400,238)) == (170,184,255))
    # Type “привет passed”, delete the leading Russian word, then read the file.
    q.keys('f7', *'ghbdtn ', 'f7', *'passed', 'ctrl-home', 'ctrl-delete', 'f4','ctrl-c')
    q.keys(*'cat note','minus','1','dot',*'txt','ret')
    verify_word(q)
    print('PASS dock new window, close, new file and UTF-8 word deletion', flush=True)
    q.request('quit')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as directory:
        tmp=Path(directory)
        disk=tmp/'unused.raw'
        with disk.open('xb') as f:
            f.truncate(128<<20)
        with guest(tmp, 'ahci', disk, live=True, tablet=True) as q:
            check(q)
