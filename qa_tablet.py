#!/usr/bin/env python3
"""i440fx PIIX3 UHCI HID tablet test. No network or disks. Requires qa_devices.py."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess as sp
import tempfile
import time

from PIL import ImageChops
from qa_devices import Monitor, ocr, require


def abs_move(vm, screen, x, y):
    vm.exec("input-send-event", events=[
        {"type": "abs", "data": {"axis": "x", "value": round(32767*x/(screen.width-1))}},
        {"type": "abs", "data": {"axis": "y", "value": round(32767*y/(screen.height-1))}}
    ])
    time.sleep(0.35)


def changed(left, right, box):
    diff = ImageChops.difference(left.crop(box), right.crop(box)).convert("L")
    return sum(diff.histogram()[25:])


def run(vm, args):
    if not args.live:
        deadline = time.monotonic() + 60
        while time.monotonic() < deadline:
            time.sleep(0.6)
            vm.capture().save(args.out/"boot.png")
            if "1024" in ocr(args.out/"boot.png"):
                break
        else:
            raise RuntimeError("No setup boot menu after 60s")
        vm.key("4" if args.safe else "2")
        vm.key("ret")
    deadline = time.monotonic() + 60
    while time.monotonic() < deadline:
        time.sleep(0.5)
        image = vm.capture()
        if image.size[0] >= 1024 and image.getcolors(1024) is None:
            break
    else:
        raise RuntimeError("Desktop did not start")
    time.sleep(1.25)
    pointers = vm.exec("query-mice")
    absolute = any(p["absolute"] and p["current"] for p in pointers)
    require(absolute != args.safe, f"Unexpected active pointer: {pointers}")
    before = vm.capture()
    before.save(args.out/"desktop.png")
    if args.safe:
        return {"safe_mode": True, "pointers": pointers}
    # Always send absolute coordinates. No relative input and no shortcuts.
    abs_move(vm, before, 38, 19)
    vm.click()
    after = vm.capture()
    after.save(args.out/"menu.png")
    box = (45, 170, 390, 600)
    require(changed(before, after, box)>40000, "Menu did not open")
    vm.click()
    closed = vm.capture()
    require(changed(before, closed, box)<3000, "Menu did not close")
    # Drag the title bar toward the left edge.
    x, y = before.width//2, (before.height-420)//2+8
    abs_move(vm, before, x, y)
    vm.exec("input-send-event", events=[{"type":"btn","data":{"button":"left","down":True}}])
    time.sleep(0.3)
    abs_move(vm, before, x-70, y+45)
    vm.exec("input-send-event", events=[{"type":"btn","data":{"button":"left","down":False}}])
    time.sleep(0.5)
    dragged = vm.capture()
    dragged.save(args.out/"drag.png")
    edge = (x+350, y+70, x+390, y+300)
    require(changed(closed, dragged, edge)>6500, "Files window did not move")
    return {"safe_mode": False, "pointers": pointers, "menu": "open/close", "drag": "ok"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso", type=Path, nargs="?", default=Path(__file__).with_name(
        "ApertumOS-0.7.0.3-prev-Setup-x86_64.iso"))
    parser.add_argument("--out", type=Path, default=Path("evidence-tablet"))
    parser.add_argument("--port", choices=("1", "2"), default="1")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--live", action="store_true", help="use ISO without menu")
    mode.add_argument("--safe", action="store_true", help="expect PS/2 only in safe mode")
    args = parser.parse_args()
    args.out.mkdir(exist_ok=True, parents=True)
    iso_hash = hashlib.sha256(args.iso.read_bytes()).hexdigest()
    fw = Path(os.environ.get("OVMF", "/usr/share/OVMF"))
    code = os.environ.get("OVMF_CODE", fw/"OVMF_CODE_4M.fd")
    with tempfile.TemporaryDirectory() as work:
        shutil.copyfile(os.environ.get("OVMF_VARS", fw/"OVMF_VARS_4M.fd"), Path(work)/"vars.fd")
        cmd = ["qemu-system-x86_64", "-machine", "pc,accel=tcg", "-cpu", "max",
               "-m", "2048", "-smp", "2", "-display", "none", "-vga", "std",
               "-qmp", "stdio", "-nic", "none",
               "-drive", f"if=pflash,readonly=on,format=raw,file={code}",
               "-drive", "if=pflash,format=raw,file=vars.fd", "-cdrom", str(args.iso.resolve()),
               "-boot", "d", "-device", "piix3-usb-uhci,id=u",
               "-device", f"usb-tablet,bus=u.0,port={args.port}"]
        p = sp.Popen(cmd, stdin=sp.PIPE, stdout=sp.PIPE, cwd=work, text=True)
        try:
            vm = Monitor(p, Path(work))
            result = run(vm, args)
            vm.exec("quit")
            p.wait(timeout=10)
        finally:
            if p.poll() is None:
                p.kill()
                p.wait()
    require(iso_hash == hashlib.sha256(args.iso.read_bytes()).hexdigest(), "ISO changed during test")
    result.update(sha256=iso_hash, port=args.port)
    (args.out/"tablet.json").write_text(json.dumps(result, indent=2)+"\n")
    print("PASS", result)


if __name__ == "__main__":
    main()
