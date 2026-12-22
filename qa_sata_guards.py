#!/usr/bin/env python3
"""Read-only installer regression suite for ApertumOS, q35 and OVMF.

Run after building the Setup ISO. Needs QEMU, OVMF, Tesseract (eng) and Pillow.
Every emulated drive is a fresh, sparse file inside a new temporary directory.
No persistent drive argument and no affirmative install command are supported.
QEMU rejects a read-only ide-hd. Two separate tests use a read-only SATA ATAPI
drive and a read-only virtio-blk device. Neither simulates a read-only ATA HDD.
Use --host-policy for a separate C test of UEFI Media.ReadOnly on a mock SATA HDD.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
from contextlib import contextmanager
import json
import os
from pathlib import Path
import re
import shutil
import subprocess as sp
import tempfile
import time

from qa_install import CODE, VARS, ISO, Machine, digest

MIB = 1 << 20
SIZE = 256 * MIB
MARK = {'first': 0, 'middle': SIZE // 2, 'last': SIZE - 1, 'hidden-last': SIZE - 1}
CASES = (*MARK, 'port', 'small', 'large', 'readonly', 'readonly-blk', 'two', 'hidden-second', 'cancel', 'escape')
PROMPTS = {
    'nonempty': r'Installation\s+blocked',
    'ineligible': r'No\s+eligible\s+disk',
    'confirm': r'in\s+uppercase',
    'cancelled': r'Cancel+ed',
    'write': r'Installation\s+verified|Write\s+or\s+verification\s+failed',
}


def sample(path):
    stat = path.stat()
    state = {'size': stat.st_size, 'blocks': stat.st_blocks, 'mtime_ns': stat.st_mtime_ns}
    if stat.st_size <= SIZE:
        state['sha256'] = digest(path)
    return state


def prepare(root, case):
    size = {'small': 128 * MIB, 'large': 129 << 30, 'escape': 128 << 30}.get(case, SIZE)
    targets = []
    for n in range(2 if case in ('two', 'hidden-second') else 1):
        path = root / f'disk{n}.raw'
        with path.open('xb') as f:
            f.truncate(size)
            if case in MARK:
                f.seek(MARK[case])
                f.write(b'\x5a')
        targets.append(path)
    return targets


@contextmanager
def boot(root, evidence, case, iso, disks):
    shutil.copyfile(VARS, root / 'vars.fd')
    # OVMF may connect only boot-listed devices. Include every test target
    # after the boot CD to prove it is actually inspected by the installer.
    cmd = ['qemu-system-x86_64', '-machine', 'q35,accel=tcg', '-cpu', 'max',
           '-m', '1536', '-display', 'none', '-vga', 'std', '-nic', 'none',
           '-qmp', 'stdio', '-monitor', 'none', '-serial', 'none',
           '-drive', f'if=pflash,readonly=on,format=raw,file={CODE.resolve()}',
           '-drive', 'if=pflash,format=raw,file=vars.fd',
           '-drive', f'if=none,id=bootiso,media=cdrom,format=raw,readonly=on,file={iso}',
           '-device', 'ide-cd,drive=bootiso,bus=ide.2,bootindex=1']
    for i, disk in enumerate(disks):
        port = 1 if case == 'port' else i
        ro = case in ('readonly', 'readonly-blk')
        dev = f'ide-hd,bus=ide.{port}'
        if case == 'readonly':
            dev = 'ide-cd,bus=ide.0'
        elif case == 'readonly-blk':
            dev = 'virtio-blk-pci'
        # On some OVMF versions disks not listed in the boot order require
        # ConnectController. We must not miss the hidden target or extra disk.
        hidden = case == 'hidden-last' or (case == 'hidden-second' and i == 1)
        priority = '' if hidden else f',bootindex={2+i}'
        cmd += ['-drive', f'if=none,id=d{i},file={disk.name},format=raw,readonly={"on" if ro else "off"}',
                '-device', f'{dev},drive=d{i}{priority}']
    with (evidence / 'qemu.log').open('w') as err:
        with sp.Popen(cmd, cwd=root, stdin=sp.PIPE, stdout=sp.PIPE, stderr=err, text=True) as p:
            try:
                vm = Machine(p, root, evidence)
                qmp = vm.run('query-block')
                (evidence / 'layout.json').write_text(json.dumps([
                    {'id': q['device'], 'ro': q['inserted']['ro'],
                     'bytes': q['inserted']['image']['virtual-size']}
                    for q in qmp if 'inserted' in q and q['device'].startswith('d')
                ], indent=2) + '\n')
                for i, path in enumerate(disks):
                    block = next(q['inserted'] for q in qmp if q['device'] == f'd{i}')
                    if (block['ro'] != (case in ('readonly', 'readonly-blk')) or
                            block['image']['virtual-size'] != path.stat().st_size):
                        raise RuntimeError('Unexpected guest drive configuration')
                yield vm
            finally:
                if p.poll() is None:
                    try:
                        p.stdin.write('{"execute":"quit"}\n')
                        p.stdin.flush()
                    except BrokenPipeError:
                        pass
                    try:
                        p.wait(timeout=8)
                    except sp.TimeoutExpired:
                        p.kill()
                        p.wait()


def expect(vm, goal, timeout=240):
    """Abort upon an unexpected prompt. Never type through a scan in progress."""
    end = time.monotonic() + timeout
    previous = None
    while time.monotonic() < end:
        path = vm.grab()
        current = digest(path)
        if current != previous:
            previous = current
            text = sp.check_output(['tesseract', str(path), 'stdout', '-l', 'eng', '--psm', '6'],
                                   stderr=sp.DEVNULL, text=True, timeout=15,
                                   env=dict(os.environ, OMP_THREAD_LIMIT='1'))
            (vm.evidence / f'{goal}.txt').write_text(text)
            keys = {k for k, regex in PROMPTS.items() if re.search(regex, text, re.I)}
            # After cancellation, the old confirmation line can remain visible.
            if goal == 'cancelled' and vm.evidence.name == 'cancel':
                keys.discard('confirm')
            if keys == {goal}:
                vm.snapshot(goal)
                return
            if keys:
                vm.snapshot('unexpected')
                raise RuntimeError(f'Expected {goal}, got {sorted(keys)}: {text!r}')
        time.sleep(0.35)
    vm.snapshot('timeout')
    raise TimeoutError(f'No {goal} prompt. Inspect {vm.evidence}')


def test(case, evidence, iso, sha):
    dest = evidence / case
    dest.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(prefix='apertum-guard-') as tmp:
        root = Path(tmp)
        disks = prepare(root, case)
        before = [sample(d) for d in disks]
        goal = 'nonempty' if case in MARK else 'confirm' if case == 'cancel' else 'ineligible'
        report = {'case': case, 'iso_sha256': sha, 'before': before, 'ok': False,
                  'omitted_from_boot_order': {'hidden-second': [1], 'hidden-last': [0]}.get(case, [])}
        try:
            with boot(root, dest, case, iso, disks) as vm:
                vm.prompt(r'Safe graphics|Boot diagnostics', 'boot', 70)
                vm.key('i')
                if case == 'escape':
                    vm.prompt(r'Checking every sector|Esc cancels|Checked .* MiB|No eligible disk', 'scan', 55)
                    vm.key('esc')
                    expect(vm, 'cancelled', 25)
                else:
                    expect(vm, goal)
                if case == 'cancel':
                    vm.key('i')  # The first lowercase letter must already cancel.
                    expect(vm, 'cancelled', 20)
        finally:
            after = [sample(d) for d in disks]
            report.update(after=after, unchanged=before == after)
            (dest / 'guard.json').write_text(json.dumps(report, indent=2)+'\n')
        if before != after:
            raise RuntimeError(f'Guest changed {case} disk(s) during guard check')
        if digest(iso) != sha:
            raise RuntimeError('Setup ISO changed during the test')
        report['ok'] = True
        (dest / 'guard.json').write_text(json.dumps(report, indent=2)+'\n')
        check = 'sparse size, blocks and mtime' if case in ('large', 'escape') else 'SHA-256 and metadata'
        print(f'PASS {case}: {check} unchanged', flush=True)
        return report



def host_policy():
    # Build the actual installer eligibility function against synthetic media.
    # No disk operations are allowed. A callback invocation aborts the check.
    test_c = r'''
#include <stdint.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <assert.h>
typedef uint8_t B;
typedef uint32_t U;
typedef uint64_t L;
typedef L (*Fn)(void *, ...);
static U dword(B *p) {U v; memcpy(&v,p,4); return v;}
static L qword(B *p) {L v; memcpy(&v,p,8); return v;}
static U pciRead(U a) {return a==0x8000fa00 ? 0x29228086 : 0x01060100;}
#include "storage.h"
static Fn services[40],keys[2];
static void say16(const void *p){abort();}
static int key16(void){abort();}
static U checksum(void *p,U n){abort();}
static void resetSystem(int a,int b,int c,int d){abort();}
#define SAY(s) abort()
#define CHUNKS 0
#include "setup.h"
const B payload[1]={0};
static L forbid(void *p, ...){abort();}
static Media m={.present=1,.size=512,.align=8,.last=AOS_BLOCKS-1};
static Block block={.media=&m,.read=forbid,.write=forbid,.flush=forbid};
static B path[]={1,1,6,0,2,31,3,18,10,0,0,0,255,255,0,0,127,255,4,0};
static void *handles[]={&block};
static L locate(void *p, ...){
  va_list a; va_start(a,p); (void)va_arg(a,U*); (void)va_arg(a,int);
  *va_arg(a,L*)=1; *va_arg(a,void***)=handles; va_end(a);
  return 0;
}
static L get(void *p, ...){
  va_list a; va_start(a,p);
  if(va_arg(a,U*)==pathGuid) *va_arg(a,B**)=path;
  else *va_arg(a,Block**)=&block;
  va_end(a); return 0;
}
static L release(void *p, ...){return 0;}
int main(void){
  services[39]=locate; services[19]=get; services[9]=release;
  Destination d;
  assert(target(&d) && d.kind==DISK_SATA && d.blocks==AOS_BLOCKS);
  m.ro=1; assert(!target(&d));
  m.ro=0; m.last=AOS_BLOCKS-2; assert(!target(&d));
  m.last=SATA_LIMIT-1; assert(target(&d) && d.blocks==SATA_LIMIT);
  m.last=SATA_LIMIT; assert(!target(&d));
  m.last=AOS_BLOCKS-1; m.size=4096; assert(!target(&d));
  m.size=512; m.logical=1; assert(!target(&d));
  m.logical=0; m.align=8192; assert(!target(&d));
  m.align=8; path[10]=1; assert(!target(&d));
}
'''
    with tempfile.TemporaryDirectory(prefix='apertum-host-guard-') as tmp:
        exe = Path(tmp) / 'policy'
        sp.run([os.environ.get('CC', 'cc'), '-std=c11', '-O2', '-I',
                str(Path(__file__).resolve().parent), '-x', 'c', '-', '-o', str(exe)],
               text=True, input=test_c, cwd=tmp, check=True)
        sp.run([exe], cwd=tmp, check=True)
    print('PASS host policy: ReadOnly, exact capacity boundaries, block size, '
          'partition, alignment and port (synthetic UEFI, no QEMU)', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--iso', type=Path, default=Path(__file__).with_name(ISO))
    parser.add_argument('--evidence', type=Path, default=Path('qa-sata-guards'))
    parser.add_argument('--case', choices=CASES, action='append', help='Repeat for a subset')
    parser.add_argument('--jobs', choices=range(1, 5), type=int, default=1)
    parser.add_argument('--host-policy', action='store_true',
                        help='Run only C eligibility tests with simulated UEFI, no VM needed')
    args = parser.parse_args()
    if args.host_policy:
        return host_policy()
    iso = args.iso.resolve(strict=True)
    if not iso.is_file():
        parser.error('A regular Setup ISO file is required')
    sha = digest(iso)
    print('ISO SHA256', sha, flush=True)
    evidence = args.evidence.resolve()
    cases = list(dict.fromkeys(args.case or CASES))
    results = {}
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        running = {pool.submit(test, case, evidence, iso, sha): case for case in cases}
        for task in as_completed(running):
            case = running[task]
            try:
                results[case] = task.result()
            except Exception as exc:
                print(f'FAIL {case}: {exc}', flush=True)
                results[case] = {'ok': False, 'error': str(exc)}
    (evidence / 'results.json').write_text(json.dumps(results, indent=2, sort_keys=True)+'\n')
    if not all(r['ok'] for r in results.values()):
        raise SystemExit(1)


if __name__ == '__main__':
    main()
