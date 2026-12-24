"""USB keyboard, tablet and portable FAT32 storage without PS/2 fallback."""
import argparse
from pathlib import Path
import shutil
import tempfile
import time

from account_test import output
from mouse_test import wait_pointer
from ssd_test import capture, desktop, fat_check, guest, line, long_line, make_image


def topology(q,kind,pointers):
    line(q,'input')
    output(q,'USB hubs: '+str(dict(split=0,hub=1,nested=2)[kind]),6)
    output(q,'USB hosts: '+('2' if kind=='split' else '1'),5)
    output(q,'USB keyboards: 1',3)
    output(q,'USB pointers: '+str(pointers),2)
    output(q,'Controller / transfer errors: 0')


def test(folder,kind):
    disk=folder/('topology-'+kind+'.raw')
    flash=folder/'portable.raw'
    shutil.copyfile('reference.raw',disk)
    assert disk.stat().st_size==256<<20, "reference.raw copy incomplete"
    data=b'passed'
    media=make_image({'HELLO.TXT':data})
    media[450]=12
    flash.write_bytes(media)
    prefix={'split':'','hub':'1.','nested':'1.4.'}[kind]
    bus='more.0' if kind=='split' else 'xhci.0'
    with guest(folder,'ahci',disk,flash=flash,usb=kind,cores=2) as q:
        desktop(q)
        q.key_delay=.22
        topology(q,kind,1)
        capture(q,kind+'-controllers')
        q.move(261,448,True)
        wait_pointer(q,261,448)
        q.request('device_add',driver='usb-storage',bus=bus,port=prefix+'3',drive='flash',id='stick')
        time.sleep(1.0)
        long_line(q,'usb get hello.txt')
        output(q,'Imported')
        line(q,'cat hello.txt')
        output(q,'passed')
        line(q,'write out.txt retained')
        output(q,'OK')
        long_line(q,'usb put out.txt')
        output(q,'Exported')
        q.detach('stick')
        time.sleep(.65)
        line(q,'usb ls')
        output(q,'No supported USB FAT32 data volume')
        print('PASS',kind,'USB hotplug, read, write, detach',flush=True)
        q.button('left',True)
        q.detach('pointer')
        time.sleep(.75)
        q.keys('f4')
        topology(q,kind,0)
        capture(q,kind+'-unplug')
        q.request('device_add',driver='usb-tablet',bus=bus,port=prefix+'2',id='replacement')
        time.sleep(.9)
        q.button('left',False)
        q.move(341,383,True)
        wait_pointer(q,341,383)
        topology(q,kind,1)
        if kind=='nested':
            q.detach('replacement')
            q.detach('child')
            time.sleep(.75)
            topology(q,'hub',0)
            capture(q,'hub-removed')
        q.request('quit')
    fat_check(flash.read_bytes(),{b'HELLO   TXT':data,b'OUT     TXT':b'retained'})
    print('PASS',kind,'tablet disconnect while pressed, reconnect, keyboard and FAT mirrors')


if __name__=='__main__':
    models=['split','hub','nested']
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('wiring',nargs='?',choices=models+['all'],default='all')
    args=parser.parse_args()
    for model in (models if args.wiring=='all' else [args.wiring]):
        with tempfile.TemporaryDirectory() as work:
            test(Path(work),model)
