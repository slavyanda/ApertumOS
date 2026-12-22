# ApertumOS Unix

## Build and test

- Work from the repository root. The tested host is Linux x86-64 with Python 3.12, the dependencies pinned in requirements.txt, DejaVu Sans Mono and xorriso. Follow README.md and INSTALL.md.
- Run `python3 build.py --setup` in a clean build directory. The build uses the verified source archive under .tls/ and regenerates the font and A1 samples. Put local test media outside dist/. The build overwrites reference.raw, disk-esp.img and the ISO in the working directory.
- Run `sh qa_host.sh`, `python3 run_live.py --smoke` and the relevant scenarios in TESTS.md. The QEMU tests need OVMF, Pillow and Tesseract. Use temporary disk files. Preserve the logs and screenshots of the published release under evidence/.
- For an SDK-only check run `python3 sdk.py counter.json dice.json spin.json fault.json`. Compare Counter and Dice byte for byte against dist/. The spin and fault samples exercise the scheduler and fault handling.
- The previous VirtualBox utilities use Windows paths and a managed VDI on IDE. The SATA setup and QCOW2 tests use QEMU and OVMF. Do not use the VDI tools on SATA images.

## Code boundaries

- `kernel.c` is the kernel's sole C translation unit: UEFI enters `boot()`, which calls `kernel()` after `ExitBootServices`. `desktop.h` pulls in subsystem implementations in include order; the headers share kernel state and are not compiled separately.
- For on-disk changes, check `fs.h` / `volume.h` against the host migration and export readers in `disk.py` / `export.py`. The 64 MiB AFS2-to-256 MiB AFS3 upgrade preserves valid generations. The host staging layout in `inbox.py` is consumed by `imports()` in `process.h` at guest startup.
- For A1 opcode or package-format changes, keep the assembler (`sdk.py`), guest validator/interpreter (`process.h`), and format reference (`SDK.md`) in sync. Built-in desktop windows share kernel code; A1 apps are interpreted and have their own PIDs.
