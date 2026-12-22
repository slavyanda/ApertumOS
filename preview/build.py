"""Opt-in PC profile. Stage the shared files, PC overlays and new UI outside Git."""
from pathlib import Path
import shutil, os, sys, json, subprocess as sp
sys.dont_write_bytecode=True
root=Path(__file__).resolve().parents[1]
os.chdir(root)
if '--desktop' not in sys.argv:
 sp.run([sys.executable,'pc/make.py'],check=True)
 raise SystemExit
sp.run(['sha256sum','-c','--quiet','preview/original.sha256'],check=True)
stage=Path(os.environ.get('APRT_OUT','../horizon79')).resolve()
if stage.exists() and not (stage/'.horizon79').is_file():raise SystemExit('Choose a new output directory')
stage.mkdir(exist_ok=True)
(stage/'.horizon79').touch()
build=stage/'build'
for pattern in ('*.h','LICENSE','*-LICENSE.txt','THIRD-PARTY-NOTICES.txt','UPSTREAM.md','SDK.md','upstream/freebsd/*.c','compat/**/*.h','.tls/bearssl.tar.gz'):
 for src in root.glob(pattern):
  if src.name in {'font.h','timer.h','ac97.h','bootui.h','vmbootui.h','setup.h','svga.h','webtext.h','browser.h'}:continue
  dest=build/src.relative_to(root)
  dest.parent.mkdir(exist_ok=True,parents=True)
  shutil.copyfile(src,dest)
for folder in ['build','input-test','usb-test','testharness']:
 shutil.copytree(root/'pc'/folder,stage/folder,dirs_exist_ok=True)
shutil.copyfile(build/'pcsetup.h',build/'legacy_pcsetup.h')
sys.path.insert(0,str(root))
import sdk
with (build/'examples.h').open('w') as examples:
 for name in ('counter','dice'):
  package=sdk.pack(json.loads(Path(name+'.json').read_text(encoding='utf-8-sig')))
  if package!=Path('dist/'+name+'.ospkg').read_bytes():raise RuntimeError('SDK mismatch')
  print('static B example_'+name+'[]={'+','.join(map(str,package))+'};',file=examples)
shutil.copyfile(build/'usb_files.h' ,build/'legacy_usb_files.h')
shutil.copyfile('include/aprt/drivers/tablet.h',build/'tablet.h')
shutil.copyfile('drivers/tablet/driver.h',build/'tablet_driver.h')
shutil.copytree('preview/ui' ,build,dirs_exist_ok=True)
os.chdir(build)
if '--tablet' in sys.argv:
 p=Path('usb_files.h')
 p.write_text('#define CONFIG_APRT_DRV_TABLET 1\n'+p.read_text())
# Include content ID in assembler input so an incremental compiler cannot
# reuse an old object for an unchanged .incbin path.
p=Path('pcbuild.py')
p.write_text("import hashlib\n"+p.read_text().replace("write_text('.section","write_text('# '+hashlib.sha256(Path('PCSystem.EFI').read_bytes()).hexdigest()+'\\n.section"))
for name in ['pack.py','pcsetup.h','PC-README.txt','shell.h','windows.h','desktop.h','control.h']:
 p=Path(name)
 p.write_text(p.read_text().replace('0.7.8','0.7.9').replace('0.7.7.1','0.7.9'))
for script in ('pcbuild.py','pack.py'):
 sp.run([sys.executable,script],check=True)
 if script=='pcbuild.py' and Path('PCSystem.EFI').read_bytes() not in Path('PCSetup.EFI').read_bytes():
  raise RuntimeError('Embedded PCSystem.EFI differs from the built system')
# Removable UEFI loader in a dedicated FAT16 El Torito image.
out=stage/'outputs'
media=stage/'cd'
media.mkdir(exist_ok=True)
def run(*args):sp.run(args,check=True)
esp=media/'EFI.IMG'
with esp.open('wb') as f:f.truncate(8<<20)
run('mkfs.fat','-F','16','-s','1','-n','HORIZON',esp)
run('mmd','-i',esp,'::EFI','::EFI/BOOT')
run('mcopy','-i',esp,'PCSetup.EFI','::EFI/BOOT/BOOTX64.EFI')
for f in ['LICENSE','FONT-LICENSE.txt','BearSSL-LICENSE.txt','THIRD-PARTY-NOTICES.txt']:
 shutil.copyfile(f,media/f)
shutil.copyfile(root/'preview/README.md',media/'README.md')
(media/'EFI/BOOT').mkdir(parents=True,exist_ok=True)
shutil.copyfile('PCSetup.EFI',media/'EFI/BOOT/BOOTX64.EFI')
run('xorriso' ,'-as','mkisofs','-R','-V','HORIZON079','-e','EFI.IMG','-no-emul-boot','-o',out/'ApertumOS-0.7.9-UEFI-x86_64.iso',media)
