"""Package an already tested Native 03 build. Retest unpacked media in QEMU."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

from disk import DATA, ESP, MARK, SECTORS


MEDIA = (
    ('Disk', 'reference.raw',
     'Диск с сохранением AFS3. Подключите копию IMG как RAW-диск AHCI, NVMe или USB Mass Storage. '
     'Для записи IMG используйте только пустой тестовый носитель. Запись стирает разметку и данные.'),
    ('Live', 'ApertumOS-0.7.7.1-Live-x86_64.iso',
     'Подключите ISO как оптический диск UEFI x64 с GOP.'),
    ('USB', 'ApertumOS-Native03-USB.img',
     'Запись IMG стирает всё на выбранной флешке. Используйте отдельную пустую флешку.'),
)


def package(out):
    if out.exists():
        raise FileExistsError(out)
    commit = subprocess.check_output(['git', 'rev-parse', 'HEAD'], text=True).strip()
    notice = f"""ApertumOS Native 03. Тестовая сборка для x86-64 с UEFI и GOP.
После загрузки ядро работает без служб прошивки. Disk сохраняет данные на диске.
В Live и USB локальные файлы теряются при выключении. Проверено в QEMU с OVMF. На физическом ПК
эта версия пока не испытывалась. Для USB используйте прямые порты xHCI.
Откройте терминал F4. Введите disks для просмотра дисков, usb для справки
по обмену с FAT32, shutdown с подтверждением Enter для выключения через ACPI.

Исходный код
https://github.com/slavyanda/ApertumOS/tree/{commit}
Сборка, оборудование, тесты и ограничения
https://github.com/slavyanda/ApertumOS/blob/{commit}/docs/native-03.md
"""
    efi = Path('BOOTX64.EFI').read_bytes()
    checks = []
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        stage = work / 'release'
        stage.mkdir()
        for kind, filename, usage in MEDIA:
            raw = Path(filename).read_bytes()
            if kind == 'Disk':
                # Never distribute the user's data or a disk from a previous test.
                start, end = DATA*512, (SECTORS-33)*512
                clean = start + len(MARK)
                if (len(raw) != SECTORS*512 or raw[start:clean] != MARK or
                        raw.count(b'\0', clean, end) != end-clean or
                        raw[(ESP+99)*512:(ESP+99)*512+2] != b'MZ'):
                    raise ValueError('Expected the fresh reference.raw from --setup')
            elif not efi or raw.count(efi) != 1:
                raise ValueError(f'{filename} does not match BOOTX64.EFI')
            stem = 'ApertumOS-Native03-' + kind
            name = stem + ('.img' if kind == 'Disk' else Path(filename).suffix)
            dest = stage / (stem + '.zip')
            entries = {name: raw, 'README.txt': (notice + '\n' + usage + '\n').encode('utf-8-sig')}
            for file in ('LICENSE', 'THIRD-PARTY-NOTICES.txt', 'BearSSL-LICENSE.txt', 'FONT-LICENSE.txt'):
                entries[file] = Path(file).read_bytes()
            with ZipFile(dest, 'x') as archive:
                for file, data in entries.items():
                    info = ZipInfo(file)
                    info.external_attr = 0o100644 << 16
                    archive.writestr(info, data, compress_type=ZIP_DEFLATED, compresslevel=9)
            with ZipFile(dest) as archive:
                recovered = archive.read(name)
                if archive.testzip() is not None or recovered != raw:
                    raise ValueError(f'Corrupt archive {dest}')
                (work / filename).write_bytes(recovered)
            checks.extend([f'{sha256(dest.read_bytes()).hexdigest()}  {dest.name}',
                           f'{sha256(raw).hexdigest()}  {name}'])
        (stage / 'SHA256SUMS').write_text('\n'.join(checks) + '\n', encoding='ascii')
        print(*checks, sep='\n', flush=True)
        def check(target):
            script = 'mouse_test.py' if target.startswith('xhci-') else 'storage_test.py'
            subprocess.run([sys.executable, str(Path(script).resolve()), target], cwd=work, check=True)

        with ThreadPoolExecutor(max_workers=2) as pool:
            list(pool.map(check, ('ahci', 'nvme', 'usb', 'fat', 'xhci-usb', 'xhci-tablet', 'xhci-mouse')))
        shutil.copytree(stage, out)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path, help='New directory for the three ZIP files and SHA256SUMS')
    package(parser.parse_args().output)
