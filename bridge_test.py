"""A disk and the xHCI input controller behind different PCI Express root ports."""
from pathlib import Path
import shutil
import tempfile

from account_test import output
from ssd_test import capture, desktop, guest, line


def test(folder,kind):
    disk=folder/'bridge.raw'
    shutil.copyfile('reference.raw',disk)
    with guest(folder,kind,disk,bridged=True,cores=2) as q:
        desktop(q)
        line(q,'pci')
        output(q,'Buses           3',5)
        output(q,'Ignored bridges 0',3)
        output(q,'NVMe controllers '+str(int(kind=='nvme')),1)
        output(q,'VirtIO disks    '+str(int(kind=='virtio')))
        capture(q,'bridge-'+kind)
        line(q,'write saved bridge')
        output(q,'OK')
        q.request('quit')
    with guest(folder,kind,disk) as q:
        desktop(q)
        line(q,'cat saved')
        output(q,'bridge')
        q.request('quit')
    print('PASS PCIe xHCI keyboard, '+kind+' write behind a bridge, read on bus 0')


if __name__=='__main__':
    for device in ('nvme','virtio'):
        with tempfile.TemporaryDirectory() as work:
            test(Path(work),device)
