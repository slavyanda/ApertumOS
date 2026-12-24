"""Boot an ordinary writable FAT32 USB disk and export the local hardware report."""
from hashlib import sha256
from pathlib import Path
import re
import struct
import tempfile

from account_test import output
from ssd_test import capture, desktop, fat_check, guest, line, long_line, make_image


def check(folder):
    disk=folder/'untouched.raw'
    flash=folder/'writable.raw'
    with disk.open('xb') as f:
        f.write(b'keep this disk')
        f.truncate(128<<20)
    old=sha256(disk.read_bytes()).digest()
    boot=Path('BOOTX64.EFI').read_bytes()
    marker=b'Keep existing USB data'
    media=make_image({'EFI/BOOT/BOOTX64.EFI':boot,'SAVED.TXT':marker})
    media[450]=12
    flash.write_bytes(media)
    with guest(folder,'fat32-live',disk,live=True,flash=flash,cores=2,sound='duplex') as q:
        desktop(q)
        q.key_delay=.23
        line(q,'report')
        output(q,'Created apinfo.txt')
        line(q,'report')
        output(q,'Cannot create apinfo.txt')
        long_line(q,'usb put apinfo.txt')
        output(q,'Exported')
        long_line(q,'usb put apinfo.txt')
        output(q,'USB file already exists')
        capture(q,'hardware-export')
        line(q,'open apinfo.txt')
        q.wait('hardware report in editor',lambda p:p((500,520))!=(244,248,252))
        capture(q,'hardware-report')
        q.request('quit')
    assert sha256(disk.read_bytes()).digest()==old
    saved=flash.read_bytes()
    fat=(2048+32)*512
    data=fat+2*993*512
    # The boot path and existing file must be byte-identical.
    assert saved[data:data+96]==media[data:data+96]
    end=(len(boot)+511)//512+6
    assert saved[fat+8:fat+4*end]==media[fat+8:fat+4*end]
    assert saved[data+512:data+(end-2)*512]==media[data+512:data+(end-2)*512]
    row=saved[data+96:data+128]
    assert row[:11]==b'APINFO  TXT'
    first,n=struct.unpack_from('<HI',row,26)
    assert end==first and 500<n<16384
    at=data+(first-2)*512
    info=saved[at:at+n]
    fat_check(saved,{b'SAVED   TXT':marker,b'APINFO  TXT':info})
    text=info.decode('ascii')
    for item in ('ApertumOS Native 14 hardware report v1 / Live RAM','online=2','ring3=1',
                 'keyboard','pointer','storage','Audio Intel HD Audio','Network unavailable',
                 'PCI buses=1','Disks AHCI=1'):
        assert item in text,(item,text)
    assert 'SATA04' not in text and 'serial' not in text and 'keep this disk' not in text
    assert re.search(r'^00:[0-9a-f]{2}\.0 [0-9a-f]{4}:[0-9a-f]{4} +0c0330 ',text,re.M)
    print(text)
    print('PASS Live report, FAT32 export without replacing EFI or files, private SATA disk unchanged')


if __name__=='__main__':
    with tempfile.TemporaryDirectory() as work:
        check(Path(work))
