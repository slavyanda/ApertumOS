"""Offline RAW update. A previous full disk image is kept for rollback."""
import argparse, hashlib, os, shutil, tempfile
from pathlib import Path
from disk import upgrade, SECTORS, ESP
def valid(path):
    if path.is_symlink() or not path.is_file() or path.stat().st_size!=SECTORS*512:
        raise ValueError('Expected an offline 256 MiB regular Apertum RAW')
    data=bytearray(path.read_bytes())
    upgrade(data,data[ESP*512:(ESP+8192)*512])
def update(path,image=None):
    valid(path)
    backup=path.with_name(path.name+'.previous')
    if image is None:
        valid(backup)
    elif backup.exists() or backup.is_symlink():
        raise FileExistsError('Archive the existing .previous backup before updating')
    with tempfile.TemporaryDirectory(dir=path.parent) as temp:
        target=Path(temp)/'candidate'
        shutil.copy2(backup if image is None else path,target)
        if image is not None:
            valid(image)
            with image.open('rb') as src,target.open('r+b') as dst:
                src.seek(ESP*512)
                data=bytearray(src.read(8192*512))
                if data[3:11]!=b'APERTUM ' or data[510:512]!=b'\x55\xaa':
                    raise ValueError('Invalid EFI partition')
                dst.seek(ESP*512)
                dst.write(data)
                dst.flush()
                os.fsync(dst.fileno())
            valid(target)
            os.link(path,backup)
        else:
            os.link(path,path.with_name(path.name+'.before-rollback'))
        os.replace(target,path)
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('disk',type=Path)
    g=p.add_mutually_exclusive_group(required=True)
    g.add_argument('--from-image',type=Path)
    g.add_argument('--rollback',action='store_true')
    a=p.parse_args()
    update(a.disk,a.from_image)
