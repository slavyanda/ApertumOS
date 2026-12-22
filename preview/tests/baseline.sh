#!/bin/sh
set -eu
sha256sum --quiet -c preview/original.sha256
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
# Run in a disposable tree. Never replace existing upstream build artefacts.
python3 - "$t" <<'PY'
from pathlib import Path
import sys, shutil
t=Path(sys.argv[1])
for line in Path('preview/original.sha256').read_text().splitlines():
 p=Path(line[66:])
 (t/p).parent.mkdir(exist_ok=True,parents=True)
 shutil.copyfile(p,t/p)
shutil.copytree('preview',t/'preview')
PY
cd "$t"
python3 pc/make.py
mv pc/outputs original
python3 preview/build.py
cmp original/ApertumOS-0.7.8-PC-USB-x64.img pc/outputs/ApertumOS-0.7.8-PC-USB-x64.img
echo 'PASS original 0.7.8 PC image byte-identical with profile disabled'
