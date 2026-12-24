"""Start real QEMU application processors after ExitBootServices."""
from pathlib import Path
from hashlib import sha256
import subprocess
import sys
import tempfile

from build_native import compile_program
from build_tls import zig
from pc.build.fat32 import make_image
from user_mode_test import ROOT, boot


def build(directory,cores):
    def run(*cmd):
        subprocess.run(cmd, check=True, cwd=directory)
    run(sys.executable, ROOT/'build_user.py')
    compile_program(ROOT/'native/probe.c',directory/'probe.apn')
    code=(directory/'a1_user.bin').read_bytes()
    probe=(directory/'probe.apn').read_bytes()
    run(zig, 'cc', '-target', 'x86_64-windows-gnu', '-ffreestanding',
        '-fno-stack-protector', '-mno-red-zone', '-fno-builtin', '-O2',
        '-DA1_USER_HASH='+sha256(code+probe).hexdigest(),
        '-DEXPECTED='+str(min(cores,8)), '-c', ROOT/'test_smp.c', '-o', 'test.obj')
    run(zig, 'lld-link', '/entry:boot', '/subsystem:efi_application',
        '/nodefaultlib', '/out:test.efi', 'test.obj')
    efi=(directory/'test.efi').read_bytes()
    assert code in efi and probe in efi
    (directory/'test.img').write_bytes(make_image({'EFI/BOOT/BOOTX64.EFI': efi}))


if __name__=='__main__':
    for cores in map(int,sys.argv[1:] or (1,2,4,8)):
        with tempfile.TemporaryDirectory(prefix='apertum-smp-') as tmp:
            directory=Path(tmp)
            build(directory,cores)
            boot(directory,'max',f'PASS SMP {min(cores,8)} ',smp=cores)
