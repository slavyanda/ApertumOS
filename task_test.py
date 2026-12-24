"""Page through 17 active windows and close a hidden instance from Live."""
from pathlib import Path
import tempfile

from desktop_test import BLUE, click
from ssd_test import capture, desktop, guest, line
from scroll_test import drag as drag_thumb, expect_thumb
from windows_test import current, dock


def task_page(q, row, previous, following):
    # At 1280x800 there are 14 task rows. Check both paging buttons as
    # well as the selection so a stale frame cannot satisfy a page turn.
    def shown(p):
        return (p((330, 270 + 22*row)) == BLUE and
                (p((852, 205)) != (255, 255, 255)) == previous and
                (p((912, 205)) != (255, 255, 255)) == following)
    q.wait('task manager row ' + str(row), shown)


def check(q):
    desktop(q)
    q.key_delay = .33
    for number in range(1, 17):
        if number > 1:
            dock(q, 645)
        current(q, lambda d: d == ())
        if number == 14:
            q.keys('k')
            saved = current(q, bool)
        if number < 16:
            # The first terminal shares a frame with Files. Other terminals
            # are standalone windows, so minimize those to reveal Files.
            q.keys('f2' if number == 1 else 'esc')
            q.wait('Files in front', lambda p: p((850, 310)) == BLUE)
    q.keys('meta_l-tab')
    expect_thumb(q, 1039, 267, '16 frames')
    drag_thumb(q, 1039, 276, 1160, 620, 455)
    capture(q, 'view-page-2')
    q.keys('esc', 'f8')
    task_page(q, 1, False, True)
    drag_thumb(q, 970, 319, 1024, 589, 555)
    task_page(q, 1, True, False)
    drag_thumb(q, 970, 442, 907, 129, 271)
    task_page(q, 1, False, True)
    print('PASS scrollbar on Win+Tab and task list')
    capture(q, 'tasks-first')
    # Files and 16 terminals. Rank 1 + 14 = 15, with ranks 3..16 visible.
    q.keys('pgdn')
    task_page(q, 12, True, False)
    capture(q, 'tasks-last')
    click(q, 870, 205)
    task_page(q, 1, False, True)
    click(q, 510, 403, 'wheel-down')
    task_page(q, 1, True, True)
    click(q, 510, 403, 'wheel-up')
    task_page(q, 1, False, True)
    click(q, 930, 205)
    task_page(q, 12, True, False)
    print('PASS 17 windows, PgDn, previous/next buttons and wheel', flush=True)

    # The dock prefers the local sibling (#1), so its tab now occupies
    # the last row. The penultimate row is minimized terminal #15.
    q.keys('end')
    task_page(q, 13, True, False)
    click(q, 890, 534)
    q.wait('close confirmation', lambda p: p((434, 451)) == BLUE)
    capture(q, 'tasks-confirm')
    q.keys('esc')
    task_page(q, 12, True, False)
    q.keys('delete')
    q.wait('close confirmation again', lambda p: p((434, 451)) == BLUE)
    q.keys('ret')
    task_page(q, 1, False, True)
    q.keys('pgdn')
    # With one fewer entry rank 15 is now the last visible row.
    task_page(q, 13, True, False)
    capture(q, 'tasks-after-close')
    q.keys('f8')
    current(q, lambda d: d == ())
    line(q, 'exit')
    q.wait('Files after exit', lambda p: p((850, 310)) == BLUE)
    # Show and F4 both prefer the local tab. Alt+Tab must still find
    # the newest surviving independent terminal and its original draft.
    dock(q, 565)
    q.wait('local tab from dock', lambda p: p((672, 219)) == BLUE)
    q.keys('alt-tab')
    current(q, lambda d: d == saved)
    capture(q, 'promoted-draft')
    q.keys('f2', 'f4')
    current(q, lambda d: d == ())
    q.wait('local Terminal tab', lambda p: p((672, 219)) == BLUE)
    capture(q, 'local-terminal')
    print('PASS cancel/confirm close of #15, exit #16, preserved draft in #14', flush=True)
    q.request('quit')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as work:
        folder = Path(work)
        disk = folder / 'unused.raw'
        with disk.open('xb') as f:
            f.truncate(128 << 20)
        with guest(folder, 'ahci', disk, live=True, tablet=True) as q:
            check(q)
