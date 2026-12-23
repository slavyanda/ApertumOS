"""Build the UEFI PC variant using the common Horizon sources in this repo."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

pc = Path(__file__).resolve().parent
root = pc.parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--test',action='store_true',help='Run x86-64 PE and USB input tests')
options=parser.parse_args()
out=pc/'outputs'
out.mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(prefix='apertum-pc-') as tmp:
    stage=Path(tmp)
    build=stage/'build'
    build.mkdir()
    for pattern in ('*.h','LICENSE','*-LICENSE.txt','THIRD-PARTY-NOTICES.txt',
                    'UPSTREAM.md','SDK.md','upstream/freebsd/*.c','compat/**/*.h',
                    '.tls/bearssl.tar.gz'):
        for source in root.glob(pattern):
            if source.name in {'font.h','timer.h','ac97.h','bootui.h','vmbootui.h',
                               'pages.h','paging.h','xhci.h','xhci_hid.h',
                               'ahci.h','nvme.h','disk_pci.h','block.h','usb_mass.h',
                               'fat_exchange.h','gpt_volume.h','setup.h','svga.h','webtext.h','browser.h'}:
                continue
            dest=build/source.relative_to(root)
            dest.parent.mkdir(exist_ok=True,parents=True)
            shutil.copyfile(source,dest)
    for folder in ['build','input-test','usb-test','testharness']:
        shutil.copytree(pc/folder,stage/folder,dirs_exist_ok=True,
                        ignore=shutil.ignore_patterns('__pycache__','*.obj','*.EFI','*.ppm','*.png','.DS_Store'))
    for script in ('pcbuild.py','pack.py'):
        subprocess.run([sys.executable,script],cwd=build,check=True)
    if options.test:
        def test(*args):
            subprocess.run(args,cwd=stage,check=True)
        for name,src in [('test-hid','usb-test/hid.c'),('test-input','input-test/test.c')]:
            test('clang','-std=c11','-fsanitize=address,undefined',src,'-o',name)
            test('./'+name)
        host = ['-arch','x86_64'] if sys.platform == 'darwin' else ['-D_GNU_SOURCE']
        test('clang',*host,'-O2','testharness/pctest.c','-o','testharness/pctest')
        test(sys.executable,'testharness/usbtest.py','outputs/ApertumOS-0.7.8-PC-USB-x64.img')
    for file in sorted((stage/'outputs').iterdir()):
        shutil.copyfile(file,out/file.name)
        print(out/file.name)
