"""Pack Native 08. Create the Disk edition only through the unpacked installer."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import chdir
from hashlib import sha256
from pathlib import Path
import shutil
import subprocess
import tempfile
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

import ssd_test as ssd


def package(out):
    if out.exists():
        raise FileExistsError(out)
    if not __debug__:
        raise RuntimeError('Test assertions must be enabled')
    commit = subprocess.check_output(['git', 'rev-parse', 'HEAD'], text=True).strip()
    notice = f"""ApertumOS Native 08. Тестовая сборка для x86-64 с UEFI и GOP.
После загрузки ядро работает без служб прошивки. Проверено в QEMU с OVMF.
На физическом ПК эта версия пока не испытывалась. Secure Boot выключен.
Для USB используйте прямые порты xHCI. Для первого запуска выделите 1536 МиБ ОЗУ.

В Live файлы хранятся в памяти до выключения. Для установки выберите I
при загрузке или введите install в терминале F4. Нужен отдельный диск
SATA AHCI или NVMe от 128 МиБ с логическим сектором 512 байт.
ВНИМАНИЕ! Установка займёт весь выбранный диск. Заранее сохраните данные
и отключите лишние диски. Сверьте тип, размер и серийный номер устройства.
Enter проверяет диск без записи. Если все секторы нулевые, введите INSTALL
и нажмите Enter. Если есть данные, нажмите F только для их удаления.
Быстрое форматирование удаляет все разделы и файлы и сразу устанавливает ОС.
Для подтверждения наберите FORMAT, пробел и показанный номер диска,
затем нажмите Enter. До подтверждения Esc отменяет операцию. Быстрое
форматирование не гарантирует безвозвратного стирания данных.
После сообщения об успехе выключите машину, отключите установочный носитель
и загрузите SSD через UEFI. Система использует один том Apertum.
В терминале F4 доступны disks, volume, stat, verify, usb и shutdown.

Рабочий стол открывается без запущенных окон. Нажмите Win или Home
и начните вводить имя программы. Для запуска по имени нажмите Win+R
и введите, например, calc или notepad. Работают приложения ApertumOS.
Win+E открывает отдельное окно «Файлов». Win+I открывает параметры.
Win+Tab показывает окна и рабочие столы. Alt+Tab переключает окна.
Перетащите окно к краю экрана или нажмите Win+стрелку для привязки.
Win+D скрывает и возвращает окна. Win+A открывает быстрые настройки,
Win+N показывает календарь и уведомления. Alt+Shift меняет раскладку.
Shift и Caps Lock управляют регистром. Delete удаляет символ справа и
повторяется при удержании. Ctrl+Delete удаляет слово справа, в конце текста
удаляет предыдущее слово.
Встроенные программы открываются во вкладках. Для переключения нажмите
на вкладку или Ctrl+Tab. Ctrl+W закрывает текущую вкладку.
В Блокноте доступны «Сохранить», «Открыть», «Новый файл» и «Новое окно».
В «Файлах» один щелчок выделяет, два открывают объект.
Ctrl+A выделяет все строки. Ctrl+C и Ctrl+X подготавливают копирование
и перемещение обычных файлов TXT, BIN и PKG. В другой папке нажмите Ctrl+V.
Папки и большие потоковые записи копировать нельзя. Совпадение имени
отменяет вставку всей группы без замены файлов. F2 переименовывает файл.
Для выделения диапазона зажмите ЛКМ на первой строке и ведите к последней.
Удерживайте указатель у нижнего или верхнего края списка для прокрутки.
Отпустите кнопку и проверьте число выбранных элементов перед удалением.
ПКМ по значку внизу открывает меню «Новое окно» и «Следующее окно».
F8 показывает список окон. Листайте его колёсиком или Page Up и Page Down.

Исходный код
https://github.com/slavyanda/ApertumOS/tree/{commit}
Сборка, оборудование, тесты и ограничения
https://github.com/slavyanda/ApertumOS/blob/{commit}/docs/native-08.md
"""
    efi = Path('BOOTX64.EFI').read_bytes()
    checks = []
    licenses = {file: Path(file).read_bytes() for file in (
        'LICENSE', 'THIRD-PARTY-NOTICES.txt', 'BearSSL-LICENSE.txt', 'FONT-LICENSE.txt')}
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        stage = work / 'release'
        stage.mkdir()
        shutil.copyfile('payload.bin', work/'payload.bin')

        def archive(kind, source, target, usage):
            raw = source.read_bytes()
            if kind != 'Disk' and (not efi or raw.count(efi) != 1):
                raise ValueError(f'{source} does not match BOOTX64.EFI')
            stem = 'ApertumOS-Native08-' + kind
            name = stem + ('.img' if kind == 'Disk' else source.suffix)
            dest = stage / (stem + '.zip')
            entries = {name: raw, 'README.txt': (notice + '\n' + usage + '\n').encode('utf-8-sig'),
                       **licenses}
            with ZipFile(dest, 'x') as z:
                for file, data in entries.items():
                    info = ZipInfo(file)
                    info.external_attr = 0o100644 << 16
                    z.writestr(info, data, compress_type=ZIP_DEFLATED, compresslevel=9)
            with ZipFile(dest) as z:
                if z.testzip() is not None:
                    raise ValueError(f'Corrupt archive {dest}')
                with z.open(name) as src, target.open('xb') as dst:
                    shutil.copyfileobj(src, dst)
            checksum = sha256(raw)
            if ssd.digest(target) != checksum.digest():
                raise ValueError(f'Unexpected image in {dest}')
            checks.extend([f'{sha256(dest.read_bytes()).hexdigest()}  {dest.name}',
                           f'{checksum.hexdigest()}  {name}'])

        archive('Live', Path(ssd.LIVE), work/ssd.LIVE,
                'Подключите ISO как оптический диск UEFI x64.')
        archive('USB', Path(ssd.USB), work/ssd.USB,
                'Запись IMG стирает всё на выбранной флешке. Используйте отдельную пустую флешку.')

        def sata():
            folder = work/'sata'
            folder.mkdir()
            disk = folder/'empty.raw'
            # Package only this newly created image, before its first boot.
            with disk.open('xb') as f:
                f.truncate(512*ssd.MIB)
            ssd.install(folder, 'ahci', disk)
            ssd.validate(disk, initial=True)
            unpacked = folder/'test.raw'
            archive('Disk', disk, unpacked,
                    'Система уже установлена. Для виртуальной машины подключите копию IMG как '
                    'RAW-диск SATA AHCI или NVMe. Образ имеет фиксированную длину 512 МиБ. '
                    'Для установки на другой размер используйте Live или USB.')
            ssd.exercise(folder, 'ahci', unpacked)
            print('PASS packaged Live ISO and Disk', flush=True)

        def nvme():
            folder = work/'nvme'
            folder.mkdir()
            ssd.run(folder, 'nvme')

        with chdir(work), ThreadPoolExecutor(max_workers=2) as pool:
            jobs = [pool.submit(fn) for fn in (sata, nvme)]
            for job in jobs:
                job.result()
        (stage / 'SHA256SUMS').write_text('\n'.join(checks) + '\n', encoding='ascii')
        print(*checks, sep='\n', flush=True)
        shutil.copytree(stage, out)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path, help='New directory for the three ZIP files and SHA256SUMS')
    package(parser.parse_args().output)
