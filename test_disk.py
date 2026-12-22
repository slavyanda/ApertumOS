"""Host-side AFS smoke check: python test_disk.py."""
import struct
import tempfile
import zlib
from pathlib import Path

from disk import expand, kind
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


if __name__ == '__main__':
    test_disk_migration()
