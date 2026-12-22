# ApertumOS Horizon 0.7.8 PC Preview

Modified 2026-12-22. This is an independent port of
https://github.com/slavyanda/ApertumOS/tree/f9a9403c5f8ef7c679046754f80eed2255e1e508
for personal computers running x86-64 UEFI. The source is licensed under the GNU AGPLv3.
See LICENSE, THIRD-PARTY-NOTICES.txt, BearSSL-LICENSE.txt and FONT-LICENSE.txt.

Extract the whole source archive including the hidden .tls directory.
Use Python 3.12+, Clang with the x86_64-windows-gnu target and lld-link with its
/lib driver. The tested build used Apple Clang 21 and LLD 21.1.8 on macOS arm64.
The pre-generated font.h is included. To regenerate it remove it, install
Pillow 13.0.0 and set FONT to the path of DejaVuSansMono.ttf.
The pinned BearSSL 0.6 source archive is included and checked by compile.py.

From the build directory run

    python3 pcbuild.py
    python3 pack.py

If needed set LLD_LINK to the full path to lld-link.
PCSystem.EFI runs the installed desktop. PCSetup.EFI contains the installer,
the installed EFI program and a Live desktop. pack.py creates a USB image and
an alternative FAT32 folder ZIP in ../outputs. It only writes ordinary files.
Use pcbuild.py for this edition. compile.py includes the adapted font
generator and the original BearSSL compiler options.

On a macOS machine supporting x86-64 execution the optional in-memory
test fixture can be built and run from the directory above build with

    clang -arch x86_64 -O2 testharness/pctest.c -o testharness/pctest
    python3 testharness/usbtest.py outputs/ApertumOS-0.7.8-PC-USB-x64.img

The fixture uses mock firmware protocols and memory-backed volumes.
Run it only on locally built, trusted EFI files. It is not a VM or sandbox.

PC changes in kernel.c, pcsetup.h, pcmain.h, pcinput.h, e1000.h, volume.h,
desktop.h and windows.h keep Boot Services active. The install target is an
existing firmware-accessible filesystem labelled APERTUM without an EFI
directory. This port uses filesystem calls only. No partition editor,
raw disk writes, UEFI variable changes or controller reconfiguration.
AFS3 sectors after BASE map into one file. The Live desktop keeps documents
in RAM. PCI, AC97, e1000, PIC and PS/2 hardware initialisation is disabled.
The firmware provides input, graphics, time and power services.

USB support in 0.7.8

usb_hid.h implements boot keyboard and mouse reports on EFI_USB_IO_PROTOCOL.
A free interface is opened BY_DRIVER, without disconnecting firmware drivers.
The callback copies reports to a fixed ring and the desktop drains it.
usb_files.h selects an additional filesystem by USB device path. Its terminal
commands are usb, usb rescan, usb ls, usb get NAME and usb put NAME. Copying
uses EFI_FILE_PROTOCOL. Host-controller and storage transport drivers still
come from firmware. There is no native xHCI driver in this preview.

Run the input tests from the directory above build.

    clang -std=c11 -fsanitize=address,undefined usb-test/hid.c -o hid-test
    ./hid-test
    clang -std=c11 -fsanitize=address,undefined input-test/test.c -o input-test-bin
    ./input-test-bin
