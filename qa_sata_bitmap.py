"""Cross-check a >64 KiB BMP across real AHCI DMA commands and a cold boot."""
import shutil
import sys
import tempfile
from pathlib import Path
from PIL import Image
from qa_apps import painting, launch, crop, expect
from qa_install import digest
from qa_video import boot, regs
from check_disk import verify


def run(evidence):
    print('RAW SHA256', digest('reference.raw'))
    with tempfile.TemporaryDirectory() as work:
        disk=Path(work)/'test.raw'
        shutil.copyfile('reference.raw',disk)
        with boot(disk,evidence/'first') as vm:
            vm.start(3)
            regs(vm)
            painting(vm)
        verify(disk,require_afs3=True)
        with Image.open(evidence/'first'/'paint-box.png') as frame:
            expected=crop(frame.convert('RGB'),412,277,464,248)
        # New process and new firmware variables. There is only one gallery photo.
        with boot(disk,evidence/'second') as vm:
            vm.start(2)
            regs(vm)
            u,v=launch(vm,8)
            vm.move(u+25,v+20)
            restored=crop(vm.shot('gallery'),u+56,v+51,464,248)
            expect(restored.tobytes()==expected.tobytes(),
                   'SATA0 cold boot 1280x720 to 1024x768: all 115072 BMP pixels match')
        verify(disk,require_afs3=True)


if __name__=='__main__':
    run(Path(sys.argv[1] if len(sys.argv)>1 else 'qa-sata-bitmap'))
