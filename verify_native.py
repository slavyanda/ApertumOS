"""Run ApertumOS regression suites from a clean, previously built checkout.

Run build.py --setup and then build.py --live first. All guest scripts use
private disks. This command does not create releases, keys for distribution or
Git branches. The C and embedded PIC tests require an x86-64 Linux host.
"""
import argparse
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile
import time

ROOT=Path(__file__).resolve().parent
BEAR=Path('.tls/bearssl-0.6')
SAN=['clang','-O2','-std=gnu17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-sanitize-recover=all']
C_TESTS="""a1_schedule a1_user afs4 afs_crc curve art browser decimal desktop desktop_selection
edtext fat file_selection flow hda heap kernel_image madt native_calls pages pci_bus present ps2 ramdisk scroll
search services shell storage style unit user_gate video virtio virtio_gpu virtio_net virtqueue webtext windows xhci""".split()
GUESTS={
    'core': ['smp','user_mode','user_mode --bench','native','cpu','snapshot','multitask',
             'ipc','ipc --cores 4','native_ipc','editor','heap','flow','channel','native_apps','calc'],
    'accounts':['account afs3','account afs4','account live','svc','aps','apx','switch','search','state','graph','share','directory afs3','directory afs4','policy','unit'],
    'network':['svc_net '+model for model in
               ['e1000','e1000-82544gc','e1000-82545em','e1000e','virtio']],
    'devices':['bridge','gpu all','audio all','hub all','report'],
    'input':['desktop','mouse all','mouse xhci-ide','keyboard all'],
    'shell':['windows','task','tabs','shell','explorer','scroll','marquee','pause'],
    'storage':['storage all','format','ssd all'],
}
DISKS=['ahci','nvme','virtio']
GROUPS=['host',*GUESTS,'installed']


def host_tasks(work):
    for name in C_TESTS:
        exe=work/name
        yield [*SAN,'test_'+name+'.c','-o',exe]
        yield [exe]
    for name,define in [('afs4','APERTUM_ASYNC'),('a1_user','A1_PIC'),
                        ('desktop_selection','APERTUM_INSTALLER')]:
        exe=work/define
        yield [*SAN,'-D'+define,'test_'+name+'.c','-o',exe]
        yield [exe]
    exe=work/'flow-jobs'
    yield [*SAN,'-DAPERTUM_ASYNC','-DAPERTUM_FLOW_TEST','test_afs4.c','-o',exe]
    yield [exe]
    yield ['cc','-fno-builtin','-Icompat','test_bsd.c','-o',work/'bsd']
    yield [work/'bsd']
    yield ['make','-s','-C',BEAR,'lib']
    for name in ['aps','apx','apu']:
        exe=work/('test-'+name)
        yield [*SAN,'-DAPERTUM_'+name.upper()+'_TEST','-I',BEAR/'inc','test_afs4.c',
               BEAR/'build/libbearssl.a','-o',exe]
        yield [sys.executable,'test_'+name+'.py','--host',exe]
    for script in ('test_build_native','test_pack_native','test_disk'):
        yield [sys.executable,script+'.py']
    yield [sys.executable,'test_boot_media.py','--live']
    yield [sys.executable,'pc/make.py','--test']


def tasks(group,work,disk):
    if group=='host':
        yield from host_tasks(work)
    elif group=='installed':
        for model in DISKS:
            yield [sys.executable,'async_test.py',model,'--cores','1' if model=='ahci' else '4',
                   '--disk',disk]
            yield [sys.executable,'apu_test.py',disk,'--kind',model]
            yield [sys.executable,'quota_test.py','--disk',disk,'--kind',model]
    else:
        for case in GUESTS[group]:
            name,*args=case.split()
            yield [sys.executable,name+'_test.py',*args]


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('groups',nargs='+',choices=[*GROUPS,'all'])
    parser.add_argument('--disk',type=Path,help='pristine image from the matching Disk ZIP')
    parser.add_argument('--list',action='store_true',help='show commands without running them')
    args=parser.parse_args()
    groups=GROUPS if 'all' in args.groups else args.groups
    if not __debug__ or os.environ.get('PYTHONOPTIMIZE'):
        parser.error('test assertions must be enabled')
    if 'installed' in groups and not args.list:
        if not args.disk or not args.disk.is_file() or args.disk.is_symlink():
            parser.error('installed tests require --disk with a regular file, never a device')
    disk=args.disk.resolve() if args.disk else '<pristine.img>'
    with tempfile.TemporaryDirectory(prefix='apertum-verify-') as tmp:
        work=Path(tmp).resolve()
        for group in groups:
            start=time.monotonic()
            for step in tasks(group,work,disk):
                print(shlex.join(map(str,step)),flush=True)
                if not args.list:
                    subprocess.run(step,cwd=ROOT,check=True)
            if not args.list:
                print(f'PASS {group} in {time.monotonic()-start:.1f} seconds',flush=True)


if __name__=='__main__':
    main()
