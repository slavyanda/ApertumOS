"""Check isolated decimal state, multiple instances and termination via QMP."""
from pathlib import Path
import shutil
import tempfile

from account_test import output
from desktop_test import click
from ssd_test import capture, desktop, guest, line


def test(q):
    desktop(q)
    q.key_delay=.24
    line(q,'calc')
    q.keys('1','2','slash','5','ret')
    output(q,'2.4',left=953,bottom=302)
    click(q,847,772,'right')
    click(q,836,661)
    q.keys('2','slash','3','ret')
    output(q,'0.666667',left=452+44+28+393,bottom=176+42+66+60)
    capture(q,'calc')
    q.keys('ctrl-w')
    output(q,'2.4',left=953,bottom=302)
    q.keys('ctrl-w','f4')
    line(q,'runtime')
    output(q,'Calculators      0',1)
    output(q,'Faults      0')
    print('PASS two calculator contexts, decimal rounding, promotion and cleanup')
    q.request('quit')


if __name__=='__main__':
    with tempfile.TemporaryDirectory() as work:
        folder=Path(work)
        disk=folder/'calc.raw'
        shutil.copyfile('reference.raw',disk)
        with guest(folder,'ahci',disk,tablet=True) as q:
            test(q)
