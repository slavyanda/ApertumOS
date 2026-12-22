"""Automatic host sizing for a dedicated Apertum OS VirtualBox machine."""
import ctypes as ct
import os
from pathlib import Path
import subprocess
import sys
from install import inspect, tool

VM = 'Apertum OS'
MIB = 1024 * 1024
# Standard landscape firmware modes. Never request an arbitrary Windows timing.
MODES = [(3840,2160),(2560,1600),(2560,1440),(1920,1200),(1920,1080),
         (1680,1050),(1600,1200),(1600,900),(1440,900),(1366,768),
         (1360,768),(1280,1024),(1280,960),(1280,800),(1280,720),(1024,768)]

class Memory(ct.Structure):
    _fields_ = [('size',ct.c_uint32),('load',ct.c_uint32)] + [
        (name,ct.c_uint64) for name in ('total','free','swap','free_swap','virtual','free_virtual','reserved')]

def host():
    mem=Memory()
    mem.size=ct.sizeof(mem)
    if not ct.windll.kernel32.GlobalMemoryStatusEx(ct.byref(mem)):
        raise ct.WinError()
    screen=ct.windll.user32
    screen.SetProcessDPIAware()
    return (screen.GetSystemMetrics(0),screen.GetSystemMetrics(1),
            mem.total//MIB,mem.free//MIB,os.cpu_count() or 1)

def profile(width,height,total,free,threads):
    fits=[(w,h) for w,h in MODES if w<=width and h<=height]
    if not fits:
        return_mode=(1024,768)
    else:
        return_mode=max(fits,key=lambda m:(abs(m[0]*height-m[1]*width)*100<=2*m[1]*width,m[0]*m[1]))
    w,h=return_mode
    # Keep headroom on Windows. The current kernel runs only on the boot CPU.
    budget=min(total//4,free//3,4096)
    if free<1536:
        raise RuntimeError('Недостаточно свободной памяти для безопасного запуска ВМ.')
    ram=max(512,budget//256*256)
    kernel_cpu_limit=1
    cpus=min(kernel_cpu_limit,max(1,threads-1))
    vram=max(32,((w*h*4*4+16*MIB-1)//(16*MIB))*16)
    return w,h,cpus,ram,vram

def vbox(*args):
    return subprocess.check_output([str(tool),*map(str,args)],stderr=subprocess.STDOUT,
                                   encoding='utf-8',errors='replace',creationflags=subprocess.CREATE_NO_WINDOW)

def launch(vm=VM,configure_only=False):
    cfg=inspect(vm)
    vm=cfg['UUID']
    disk=Path(cfg.get('IDE-0-0',''))
    if cfg['name']!=VM or not disk.match('Horizon-*.vdi') or disk.parent!=Path(cfg['CfgFile']).parent:
        raise RuntimeError('Ожидалась выделенная ВМ Apertum OS с диском Horizon.')
    state=cfg['VMState']
    if state=='running':
        if not sys.stdout:
            ct.windll.user32.MessageBoxW(None,'Apertum OS уже запущена в VirtualBox.',VM,64)
        return 'Apertum OS уже запущена.'
    if state=='saved' and not configure_only:
        return vbox('startvm',vm,'--type','gui')
    if state!='poweroff':
        raise RuntimeError('Нельзя изменить ресурсы ВМ в состоянии '+state)
    w,h,cpu,ram,vram=profile(*host())
    graphics='vmsvga' if cfg.get('graphicscontroller')=='vmsvga' else 'vboxsvga'
    vbox('modifyvm',vm,'--cpus',cpu,'--memory',ram,'--vram',vram,
         '--graphicscontroller',graphics,'--firmware','efi64')
    vbox('setextradata',vm,'VBoxInternal2/EfiGraphicsResolution',f'{w}x{h}')
    status=f'{w}x{h}, {cpu} vCPU, {ram} MiB RAM, {vram} MiB VRAM'
    if not configure_only:
        vbox('startvm',vm,'--type','gui')
    return status

if __name__=='__main__':
    try:
        result=launch(configure_only='--configure-only' in sys.argv)
        if sys.stdout:
            print(result)
    except Exception as exc:
        if sys.stderr:
            raise
        ct.windll.user32.MessageBoxW(None,str(getattr(exc,'output',None) or exc),'Apertum OS',16)
        sys.exit(1)
