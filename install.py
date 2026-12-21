"""Offline installer and updater for a dedicated VirtualBox VM."""
import sys,subprocess,tempfile
from pathlib import Path
from disk import expand,format_disk,upgrade,DATA,uuid4
tool=Path(r'C:\Program Files\Oracle\VirtualBox\VBoxManage.exe')
def run(*a):
    return subprocess.check_output([str(tool),*map(str,a)],encoding='utf8')
def inspect(vm):
    lines=run('showvminfo',vm,'--machinereadable').splitlines()
    return {k.strip('"'):v.strip('"').replace('\\\\','\\') for k,v in (l.split('=',1) for l in lines if '=' in l)}
def install(vm,initial=False,paths=(),import_only=False):
    cfg=inspect(vm)
    vm=cfg['UUID']
    if cfg['VMState']!='poweroff':
        raise RuntimeError('Shut down the guest before updating. Saved state cannot be upgraded.')
    folder=Path(cfg['CfgFile']).parent
    esp=None if import_only else Path('esp.img').read_bytes()
    target=folder/('Horizon-'+uuid4().hex[:12]+'.vdi')
    def attach(path):
        run('storageattach',vm,'--storagectl','IDE','--port',0,'--device',0,'--type','hdd','--medium',path)
    if initial:
        if cfg.get('IDE-0-0','none')!='none' or any(k.startswith('storagecontrollername') and 'IDE'==v for k,v in cfg.items()):
            raise RuntimeError('Initial install requires an unused IDE controller slot')
        if any(v.lower().endswith(('.vdi','.vmdk','.vhd','.hdd')) for v in cfg.values()):
            raise RuntimeError('Refusing to install on a VM with another disk')
        raw=format_disk()
    else:
        old=Path(cfg['IDE-0-0'])
        if old.parent!=folder or not old.match('Horizon-*.vdi'):
            raise RuntimeError('Not a managed Horizon disk')
        with tempfile.TemporaryDirectory(dir='.') as tmp:
            snapshot=Path(tmp).resolve()/'current.raw'
            run('clonemedium','disk',old,snapshot,'--format','RAW')
            raw=bytearray(snapshot.read_bytes())
        print('Rollback VDI:',old)
    if import_only and len(raw)==64*1024**2:
        raise RuntimeError("Update to Horizon 0.6.0 before importing")
    raw=expand(raw)
    before=memoryview(raw)[DATA*512:].tobytes()
    upgrade(raw,esp if esp is not None else raw[2048*512:10240*512])
    if memoryview(raw)[DATA*512:]!=before: raise RuntimeError('Data partition changed')
    del before
    if paths:
        from inbox import stage
        stage(raw,paths)
    with tempfile.TemporaryDirectory(dir='.') as tmp:
        img=Path(tmp).resolve()/'new.raw'
        img.write_bytes(raw)
        run('convertfromraw',img,target,'--format','VDI')
        check=img.with_name('verify.raw')
        run('clonemedium','disk',target,check,'--format','RAW')
        if check.read_bytes()!=raw: raise RuntimeError('Conversion mismatch')
    if inspect(vm)['VMState']!='poweroff': raise RuntimeError('VM state changed')
    if initial:
        run('storagectl',vm,'--name','IDE','--add','ide','--controller','PIIX4')
    try:
        attach(target)
        if Path(inspect(vm)['IDE-0-0'])!=target: raise RuntimeError('Attach failed')
    except Exception:
        if not initial: attach(old)
        raise
    run('modifyvm',vm,'--boot1','disk','--boot2','none','--boot3','none','--boot4','none')
    if initial and cfg.get('SATA-0-0','').lower().endswith('.iso'):
        run('storageattach',vm,'--storagectl','SATA','--port',0,'--device',0,'--type','dvddrive','--medium','emptydrive')
    print('Verified disk:',target)
if __name__=='__main__':
    if len(sys.argv)<3 or sys.argv[1] not in ('install','update','import') or (sys.argv[1]=='import' and len(sys.argv)<4):
        sys.exit('Usage: python install.py install|update|import VM_UUID [files...]')
    install(sys.argv[2],sys.argv[1]=='install',sys.argv[3:],sys.argv[1]=='import')
