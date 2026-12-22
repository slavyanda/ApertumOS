"""Start the preview without a hard disk, host folders, or a network adapter."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess as sp
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso", nargs="?", type=Path, default=Path(__file__).with_name(
        "ApertumOS-0.7.0.3-prev-Setup-x86_64.iso"))
    parser.add_argument("--tablet", action="store_true", help="i440fx with one PIIX3 USB tablet")
    parser.add_argument("--smoke", action="store_true", help="headless boot check (needs Pillow + Tesseract)")
    opts = parser.parse_args()
    fw = Path(os.getenv("OVMF", "/usr/share/OVMF"))
    code = Path(os.getenv("OVMF_CODE", fw/"OVMF_CODE_4M.fd"))
    nvram = Path(os.getenv("OVMF_VARS", fw/"OVMF_VARS_4M.fd"))
    qemu = shutil.which("qemu-system-x86_64")
    if not qemu:
        parser.error("qemu-system-x86_64 is required on PATH")
    for path in [opts.iso, code, nvram]:
        if not path.is_file():
            parser.error(f"Missing file {path}. Specify the ISO path and check OVMF_CODE and OVMF_VARS.")
    with tempfile.TemporaryDirectory() as work:
        root = Path(work)
        shutil.copyfile(nvram, root/"vars.fd")
        cmd = [qemu, "-name", "ApertumOS Live", "-machine", "pc" if opts.tablet else "q35",
               "-accel", "tcg", "-cpu", "max", "-smp", "2", "-m", "2048", "-vga", "std",
               "-nic", "none", "-drive", f"if=pflash,readonly=on,format=raw,file={str(code.resolve()).replace(',', ',,')}",
               "-drive", "if=pflash,format=raw,file=vars.fd", "-boot", "d", "-cdrom", str(opts.iso.resolve())]
        if opts.tablet:
            cmd += ["-device", "piix3-usb-uhci,id=u", "-device", "usb-tablet,bus=u.0,port=1"]
        if not opts.smoke:
            print("Enter — Live. Ctrl+Alt+G — release the pointer in QEMU GTK.", flush=True)
            return sp.call(cmd, cwd=work)
        from qa_desktop import Desktop, digest
        print("ISO SHA256", digest(opts.iso))
        cmd += ["-display", "none", "-qmp", "stdio", "-serial", "none", "-monitor", "none"]
        with sp.Popen(cmd, stdin=sp.PIPE, stdout=sp.PIPE, text=True, cwd=work) as p:
            try:
                vm = Desktop(p, root, root)
                vm.start(3)
                vm.key("f4")
                vm.write("echo livecheck")
                vm.prompt("livecheck[\\s\\S]+livecheck", "terminal")
                vm.key("f9")
                vm.key("4")
                vm.key("ret")
                if p.wait(timeout=15):
                    raise RuntimeError("Unexpected QEMU exit")
                print("PASS Live boot, terminal, power off")
            finally:
                if p.poll() is None:
                    p.terminate()
                    p.wait(timeout=10)


if __name__ == "__main__":
    raise SystemExit(main())
