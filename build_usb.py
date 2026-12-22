"""Build the x86-64 UEFI PC USB image on Windows or macOS."""
import argparse
import importlib.util
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile


PC_BRANCH = 'release/0.7.8-pc-usb'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--font', type=Path, default=os.environ.get('FONT', 'DejaVuSansMono.ttf'),
                        help='path to DejaVuSansMono.ttf (default: FONT or the working directory)')
    parser.add_argument('--ref', help='build a local PC USB Git ref without fetching')
    parser.add_argument('--output', type=Path, help='new directory for the image and ZIP files')
    args = parser.parse_args()

    if sys.version_info < (3, 12):
        parser.error('Python 3.12 or newer is required')
    if importlib.util.find_spec('PIL') is None:
        parser.error('install Pillow with: python -m pip install Pillow==13.0.0')
    for tool in ('git', 'clang'):
        if not shutil.which(tool):
            parser.error(f'{tool} must be on PATH')
    linker = shutil.which(os.environ.get('LLD_LINK', 'lld-link'))
    if not linker:
        parser.error('lld-link must be on PATH, or set LLD_LINK to its full path')
    font = args.font.expanduser().resolve()
    if not font.is_file():
        parser.error('pass the path to DejaVuSansMono.ttf with --font')

    root = Path(__file__).resolve().parent
    git = ['git', '-C', str(root)]
    ref = args.ref
    if ref is None:
        ref = f'refs/remotes/origin/{PC_BRANCH}'
        subprocess.run([*git, 'fetch', 'origin', f'refs/heads/{PC_BRANCH}:{ref}'], check=True)
    commit = subprocess.check_output(
        [*git, 'rev-parse', '--verify', '--end-of-options', f'{ref}^{{commit}}'], text=True
    ).strip()
    if subprocess.run([*git, 'cat-file', '-e', f'{commit}:pc/make.py'],
                      stderr=subprocess.DEVNULL).returncode:
        parser.error(f'{ref} does not contain the PC USB build (pc/make.py)')

    output = args.output or root / 'usb-build' / commit[:12]
    output = output.expanduser().absolute()
    if output.exists() or output.is_symlink():
        parser.error(f'output already exists: {output}')
    output.parent.mkdir(parents=True, exist_ok=True)
    print(f'Building PC USB from {ref} ({commit})', flush=True)

    # Stage beside the destination so all finished artifacts are published in one rename.
    with tempfile.TemporaryDirectory(prefix='.apertum-usb-', dir=output.parent) as tmp:
        source = Path(tmp) / 'source'
        archive = Path(tmp) / 'source.tar'
        subprocess.run([*git, 'archive', '--format=tar', '-o', str(archive), commit], check=True)
        with tarfile.open(archive) as tar:
            tar.extractall(source, filter='data')
        env = dict(os.environ, FONT=str(font), LLD_LINK=str(Path(linker).absolute()))
        subprocess.run([sys.executable, 'pc/make.py'], cwd=source, env=env, check=True)
        artifacts = source / 'pc' / 'outputs'
        if not any(artifacts.glob('*-USB-x64.img')) or not any(artifacts.glob('*-FAT32.zip')):
            raise RuntimeError('PC build did not produce both the USB image and the FAT32 ZIP')
        artifacts.rename(output)

    for path in sorted(output.iterdir()):
        print(path)


if __name__ == '__main__':
    try:
        main()
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        raise SystemExit(f'USB build failed: {error}') from None
