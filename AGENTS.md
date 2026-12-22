# ApertumOS

## Build and smoke tests

- Run the build from the repo root on Windows x64 with Python 3.12: `python -m pip install ziglang==0.15.2 Pillow==13.0.0`, then `python build.py "C:\path\to\DejaVuSansMono.ttf"`. Omit the argument if Pillow can find `DejaVuSansMono.ttf`. Both build scripts look for `zig.exe` inside the Python package; a `zig` on `PATH` is not used.
- `build.py` generates `font.h`, `BOOTX64.EFI`, and `esp.img`; the first build downloads and verifies BearSSL 0.6 into `.tls/`. Run `python disk.py` afterward only if you need a blank `Horizon.raw`. The VirtualBox installer reads `esp.img` and builds its own disk.
- For a physical PC USB image, use `python build_usb.py --font PATH` on Windows or macOS. It builds the PC USB release branch in a staging directory; `main`'s IDE/PS2 VM image is a separate build.
- For an SDK-only check on any host, run `python sdk.py counter.json` (use `python3` if needed). The assembler needs only the standard library and writes `<package-id>.ospkg` in the working directory. With unchanged sample sources, compare Counter and Dice byte-for-byte against `dist/`. `python sdk.py spin.json fault.json` builds the guest scheduler and fault-handling smoke cases; see `SDK.md`.
- There is no automated guest test suite. For runtime checks use an x86-64 VirtualBox guest with EFI, Secure Boot disabled, PS/2 input, and the disk on IDE PIIX4 primary master (no ISO). For network checks use NAT with Intel PRO/1000 MT Desktop (82540EM); HTTPS also needs RDRAND and the guest RTC set to Moscow time (UTC+3).
- The live VMSVGA path requires the **VMSVGA** controller (not VBoxSVGA); `video` reports the backend. Select **Safe graphics** with `2` in the EFI menu to bypass acceleration without changing the configured resolution. Host-only boot/FIFO check: `cc -std=c17 test_video.c -o video-test && ./video-test`.
- The VM scripts use the Windows `VBoxManage.exe` path in `install.py`. With the VM fully powered off, run `python install.py install VM_UUID counter.ospkg dice.ospkg` on a fresh EFI VM with no disk or IDE controller, or `python install.py update VM_UUID` for an existing managed disk. Update and import require a `Horizon-*.vdi` beside the VM config.
- `python install.py import VM_UUID file` stages a single batch without rebuilding. Boot the guest between imports so it consumes each batch. Use `python export.py VM_UUID backup.zip` with the VM off and a new ZIP path to check persisted data.

## Code boundaries

- `kernel.c` is the kernel's sole C translation unit: UEFI enters `boot()`, which calls `kernel()` after `ExitBootServices`. `desktop.h` pulls in subsystem implementations in include order; the headers share kernel state and are not compiled separately.
- For on-disk changes, check `fs.h` / `volume.h` against the host migration and export readers in `disk.py` / `export.py`. The 64 MiB AFS2-to-256 MiB AFS3 upgrade preserves valid generations. The host staging layout in `inbox.py` is consumed by `imports()` in `process.h` at guest startup.
- For A1 opcode or package-format changes, keep the assembler (`sdk.py`), guest validator/interpreter (`process.h`), and format reference (`SDK.md`) in sync. Built-in desktop windows share kernel code; A1 apps are interpreted and have their own PIDs.
