"""Exercise Files through xHCI. Only the private copy of reference.raw is writable."""
import mmap
from pathlib import Path
import tempfile
import time

from desktop_test import BLUE, click
from export import latest
from mouse_test import boot_files
from ssd_test import capture, guest
from windows_test import endpoint, prepare


def contents(disk, with_generation=False):
    with disk.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as raw:
        generation, entries = latest(raw)
        files = {name: raw[start:start+n] for name, (start, n) in entries.items()}
        return (generation, files) if with_generation else files


def snapshot(q, disk, with_generation=False):
    # Check committed names and bytes independently from the displayed list.
    q.request('stop')
    try:
        return contents(disk, with_generation)
    finally:
        q.request('cont')


def check_maximized(q):
    # A maximized frame has no top desktop margin. Right-clicking the
    # very first row catches stale menu hit boxes shifted by one toolbar.
    q.keys('meta_l-up')
    q.wait('maximized Files', lambda p: p((620, 297)) == BLUE and p((620, 333)) != BLUE)
    click(q, 670, 297, 'right')
    q.wait('maximized context menu', lambda p: p((620, 297)) == BLUE and p((780, 308)) != BLUE)
    click(q, 745, 539)
    q.wait('properties', lambda p: p((356, 548)) == BLUE)
    q.keys('esc')
    q.wait('return to Files', lambda p: p((620, 297)) == BLUE)
    print('PASS maximized first-row context menu and file properties')


def check(q, disk, originals):
    q.key_delay = .45
    boot_files(q)
    q.keys('ctrl-shift-n')
    q.wait('new folder dialog', lambda p: p((568, 445)) == BLUE)
    q.keys(*'dest', 'ret')
    q.wait('folder created', lambda p: p((850, 311)) == BLUE)
    initial = snapshot(q, disk)
    assert 'dest/' in initial and originals.items() <= initial.items()
    root = [path for path in initial if '/' not in path.rstrip('/')]
    row = 311 + 36 * root.index('dest/')
    assert row <= 563

    click(q, 555, 355)
    q.wait('Downloads', lambda p: p((494, 358)) == BLUE and endpoint(p, 311))
    q.keys('ctrl-a')
    q.wait('all selected', lambda p: all(p((850, 311+36*i)) == BLUE for i in range(8)))
    click(q, 850, 311, 'right')
    q.wait('file context menu', lambda p: p((1006, 347)) != BLUE and p((820, 347)) == BLUE)
    capture(q, 'file-context')
    click(q, 917, 373)  # Copy all, including rows outside the viewport.
    q.wait('copy command', lambda p: p((1006, 347)) == BLUE)
    q.keys('alt-left')
    q.wait('back to root', lambda p: p((850, 311)) == BLUE and p((850, row)) != BLUE)
    click(q, 893, row)
    q.wait('single click only selects', lambda p: p((850, 311)) != BLUE and p((850, row)) == BLUE)
    time.sleep(.65)
    q.click()
    q.click()
    q.wait('double click opens empty folder',
           lambda p: p((850, 311)) != BLUE and p((850, row)) != BLUE)
    q.keys('ctrl-v')
    q.wait('pasted files', lambda p: endpoint(p, 311))
    pasted = {'dest/'+path.split('/')[1]: data for path, data in originals.items()}
    before = snapshot(q, disk, with_generation=True)
    assert before[1] == initial | pasted
    q.keys('ctrl-v')
    assert snapshot(q, disk, with_generation=True) == before, 'collision wrote to the volume'
    capture(q, 'file-collision')
    print('PASS folder creation, select all, context menu, click/double click, 16 copies, collision')

    q.keys('alt-up')
    q.wait('up to root', lambda p: p((494, 267)) == BLUE)
    q.keys('alt-left')
    q.wait('back to dest', lambda p: endpoint(p, 311))
    q.keys('alt-right')
    q.wait('history forward to root', lambda p: p((850, 311)) == BLUE and not endpoint(p, 311))
    q.keys('alt-left')
    q.wait('history back to dest', lambda p: endpoint(p, 311))
    q.keys('ctrl-a')
    q.wait('all copies selected', lambda p: all(p((850, 311+36*i)) == BLUE for i in range(8)))
    q.keys('ctrl-x')
    assert snapshot(q, disk) == initial | pasted, 'cut changed files before paste'
    q.keys('alt-up')
    q.wait('parent before move', lambda p: p((494, 267)) == BLUE)
    q.keys('ctrl-v')
    moved = {path.split('/')[1]: data for path, data in pasted.items()}
    q.wait('moved to parent', lambda p: endpoint(p, row+36))
    assert snapshot(q, disk) == initial | moved
    q.keys('f2')
    q.wait('rename dialog', lambda p: p((568, 445)) == BLUE)
    q.keys('x', 'ret')
    q.wait('renamed first file', lambda p: p((850, row+36)) == BLUE)
    moved['a.txtx'] = moved.pop('a.txt')
    assert snapshot(q, disk) == initial | moved
    q.keys('ctrl-c', 'alt-left')
    q.wait('dest empty after cut', lambda p: p((850, 311)) != BLUE and p((850, row+36)) != BLUE)
    q.keys('ctrl-v')
    q.wait('keyboard copy to dest', lambda p: p((850, 311)) == BLUE)
    final = initial | moved | {'dest/a.txtx': moved['a.txtx']}
    assert snapshot(q, disk) == final
    print('PASS history, cut, move, F2 rename, Ctrl+C/V and original bytes preserved')
    check_maximized(q)
    return final


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as work:
        folder = Path(work)
        disk, expected = prepare(folder)
        with guest(folder, 'ahci', disk, tablet=True) as q:
            final = check(q, disk, expected)
            q.request('quit')
        assert contents(disk) == final
