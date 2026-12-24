"""Test and package Native Live media. Build the Disk edition through the installer."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import chdir
from hashlib import sha256
from pathlib import Path
import shutil
import subprocess
import tempfile
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

import mouse_test
from pc.build.fat32 import make_image
import ssd_test as ssd


VERSION = '14'
PREFIX = 'ApertumOS-Native' + VERSION + '-'
EFI = 'EFI/BOOT/BOOTX64.EFI'


PROFILE_GUIDE = """В Win+R введите users для создания администратора. По умолчанию доступны
четыре профиля. Перед первым входом на общем ПК задайте пароль.
Пароль вводится в отдельном окне. Для создания паролей нужен RDRAND.
В Live профили и файлы исчезнут при перезагрузке. На установленном SSD
вход станет обязательным. Запомните пароль. Сброса и шифрования диска нет.
Перед первым созданием профиля на старом томе сделайте резервную копию.
Отмеченный профилями индекс AFS не поддерживается прежними версиями ОС.
Win+L блокирует сеанс. Чтобы оставить окна открытыми, нажмите F2 на
экране блокировки или введите switch в терминале F4. Для выбора профиля
на экране входа нажимайте Tab. Выход из сеанса закроет окна и черновики.
Администратор может расширить каталог до 32 профилей. Сначала сохраните
полную резервную копию и прочитайте предупреждение команды users expand.
После перехода старые ядра не поддерживают этот том.
В Win+R введите services.msc для управления службами. В терминале F4 введите
isolation для проверки защиты. Для программ A1 и C нужен процессор с NX.
В Win+R откройте journal или monitor. В журнале Enter сохраняет строку.
В терминале F4 введите read journal.txt для просмотра записей, runtime для
диагностики приложений или svc status web для проверки службы браузера.
Команда cpu показывает доступные ядра и число квантов A1 на других ядрах.
Команда mem проверяет память. В мониторе есть объём частной памяти в КиБ.
На установленном диске AFS4 проверьте фоновую запись командой mkfile test 16 x
под администратором при наличии места. Дождитесь OK, затем введите verify test.
Команда io status показывает ход работы. Для отмены используйте io cancel
или Ctrl+C в пустой строке. Одновременно выполняется одна такая операция.
Устройства можно проверить командами pci, input, video, audio, disks или net.
Команда play имя.wav читает короткий файл PCM16 из текущей папки или inbox.
Команда report создаёт в текущей папке apinfo.txt с моделью процессора,
идентификаторами PCI и состоянием драйверов. Для просмотра введите open apinfo.txt.
Для сохранения на одной подключённой флешке FAT32 с MBR введите usb put apinfo.txt.
Одноимённый файл на флешке сохранится, повторный экспорт будет отклонён.
Win+F открывает поиск по личным текстам. Выберите свободное имя вместо
memo, если файл уже существует. В терминале F4 выполните команды
write memo hello
edit memo
Сохраните файл по Ctrl+S. Для поиска в документе нажмите Ctrl+F.
В «Файлах» Ctrl+E открывает выбранный текст в изолированном редакторе.
В терминале также доступны plot sin(x), heap, jobs и svc policy.
Команда pkg policy показывает режим доверия к приложениям A1.
Отдельная команда pkg policyx показывает режим доверия к приложениям APX1.
Службы пользователя доступны через unit list. Ключей издателя в
комплекте нет. Доверяйте только проверенным издателям.
На новых установках AFS4 команда update показывает состояние резервных
образов. Обновление ядра требует отдельного доверенного ключа издателя.
Перед обновлением прочитайте docs/updates-13.md и сохраните резервную копию."""


def fat32_guide(commit, efi):
    return fr"""ApertumOS Native {VERSION} Live • x86-64 с UEFI и графикой GOP

Пробный запуск с флешки FAT32 без форматирования и установки на диск

1. Распакуйте ZIP на компьютере. Сохраните важные файлы с флешки.
   Если на ней уже есть папка EFI, сохраните её без изменений и используйте
   другую флешку FAT32. Не объединяйте папки и не заменяйте загрузчик.
2. Скопируйте папку EFI из архива в корень флешки. Проверьте путь
   X:\EFI\BOOT\BOOTX64.EFI, где X — буква флешки. Безопасно извлеките её.
3. Подключите флешку напрямую к USB-порту xHCI тестового ПК.
   Рекомендуется от 1536 МиБ ОЗУ. Для загрузки нужен выключенный Secure Boot.
   Если включён BitLocker, перед изменением настроек прошивки убедитесь,
   что у вас есть ключ восстановления.
4. Откройте меню загрузки ПК, обычно клавишей F12, F11 или Esc.
   Выберите UEFI с названием флешки. Если записи нет, попробуйте открыть
   \EFI\BOOT\BOOTX64.EFI на флешке через Boot from EFI File.
5. Дождитесь рабочего стола. Для Live не нажимайте I и не запускайте
   install. Установка стирает весь выбранный диск. Файлы сеанса Live
   хранятся в оперативной памяти до перезагрузки или выключения.

Win открывает «Пуск». Win+E открывает «Файлы». На свободном месте рабочего
стола удерживайте левую кнопку мыши и тяните рамку для выделения ярлыков.
Для прокрутки длинного списка перетащите ползунок справа.

{PROFILE_GUIDE}

Загрузка проверена в QEMU с OVMF. Конкретный физический ПК не проверялся.
Исходный код
https://github.com/slavyanda/ApertumOS/tree/{commit}
Инструкция и ограничения
https://github.com/slavyanda/ApertumOS/blob/{commit}/docs/native-{VERSION}.md
SHA-256 файла {EFI}
{sha256(efi).hexdigest()}
""".replace('\n', '\r\n').encode('utf-8-sig')


def checked_archive(dest, name, raw, target, info):
    """Extract the actual boot file or image for testing, checking every member."""
    entries = {name: raw, **info}
    with ZipFile(dest, 'x') as z:
        for file, data in entries.items():
            member = ZipInfo(file)
            member.external_attr = 0o100644 << 16
            z.writestr(member, data, compress_type=ZIP_DEFLATED, compresslevel=9)
    with ZipFile(dest) as z:
        # Reading each member to EOF also verifies its ZIP CRC.
        if z.namelist() != list(entries) or any(z.read(k) != v for k, v in info.items()):
            raise ValueError(f'Unexpected entries in {dest}')
        with z.open(name) as src, target.open('xb') as dst:
            shutil.copyfileobj(src, dst)
    checksum = sha256(raw).digest()
    if ssd.digest(target) != checksum:
        raise ValueError(f'Unexpected contents of {name} in {dest}')
    return {dest.name: ssd.digest(dest).hex(), name: checksum.hex()}


def boot_fat32(work, extracted):
    # Model copying only EFI to an ordinary FAT32 partition, not writing the USB IMG.
    image = make_image({EFI: extracted.read_bytes()})
    image[450] = 0x0c  # MBR FAT32 LBA
    with tempfile.TemporaryDirectory(dir=work) as folder, chdir(folder):
        Path(ssd.USB).write_bytes(image)
        mouse_test.run('xhci-usb')
    print('PASS packaged EFI on FAT32 USB', flush=True)


def package(out, fat32_only=False):
    if out.exists():
        raise FileExistsError(out)
    if not __debug__:
        raise RuntimeError('Test assertions must be enabled')
    commit = subprocess.check_output(['git', 'rev-parse', 'HEAD'], text=True).strip()
    notice = f"""ApertumOS Native {VERSION}. Тестовая сборка для x86-64 с UEFI и GOP.
После загрузки ядро работает без служб прошивки. Проверено в QEMU с OVMF.
На физическом ПК эта версия пока не испытывалась. Secure Boot выключен.
Для USB используйте прямые порты xHCI. Для первого запуска выделите 1536 МиБ ОЗУ.

В Live файлы хранятся в памяти до выключения. Для установки выберите I
при загрузке или введите install в терминале F4. Нужен отдельный диск
SATA AHCI, NVMe или VirtIO Block от 128 МиБ с логическим сектором 512 байт.
Для VirtIO Block нужны современный интерфейс, FLUSH и серийный номер.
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

{PROFILE_GUIDE}

Рабочий стол открывается без запущенных окон. Нажмите Win или Home
и начните вводить имя программы. Для запуска по имени нажмите Win+R
и введите, например, calc или notepad. Работают приложения ApertumOS.
На свободном месте рабочего стола зажмите левую кнопку мыши и потяните
рамку для выделения ярлыков. В длинном списке перетаскивайте ползунок справа.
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
https://github.com/slavyanda/ApertumOS/blob/{commit}/docs/native-{VERSION}.md
"""
    efi = Path('BOOTX64.EFI').read_bytes()
    payload = Path('payload.bin').read_bytes()
    if not payload.startswith(b'MZ') or not efi.startswith(b'MZ') or efi.count(payload) != 1:
        raise ValueError('Run build.py --live last to embed the disk loader in BOOTX64.EFI')
    # The Live executable also contains a complete copy of the disk loader.
    # Check each independently, so one current label cannot hide a stale one.
    live_code = efi.replace(payload, b'', 1)
    picker = f'NATIVE {VERSION}  /  UEFI BOOT PICKER'.encode()
    installer = f'APERTUM OS    /    NATIVE {VERSION}'.encode()
    if picker not in payload or picker not in live_code or installer not in live_code:
        raise ValueError(f'Boot menu or installer version does not match Native {VERSION}')
    licenses = {file: Path(file).read_bytes() for file in (
        'LICENSE', 'THIRD-PARTY-NOTICES.txt', 'BearSSL-LICENSE.txt', 'FONT-LICENSE.txt')}
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp).resolve()
        stage = work / 'release'
        stage.mkdir()
        usb = Path(ssd.USB).read_bytes()
        if usb.count(efi) != 1 or f'ApertumOS Native {VERSION} Live.'.encode() not in usb:
            raise ValueError(f'{ssd.USB} does not match the Native {VERSION} Live build')
        folder = 'AP' + VERSION + 'INFO/'
        info = {folder + 'README.txt': fat32_guide(commit, efi)}
        # Keep a single EFI file on the medium. An offline publisher can
        # extract the exact installed payload from the pinned FAT32 ZIP.
        location = f'APU1 {efi.index(payload)} {len(payload)} {sha256(payload).hexdigest()}\r\n'
        info[folder + 'APU1.TXT'] = location.encode('ascii')
        info.update({folder + name: contents for name, contents in licenses.items()})
        extracted = work / 'BOOTX64.EFI'
        checks = checked_archive(stage / (PREFIX + 'FAT32.zip'), EFI, efi, extracted, info)
        boot_fat32(work, extracted)

        def archive(kind, raw, target, usage):
            name = PREFIX + kind + ('.iso' if kind == 'Live' else '.img')
            info = {'README.txt': (notice + '\n' + usage + '\n').encode('utf-8-sig'), **licenses}
            dest = stage / (PREFIX + kind + '.zip')
            checks.update(checked_archive(dest, name, raw, target, info))

        if not fat32_only:
            (work / 'payload.bin').write_bytes(payload)
            live = Path(ssd.LIVE).read_bytes()
            if live.count(efi) != 1:
                raise ValueError(f'{ssd.LIVE} does not match BOOTX64.EFI')
            archive('Live', live, work/ssd.LIVE,
                    'Подключите ISO как оптический диск UEFI x64.')
            archive('USB', usb, work/ssd.USB,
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
            archive('Disk', disk.read_bytes(), unpacked,
                    'Система уже установлена. Для виртуальной машины подключите копию IMG как '
                    'RAW-диск SATA AHCI, NVMe или VirtIO Block. Образ имеет фиксированную длину 512 МиБ. '
                    'Для установки на другой размер используйте Live или USB.')
            ssd.exercise(folder, 'ahci', unpacked)
            print('PASS packaged Live ISO and Disk', flush=True)

        def nvme():
            folder = work/'nvme'
            folder.mkdir()
            ssd.run(folder, 'nvme')

        if not fat32_only:
            with chdir(work), ThreadPoolExecutor(max_workers=2) as pool:
                jobs = [pool.submit(fn) for fn in (sata, nvme)]
                for job in jobs:
                    job.result()
        for name, digest in checks.items():
            if name.endswith('.zip') and ssd.digest(stage / name).hex() != digest:
                raise ValueError(f'Archive changed during testing: {name}')
        manifest = ''.join(f'{digest}  {name}\n' for name, digest in checks.items())
        (stage / 'SHA256SUMS').write_text(manifest, encoding='ascii')
        print(manifest, end='', flush=True)
        shutil.copytree(stage, out)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--fat32-only', action='store_true', help='Only package and boot the FAT32 file bundle')
    parser.add_argument('output', type=Path, help='New directory for the tested ZIP files and SHA256SUMS')
    args = parser.parse_args()
    package(args.output, args.fat32_only)
