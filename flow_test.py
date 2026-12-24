"""Private APF1 snapshots, pipeline boundaries, session handoff and durable outputs."""
import argparse
import mmap
from pathlib import Path
import shutil
import tempfile

from account_test import ADMIN, USER, enroll, login, logout, output
from export import latest
from inbox import stage
from search_test import row
from ssd_test import capture, desktop, guest, line
from switch_test import expect, resume, suspend


def check(folder,source):
    disk=folder/'pipeline.raw'
    shutil.copyfile(source,disk)
    small=folder/'input.txt'
    small.write_text('red\nRED\nblue\nЁж\nёж\nBlue\nred\n')
    large=folder/'big.txt'
    large.write_bytes(b'b\na\n'*32000)
    with disk.open('r+b') as f,mmap.mmap(f.fileno(),0) as raw:
        stage(raw,[small,large])
    with guest(folder,'ahci',disk,tablet=True,cores=4) as q:
        desktop(q)
        q.key_delay=.2
        enroll(q,'users init alice',ADMIN,False)
        enroll(q,'users add bob',USER,False)
        expect(q,'flow inbox/input.txt | lower | sort | uniq -c > counts','Job 1  saved')
        expect(q,'flow counts | grep red | upper','Job 2  ready')
        expect(q,'job 2 show','3 RED')
        expect(q,'job 2 save counts','Job 2  not saved')
        expect(q,'job 2 save red','Job 2  saved')
        expect(q,'flow counts > red','Choose a new file')
        expect(q,'cat counts | bad','Invalid pipeline')
        expect(q,'echo "literal|only" | upper | wc -m > length','Job 3  saved')
        capture(q,'pipeline')
        print('PASS literal quoting, grep, sort, unique counts, Cyrillic and no overwrite')
        line(q,'flow inbox/big.txt | sort | reverse | sort -r')
        suspend(q)
        q.keys('tab')
        login(q,USER,'bob')
        expect(q,'jobs','No jobs')
        expect(q,'job 4 cancel','No such job')
        expect(q,'flow inbox/big.txt','Select a visible text file')
        expect(q,'echo abc | upper > counts','Job 5  saved')
        expect(q,'echo notsaved','Job 6  ready')
        logout(q)
        resume(q,ADMIN)
        expect(q,'jobs','Job 4  ready')
        line(q,'job 4 open')
        row(q,'b',0,1)
        q.keys('end')
        row(q,'a',0,8)
        capture(q,'pipeline-result')
        q.keys('ctrl-w','f4')
        expect(q,'job 4 save sorted','Job 4  saved')
        expect(q,'flow sorted | uniq -c | head 1 | nl | wc -w','Job 7  ready')
        expect(q,'job 7 show','3')
        expect(q,'flow sorted | nl > huge','Job 8  result too large')
        expect(q,'echo overflow','Job limit')
        expect(q,'job 8 cancel','Job 8  removed')
        expect(q,'job 7 drop','Job 7  removed')
        expect(q,'jobs','No jobs')
        line(q,'svc stop apps')
        expect(q,'flow sorted | wc','Application service unavailable')
        line(q,'svc start apps')
        expect(q,'mem','Memory check passed')
        logout(q)
        q.keys('tab')
        login(q,USER,'bob')
        expect(q,'jobs','No jobs')
        expect(q,'cat counts','ABC')
        q.request('quit')
        print('PASS large private snapshots, scrolling, session isolation, bounds and service control')
    with disk.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as raw:
        _,files=latest(raw)
        for name,value in [('alice/counts','2 blue\n3 red\n2 ёж\n'.encode()),
                           ('alice/red',b'3 RED\n'),('alice/length',b'13\n'),
                           ('alice/sorted',b'b\n'*32000+b'a\n'*32000),('bob/counts',b'ABC\n')]:
            pos,n=files[name]
            assert raw[pos:pos+n]==value,name
        assert 'alice/huge' not in files and 'bob/sorted' not in files
    print('PASS byte-exact persisted output, no partial result and no cross-owner output')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--disk',type=Path,default=Path('reference.raw'))
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        check(Path(work),args.disk)
