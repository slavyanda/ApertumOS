"""Optional sparse-file integration test. Requires a 64-bit host and sparse files."""
import mmap
from pathlib import Path
import struct
import tempfile

from disk import check_afs4
from export import latest
from grow import grow
from ssd_test import MIB, desktop, digest, guest, install, line, validate, verify_word


def test_large():
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        small = folder/'minimum.raw'
        with small.open('xb') as f:
            f.truncate(128*MIB)
        install(folder, 'ahci', small)
        validate(small, initial=True)
        same_size = folder/'256.raw'
        grow(small, same_size, 256)
        validate(same_size, initial=True)
        before = digest(same_size)
        large = folder/'high-lba.raw'
        # Force the next allocations above the largest 32-bit LBA.
        grow(same_size, large, (1 << 21)+16)
        assert before == digest(same_size)
        with guest(folder, 'nvme', large) as q:
            desktop(q)
            line(q, 'write high passed')
            line(q, 'sync')
            resets = q.resets
            line(q, 'reboot')
            q.keys('ret')
            desktop(q, resets)
            line(q, 'cat high')
            verify_word(q)
            line(q, 'shutdown')
            q.keys('ret')
        with large.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as raw:
            check_afs4(raw)
            assert struct.unpack_from('<I', raw, 458)[0] == 0xffffffff
            pos, n = latest(raw)[1]['high']
            assert pos//512 >= 1 << 32 and raw[pos:pos+n] == b'passed'
            print('PASS 128 MiB install, 256 MiB AFS4, NVMe reboot and read at LBA', pos//512)


if __name__ == '__main__':
    test_large()
