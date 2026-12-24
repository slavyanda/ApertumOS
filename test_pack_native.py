"""Host checks for release packaging. Real USB boot is mandatory in pack_native.py."""
from contextlib import chdir, redirect_stdout
from hashlib import sha256
import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile

import pack_native as pack


class PackageTests(unittest.TestCase):
    def setUp(self):
        work = self.enterContext(tempfile.TemporaryDirectory())
        self.enterContext(chdir(work))
        self.enterContext(redirect_stdout(io.StringIO()))
        self.enterContext(patch.object(pack.subprocess, 'check_output', return_value='abc123\n'))
        self.boot = self.enterContext(patch.object(pack.mouse_test, 'run'))
        for name in ('LICENSE', 'THIRD-PARTY-NOTICES.txt', 'BearSSL-LICENSE.txt', 'FONT-LICENSE.txt'):
            Path(name).write_text(name, encoding='ascii')
        menu = f'NATIVE {pack.VERSION}  /  UEFI BOOT PICKER'.encode()
        disk = b'MZdisk' + menu
        Path('payload.bin').write_bytes(disk)
        self.efi = (b'MZlive' + menu + f'APERTUM OS    /    NATIVE {pack.VERSION}'.encode() + disk)
        Path('BOOTX64.EFI').write_bytes(self.efi)
        self.usb = Path(pack.ssd.USB)
        self.usb.write_bytes(f'ApertumOS Native {pack.VERSION} Live.'.encode() + self.efi)
        self.output = Path('release')

    def test_file_only(self):
        def verify_usb(device):
            self.assertEqual(device, 'xhci-usb')
            raw = self.usb.read_bytes()
            self.assertEqual(raw[450], 0x0c)
            self.assertEqual(raw[2048*512 + 82:2048*512 + 90], b'FAT32   ')
            self.assertEqual(raw.count(self.efi), 1)
            self.assertNotIn(b'README  TXT', raw)

        self.boot.side_effect = verify_usb
        pack.package(self.output, fat32_only=True)
        self.boot.assert_called_once()
        archive = self.output / (pack.PREFIX + 'FAT32.zip')
        with ZipFile(archive) as z:
            self.assertIsNone(z.testzip())
            self.assertEqual(z.read('EFI/BOOT/BOOTX64.EFI'), self.efi)
            info = 'AP' + pack.VERSION + 'INFO/'
            text = z.read(info + 'README.txt').decode('utf-8-sig')
            self.assertIn('abc123', text)
            self.assertIn(sha256(self.efi).hexdigest(), text)
            self.assertEqual(z.read(info + 'LICENSE'), b'LICENSE')
            tag,start,length,digest = z.read(info + 'APU1.TXT').decode('ascii').split()
            self.assertEqual(tag,'APU1')
            installed=self.efi[int(start):int(start)+int(length)]
            self.assertEqual(installed,Path('payload.bin').read_bytes())
            self.assertEqual(sha256(installed).hexdigest(),digest)
        sums = (self.output / 'SHA256SUMS').read_text(encoding='ascii').splitlines()
        self.assertEqual(sums, [f'{sha256(archive.read_bytes()).hexdigest()}  {archive.name}',
                                f'{sha256(self.efi).hexdigest()}  EFI/BOOT/BOOTX64.EFI'])
        with self.assertRaises(FileExistsError):
            pack.package(self.output, fat32_only=True)

    def test_failed_boot(self):
        self.boot.side_effect = RuntimeError('No desktop')
        with self.assertRaisesRegex(RuntimeError, 'No desktop'):
            pack.package(self.output, fat32_only=True)
        self.assertFalse(self.output.exists())

    def test_stale_labels(self):
        for label in (b'MZliveNATIVE ', b'MZdiskNATIVE ', b'APERTUM OS    /    NATIVE '):
            with self.subTest(label=label):
                expected = label + pack.VERSION.encode()
                old = self.efi.replace(expected, label + b'00')
                Path('BOOTX64.EFI').write_bytes(old)
                Path('payload.bin').write_bytes(old[old.index(b'MZdisk'):])
                self.usb.write_bytes(f'ApertumOS Native {pack.VERSION} Live.'.encode() + old)
                with self.assertRaisesRegex(ValueError, 'Boot menu or installer version'):
                    pack.package(self.output, fat32_only=True)
                self.boot.assert_not_called()
                self.assertFalse(self.output.exists())

    def test_mixed_builds(self):
        self.usb.write_bytes(b'old media')
        with self.assertRaises(ValueError):
            pack.package(self.output, fat32_only=True)
        self.boot.assert_not_called()
        self.assertFalse(self.output.exists())


if __name__ == '__main__':
    unittest.main()
