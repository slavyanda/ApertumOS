"""Run only on self-created scratch files. QMP and offline AFS3 reader adapted
from ApertumOS 0.7.0.3-prev qa_install.py, adjusted for the PC container."""
import os,sys,contextlib,json,hashlib,time,struct,subprocess as sp,re,tempfile,zlib
from pathlib import Path
from PIL import Image
fw=Path(os.getenv('OVMF','/usr/share/OVMF'))
iso=Path('ApertumOS-0.7.9-UEFI-x86_64.iso').absolute()
def digest(path):return hashlib.sha256(Path(path).read_bytes()).hexdigest()
def read_file(path, name):
    """Independently verify and read a text file from the newest AFS3 generation."""
    with open(path, 'rb') as disk:
        slots = []
        for slot in (0, 1):
            disk.seek((4096 + 512 * slot) * 512)
            idx = bytearray(disk.read(421 * 512))
            magic, gen, *_, crc = struct.unpack_from('<8I', idx)
            struct.pack_into('<I', idx, 28, 0)
            if magic == 0x33534641 and zlib.crc32(idx) == crc:
                slots.append((gen, idx))
        if not slots:
            return None
        gen, idx = max(slots)
        parent = 768
        for part in ('home', 'guest', name):
            for i in range(768):
                key, folder, kind, n, bank, crc, flags = struct.unpack_from(
                    '<256s6I', idx, 512 + 280 * i)
                if (kind and not flags and folder == parent and
                        key.split(b'\0')[0] == part.encode('ascii')):
                    parent = i
                    break
            else:
                return None
        if kind != 1 or bank > 1 or n >= 131072:
            return None
        disk.seek((5120 + (parent * 2 + bank) * 256) * 512)
        data = disk.read(n)
        if zlib.crc32(data) == crc:
            return gen, data
    return None


class Machine:
    def __init__(self, process, root, evidence):
        self.p, self.root, self.evidence = process, root, evidence
        if 'QMP' not in self.read():
            raise RuntimeError('No QMP greeting')
        self.run('qmp_capabilities')

    def read(self):
        line = self.p.stdout.readline()
        if not line:
            raise RuntimeError(f'VM exited with code {self.p.poll()}')
        return json.loads(line)

    def run(self, cmd, **args):
        self.p.stdin.write(json.dumps({'execute': cmd, 'arguments': args}) + '\n')
        self.p.stdin.flush()
        while True:
            result = self.read()
            if 'error' in result:
                raise RuntimeError(result['error'])
            if 'return' in result:
                return result['return']

    def key(self, key):
        response = self.run('human-monitor-command',
                            **{'command-line': f'sendkey {key} 45'})
        if response:
            raise RuntimeError(response)
        time.sleep(0.15)

    def type_line(self, text):
        keys = {'.':'dot','-':'minus',' ': 'spc', '>': 'shift-dot', '|': 'shift-backslash', '/': 'slash'}
        for ch in text:
            self.key('shift-' + ch.lower() if ch.isupper() else keys.get(ch, ch))
        self.key('ret')

    def grab(self):
        path = self.root / 'screen.ppm'
        self.run('screendump', filename=str(path))
        return path

    def snapshot(self, tag):
        with Image.open(self.grab()) as im:
            im.save(self.evidence / f'{tag}.png')

    def prompt(self, pattern, tag, timeout=50):
        """Never type the confirmation while the blank-disk check is running."""
        last = ''
        end = time.monotonic() + timeout
        previous = None
        while time.monotonic() < end:
            path = self.grab()
            current = digest(path)
            if current != previous:
                previous = current
                last = sp.check_output(['tesseract', str(path), 'stdout', '-l', 'eng',
                                        '--psm', '6'], stderr=sp.DEVNULL, text=True,
                                       env=dict(os.environ, OMP_THREAD_LIMIT='1'))
                if re.search(pattern, last, re.I):
                    self.snapshot(tag)
                    print('screen', tag, flush=True)
                    return
            time.sleep(0.35)
        self.snapshot('failure-' + tag)
        raise TimeoutError(f'Missing {tag} prompt. Last OCR text {last!r}')

def blank(t):
 disk=t/'sata.raw'
 with disk.open('xb') as f:
  f.truncate(513<<20)
  f.seek(446)
  f.write(struct.pack('<B3sB3sII',0,bytes(3),239,bytes(3),2048,1048576))
  f.seek(510);f.write(b'\x55\xaa')
 sp.run(['mkfs.fat','-F','32','-n','APERTUM','--offset=2048',disk],check=True)
 return disk
@contextlib.contextmanager
def boot(t,out,disk=None,cd=True,tablet=False):
 v=t/'vars.fd'
 v.write_bytes((fw/'OVMF_VARS_4M.fd').read_bytes())
 cmd=['qemu-system-x86_64','-machine','q35','-cpu','max','-m','2048','-smp','2','-display','none','-vga','std','-nic','none','-qmp','stdio','-monitor','none','-serial','none','-drive',f'if=pflash,readonly=on,format=raw,file={fw}/OVMF_CODE_4M.fd','-drive',f'if=pflash,format=raw,file={v}']
 if disk:cmd+=['-drive',f'if=none,id=os,format={disk.suffix[1:]},file={disk}','-device','ide-hd,drive=os,bus=ide.0']
 if tablet=='q35':cmd+=['-usb','-device','usb-tablet']
 elif tablet:cmd+=['-device','qemu-xhci','-device','usb-tablet']
 if cd:cmd+=['-boot','d','-cdrom',iso]
 with sp.Popen(cmd,stdin=sp.PIPE,stdout=sp.PIPE,text=True) as p:
  try:yield Machine(p,t,out)
  finally:p.terminate();p.wait(timeout=10)
def test():
 print('ISO',digest(iso))
 out=Path('qa');out.mkdir(exist_ok=True)
 with tempfile.TemporaryDirectory() as td:
  t=Path(td);disk=blank(t)
  with boot(t,out,disk) as vm:
   vm.prompt('Live desktop|press one key','boot')
   vm.key('ret');vm.prompt('No unique writable','no-volume')
   vm.key('i');vm.prompt('Type INSTALL|uppercase','confirm')
   vm.type_line('INSTALL')
   vm.prompt('Installation verified|then use Boot','installed',150)
   vm.key('p');vm.p.wait(timeout=20)
  sp.run(['mcopy','-i',str(disk)+'@@1048576','::EFI/BOOT/BOOTX64.EFI',t/'system.efi'],check=True)
  assert (t/'system.efi').read_bytes()==Path('../build/PCSystem.EFI').read_bytes()
  print('PASS installed EFI matches current build')
  target=Path('ApertumOS-0.7.9-SATA.qcow2')
  sp.run(['qemu-img','convert','-c','-O','qcow2',disk,t/'seed.qcow2'],check=True)
  sp.run(['qemu-img','check',t/'seed.qcow2'],check=True)
  # Recreate test disk from exactly the image to be released.
  sp.run(['qemu-img','convert','-O','raw',t/'seed.qcow2',t/'check.raw'],check=True)
  disk=t/'check.raw'
  def fetch():
   sp.run(['mcopy','-o','-i',str(disk)+'@@1048576','::EFI/BOOT/AFS3.DAT',t/'afs'],check=True)
   return t/'afs'
  def turnoff(vm):
   vm.key('f9');vm.key('4');vm.key('ret')
   vm.p.wait(timeout=15)
  with boot(t,out,disk,False) as vm:
   time.sleep(12);vm.snapshot('disk');vm.key('right');vm.key('right');vm.key('right');vm.key('ctrl-c');vm.key('ctrl-v');time.sleep(1);vm.snapshot('copy-disk');vm.key('f4');time.sleep(1)
   vm.type_line('echo horizon > proof')
   vm.type_line('diskcheck')
   time.sleep(1);vm.snapshot('write')
   turnoff(vm)
  first=read_file(fetch(),'proof');print('Cold write',first)
  assert first and first[1]==b'horizon\n'
  assert read_file(t/'afs','copy-1-start.txt')[1]==read_file(t/'afs','start.txt')[1]
  print('PASS Finder copy written to disk')
  with boot(t,out,disk,False) as vm:
   time.sleep(11);vm.key('f4');time.sleep(1)
   vm.snapshot('terminal')
   vm.type_line('cat proof | sort > checked')
   vm.type_line('cat checked')
   vm.type_line('diskcheck')
   time.sleep(1);vm.snapshot('reread')
   turnoff(vm)
  second=read_file(fetch(),'checked');print('Cold read',second)
  assert second and second[1]==first[1] and second[0]>first[0]
  assert read_file(t/'afs','proof')[1]==first[1]
  assert not target.exists() or target.is_file() and not target.is_symlink()
  target.write_bytes((t/'seed.qcow2').read_bytes())
  print('PASS two cold boots, AFS3 CRC, pipeline',digest(target))
if __name__=='__main__':test()
