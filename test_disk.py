"""Host-side AFS smoke check: python test_disk.py."""
import struct
import tempfile
import zlib
from pathlib import Path

from disk import AFS3, expand, kind
from export import snapshot
from inbox import stage


def test_disk_migration():
    legacy = bytearray(64 * 1024**2)
    legacy[512:520] = b'EFI PART'
    legacy[1152:1168] = kind
    struct.pack_into('<QQ', legacy, 1184, 12288, 131072 - 34)
    legacy[12288 * 512:12288 * 512 + 16] = b'APERTUM-VOLUME43'

    copies = (b'first version', b'second version')
    for slot, data in enumerate(copies):
        index = bytearray(33 * 512)
        node = struct.Struct('<40s6I')
        struct.pack_into('<8I', index, 0, 0x32534641, slot + 1, 0, 0, 1, 0, 0, 0)
        node.pack_into(index, 512, b'welcome.txt', 256, 1, 0, 0, 0, 0)
        node.pack_into(index, 512 + 64, b'note.txt', 254, 1, len(data), slot, zlib.crc32(data), 0)
        node.pack_into(index, 512 + 254 * 64, b'inbox', 256, 2, 0, 0, 0, 0)
        node.pack_into(index, 512 + 255 * 64, b'apps', 256, 2, 0, 0, 0, 0)
        struct.pack_into('<I', index, 28, zlib.crc32(index))
        start = (12288 + 4096 + 64 * slot) * 512
        legacy[start:start + len(index)] = index
        bank = (12288 + 4352 + 128 * (2 + slot)) * 512
        legacy[bank:bank + len(data)] = data

    modern = expand(legacy)
    for slot, data in enumerate(copies):
        expected = slot + 1, {'welcome.txt': b'', 'inbox/': b'', 'inbox/note.txt': data, 'apps/': b''}
        assert snapshot(legacy, slot) == snapshot(modern, slot) == expected
        start = (12288 + 4096 + 512 * slot) * 512
        assert modern[start:start + 4] == b'AFS3'

    with tempfile.TemporaryDirectory() as temp:
        path = Path(temp) / 'wide.bin'
        payload = b'A' * 32768
        path.write_bytes(payload)
        stage(modern, [path])
        start = (12288 + 5120 + 768 * 512) * 512 + 64
        assert modern[start:start + len(payload)] == payload


    # Profiled AFS3. Duplicate paths are legal across users. A matching
    # CRC alone must not make a malformed account table acceptable.
    base = AFS3.index_offset(1)
    index = memoryview(modern)[base:base+AFS3.index_size]
    index[3] |= 128
    index[36:40] = b'APU1'
    index[40:46] = b'alice\0'
    index[104:108] = b'bob\0'
    index[296] = 1 << 4
    struct.pack_into('<I', index, 488, 2)
    AFS3.node.pack_into(index, 512+2*AFS3.node.size, b'welcome.txt', 768, 1, 0, 0, 0, 0)

    def read():
        struct.pack_into('<I', index, 28, 0)
        struct.pack_into('<I', index, 28, zlib.crc32(index))
        return snapshot(modern, 1)
    names = read()[1]
    assert names['bob/welcome.txt'] == names['alice/welcome.txt'] == b''
    assert names['alice/inbox/note.txt'] == copies[1]
    for offset, value in [(296, 0), (296, 0x11), (488, 255), (492, 3), (104, ord('/')),
                          (36, 0), (3, 0x33), (297, 0x80)]:
        previous = index[offset]
        index[offset] = value
        assert read() is None
        index[offset] = previous
    index[104:110] = b'alice\0'
    assert read() is None
    print('PASS migration, staging, per-profile paths and invalid profile metadata')


if __name__ == '__main__':
    test_disk_migration()
