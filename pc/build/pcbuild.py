from compile import compile_efi, run
from pathlib import Path
compile_efi('PCSystem',[])
n=Path('PCSystem.EFI').stat().st_size
Path('pcimage.s').write_text('.section .rdata,"dr"\n.globl pcImage\npcImage:\n.incbin "PCSystem.EFI"\n')
run('clang','-target','x86_64-windows-gnu','-c','pcimage.s','-o','pcimage.obj')
compile_efi('PCSetup',['-DPC_SETUP','-DAPERTUM_LIVE','-DPC_BYTES='+str(n)],['pcimage.obj'])
print("PCSystem.EFI",n,"PCSetup.EFI",Path('PCSetup.EFI').stat().st_size)
