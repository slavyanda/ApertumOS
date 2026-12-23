# ApertumOS

## Build and smoke tests

- From the repo root, install `ziglang==0.15.2 Pillow==13.0.0` and run `python build.py PATH_TO_TTF` on Windows or macOS with Python 3.12+. The script uses the Zig binary inside the Python package. `--live` and `--setup` also need `pycdlib`.
- `build.py` generates `font.h`, `BOOTX64.EFI`, and `esp.img` and checks the bundled BearSSL 0.6 archive. Run `python disk.py` only for a blank `Horizon.raw`; the VirtualBox installer reads `esp.img` and builds its own disk.
- For a physical PC USB, `python build_usb.py --font PATH` stages the current Git commit. To build working-tree changes, run `pc/make.py` (see `pc/README.md`). The PC build overlays `pc/build/` on the shared headers and stays in UEFI Boot Services; the root kernel exits Boot Services and uses its own page tables, PS/2, VirtIO and xHCI drivers. The native disk build supports IDE, AHCI, NVMe and USB BOT. Build the blank 256 MiB reference.raw with `python build.py --setup "$FONT"`, then build Native 03 Live ISO and USB IMG with `python build.py --live "$FONT"`. See `docs/native-03.md`.
- For an SDK-only check on any host, run `python sdk.py counter.json` (use `python3` if needed). The assembler needs only the standard library and writes `<package-id>.ospkg` in the working directory. With unchanged sample sources, compare Counter and Dice byte-for-byte against `dist/`. `python sdk.py spin.json fault.json` builds the guest scheduler and fault-handling smoke cases; see `SDK.md`.
- The PC firmware harness runs with `python pc/make.py --test` on Linux x86-64 and macOS with x86-64 execution support. For the VM disk build use x86-64 VirtualBox EFI, Secure Boot off, PS/2 input, and IDE PIIX4 primary master. Network checks use NAT with Intel PRO/1000 MT Desktop (82540EM); HTTPS also needs RDRAND and the guest RTC set to Moscow time (UTC+3).
- The VM acceleration path needs the **VMSVGA** controller (not VBoxSVGA); `video` reports the backend. The graphical VM EFI menu's **Safe graphics** option is `4`. Host-only boot/FIFO check: `cc -std=c17 test_video.c -o video-test && ./video-test`.
- The VM scripts use the Windows `VBoxManage.exe` path in `install.py`. With the VM fully powered off, run `python install.py install VM_UUID counter.ospkg dice.ospkg` on a fresh EFI VM with no disk or IDE controller, or `python install.py update VM_UUID` for an existing managed disk. Update and import require a `Horizon-*.vdi` beside the VM config.
- `python install.py import VM_UUID file` stages a single batch without rebuilding. Boot the guest between imports so it consumes each batch. Use `python export.py VM_UUID backup.zip` with the VM off and a new ZIP path to check persisted data.
- For storage changes run the sanitizer tests, `python test_disk.py`, `python storage_test.py all` and `python mouse_test.py xhci-ide`. Only boot private copies of reference.raw. Keep the pristine reference for packaging.
- For input or memory changes run the host tests in `docs/independent-os.md`, build both Live targets, then run `python mouse_test.py all` with QEMU and OVMF. The VM also supports a single modern virtio-tablet-pci on bus 0.
- Publish a new version only after testing it, on a separate Git branch for that version. Keep main and earlier release artifacts unchanged.

## Code boundaries

- `kernel.c` is the kernel's sole C translation unit: UEFI enters `boot()`, which calls `kernel()` after `ExitBootServices`. `desktop.h` pulls in subsystem implementations in include order; the headers share kernel state and are not compiled separately.
- For on-disk changes, check `fs.h` / `volume.h` against the host migration and export readers in `disk.py` / `export.py`. The 64 MiB AFS2-to-256 MiB AFS3 upgrade preserves valid generations. The host staging layout in `inbox.py` is consumed by `imports()` in `process.h` at guest startup.
- For A1 opcode or package-format changes, keep the assembler (`sdk.py`), guest validator/interpreter (`process.h`), and format reference (`SDK.md`) in sync. Built-in desktop windows share kernel code; A1 apps are interpreted and have their own PIDs.
