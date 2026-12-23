"""Package an already tested Native 02 Live build. Retest unpacked media in QEMU."""
import argparse
from hashlib import sha256
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED


MEDIA = (
    ('Live', 'ApertumOS-0.7.7.1-Live-x86_64.iso',
     'Подключите ISO как оптический диск UEFI x64 с GOP.'),
    ('USB', 'ApertumOS-Native02-USB.img',
     'Запись IMG стирает всё на выбранной флешке. Используйте отдельную пустую флешку.'),
)


def package(out):
    if out.exists():
        raise FileExistsError(out)
    commit = subprocess.check_output(['git', 'rev-parse', 'HEAD'], text=True).strip()
    notice = f"""ApertumOS Native 02. Тестовая сборка Live для x86-64 с UEFI и GOP.
После загрузки ядро работает без служб прошивки. Изменения хранятся в ОЗУ
и теряются при выключении. Проверено в QEMU с OVMF. На физическом ПК
эта версия пока не испытывалась. Для USB используйте прямые порты xHCI.
Откройте терминал F4. Команда input показывает устройства, mem проверяет
память, shutdown с подтверждением Enter выключает машину через ACPI.

Исходный код
https://github.com/slavyanda/ApertumOS/tree/{commit}
Сборка, оборудование, тесты и ограничения
https://github.com/slavyanda/ApertumOS/blob/{commit}/docs/native-02.md
"""
    efi = Path('BOOTX64.EFI').read_bytes()
    checks = []
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        stage = work / 'release'
        stage.mkdir()
        for kind, filename, usage in MEDIA:
            raw = Path(filename).read_bytes()
            if not efi or raw.count(efi) != 1:
                raise ValueError(f'{filename} does not match BOOTX64.EFI')
            stem = 'ApertumOS-Native02-' + kind
            name = stem + Path(filename).suffix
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
        for device in ('xhci-mouse', 'xhci-tablet', 'xhci-usb'):
            subprocess.run([sys.executable, str(Path('mouse_test.py').resolve()), device],
                           cwd=work, check=True)
        shutil.copytree(stage, out)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path, help='New directory for the two ZIP files and SHA256SUMS')
    package(parser.parse_args().output)
