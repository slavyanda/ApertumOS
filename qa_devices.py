#!/usr/bin/env python3
"""Boot the setup ISO on an isolated LAN, verify DHCP, PS/2 and AC97.

Run with Python, Pillow, tesseract (eng), QEMU and OVMF. No OS disk or
microphone is attached. QEMU writes audio to a file only. The test does
not use an external DHCP server, route traffic or request Internet access.
"""
import argparse
import array
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess as sp
import sys
import tempfile
import time
import wave
from PIL import Image


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def dhcp(path):
    """Check that the same transaction actually crossed the E1000 in both directions."""
    types = []
    data = path.read_bytes()
    endian = "<" if data[:4] == b"\xd4\xc3\xb2\xa1" else ">"
    off = 24
    while off + 16 <= len(data):
        size = struct.unpack_from(endian + "I", data, off + 8)[0]
        off += 16
        frame = data[off:off+size]
        off += size
        if len(frame) < 282 or frame[12:14] != b"\x08\x00" or frame[23] != 17:
            continue
        udp = 14 + (frame[14] & 15) * 4
        ports = struct.unpack_from("!HH", frame, udp)
        if ports not in ((67, 68), (68, 67)):
            continue
        msg = frame[udp+8:]
        if msg[236:240] != b"\x63\x82\x53\x63":
            continue
        opts, i = {}, 240
        while i < len(msg):
            key = msg[i]
            i += 1
            if key == 255 or i >= len(msg):
                break
            if key == 0:
                continue
            n = msg[i]
            opts[key] = msg[i+1:i+1+n]
            i += n+1
        xid = msg[4:8]
        op = opts.get(53, b"")
        if op == b"\x01" and ports[0] == 68:
            transaction = xid
            types = [1]
        elif types and xid == transaction:
            if types == [1] and op == b"\x02" and ports[0] == 67:
                offered = msg[16:20]
                types.append(2)
            elif types == [1, 2] and op == b"\x03" and ports[0] == 68 and opts.get(50) == offered:
                types.append(3)
            elif types == [1, 2, 3] and op == b"\x05" and ports[0] == 67 and msg[16:20] == offered:
                return ".".join(map(str, offered))
    raise RuntimeError("Missing complete DHCP exchange")


def check_sound(path):
    with wave.open(str(path), "rb") as f:
        require((f.getnchannels(), f.getsampwidth(), f.getframerate()) == (2, 2, 48000),
                "Expected stereo signed 16-bit audio at 48 kHz")
        samples = array.array("h", f.readframes(f.getnframes()))
    if sys.byteorder != "little":
        samples.byteswap()
    pcm = samples[::2]
    require(pcm == samples[1::2], "Different left/right channels on test tone")
    # Split on silent gaps over 0.3 s. Check waveform at both gain settings.
    runs = []
    for i, v in enumerate(pcm):
        if abs(v) > 400:
            if not runs or i - runs[-1][1] > 14400:
                runs.append([i, i])
            runs[-1][1] = i
    require(len(runs) == 2, f"Expected two audible tones. Got {runs}")
    levels = []
    for start, end in runs:
        tone = pcm[start:end+1]
        require(12700 <= len(tone) <= 16500, f"Truncated tone: {len(tone)} samples")
        levels.append(max(tone))
        # Count upward crossings in the middle 100 ms of each 150 ms segment.
        for offset, hz in ((1200, 480), (8400, 640)):
            part = tone[offset:offset+4800]
            measured = sum(a <= 0 < b for a, b in zip(part, part[1:])) * 10
            require(abs(measured-hz) <= 20, f"Tone: {measured} Hz, expected {hz} Hz")
    require(0.42 < levels[1]/levels[0] < 0.63, f"Gain did not decrease as expected: {levels}")
    return levels


class Monitor:
    def __init__(self, process, directory):
        self.p, self.directory = process, directory
        require("QMP" in self.p.stdout.readline(), "QEMU failed to start, check qemu.log")
        self.exec("qmp_capabilities")

    def exec(self, command, **args):
        msg = {"execute": command, "arguments": args}
        print(json.dumps(msg), file=self.p.stdin, flush=True)
        for line in self.p.stdout:
            r = json.loads(line)
            if "return" in r:
                return r["return"]
            require("error" not in r, str(r))
        raise RuntimeError(f"QEMU exited during {command}")

    def key(self, name):
        self.exec("send-key", keys=[{"type": "qcode", "data": name}], **{"hold-time": 60})
        time.sleep(0.25)

    def capture(self):
        image = self.directory / "frame.ppm"
        self.exec("screendump", filename=str(image))
        with Image.open(image) as f:
            return f.copy()

    def move(self, x, y):
        # Keep each PS/2 packet well below the signed displacement limit.
        while x or y:
            dx = max(-95, min(x, 95))
            dy = max(-95, min(y, 95))
            self.exec("input-send-event", events=[
                {"type": "rel", "data": {"axis": "x", "value": dx}},
                {"type": "rel", "data": {"axis": "y", "value": dy}},
            ])
            x -= dx
            y -= dy
            time.sleep(0.065)

    def click(self):
        for state in (True, False):
            self.exec("input-send-event", events=[
                {"type": "btn", "data": {"button": "left", "down": state}}
            ])
            time.sleep(0.22)
        time.sleep(0.85)


def ocr(path):
    return sp.check_output(["tesseract", str(path), "stdout", "-l", "eng", "--psm", "6"],
                           text=True, stderr=sp.DEVNULL)


def exercise(vm, dest):
    deadline = time.monotonic() + 60
    while time.monotonic() < deadline:
        time.sleep(0.6)
        vm.capture().save(dest/"boot.png")
        if "1024" in ocr(dest/"boot.png"):
            break
    else:
        raise RuntimeError("No setup boot menu after 60s")
    vm.key("2")
    vm.key("ret")
    deadline = time.monotonic()+60
    while time.monotonic() < deadline:
        time.sleep(0.65)
        im = vm.capture()
        if im.size == (1024, 768) and im.getcolors(512) is None:
            break
    else:
        raise RuntimeError("No graphical desktop at 1024 x 768")
    time.sleep(2)
    vm.key("f4")
    for _ in range(3):
        for k in ("n", "e", "t", "ret"):
            vm.key(k)
        time.sleep(0.8)
        vm.capture().save(dest/"net.png")
        result = ocr(dest/"net.png")
        if "10.0.2.15" in result:
            break
    (dest/"net.txt").write_text(result)
    vm.key("f5")
    vm.key("3")
    vm.key("f11")
    time.sleep(1)
    vm.move(-1300, -900)
    vm.move(484, 399)
    vm.click()  # Play at 60%
    vm.capture().save(dest/"tone.png")
    vm.move(0, -42)
    vm.click()  # Volume slider: 100 of 320 pixels => 31%
    vm.capture().save(dest/"volume.png")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso", type=Path, nargs="?", default=Path(__file__).with_name(
        "ApertumOS-0.7.0.3-prev-Setup-x86_64.iso"))
    parser.add_argument("--out", type=Path, default=Path("evidence-devices"))
    parser.add_argument("--machine", choices=["q35", "pc"], default="q35")
    args = parser.parse_args()
    require(args.iso.is_file(), f"ISO file not found: {args.iso}")
    initial_hash = hashlib.sha256(args.iso.read_bytes()).hexdigest()
    fw = Path(os.environ.get("OVMF", "/usr/share/OVMF"))
    code = os.environ.get("OVMF_CODE", fw/"OVMF_CODE_4M.fd")
    args.out.mkdir(parents=True, exist_ok=True)
    dest = args.out.resolve()
    with tempfile.TemporaryDirectory() as work:
        shutil.copyfile(os.environ.get("OVMF_VARS", fw/"OVMF_VARS_4M.fd"), Path(work)/"vars.fd")
        cmd = ["qemu-system-x86_64", "-machine", args.machine+",accel=tcg", "-cpu", "max",
               "-m", "2048", "-smp", "2", "-display", "none", "-vga", "std", "-qmp", "stdio",
               "-drive", f"if=pflash,readonly=on,format=raw,file={code}",
               "-drive", "if=pflash,format=raw,file=vars.fd", "-cdrom", str(args.iso.resolve()),
               "-boot", "d", "-audiodev", "wav,id=snd,path=test.wav,out.frequency=48000",
               "-device", "AC97,audiodev=snd", "-netdev", "user,id=lan,restrict=on",
               "-device", "e1000,netdev=lan", "-object", "filter-dump,id=cap,netdev=lan,file=test.pcap"]
        with (dest/"qemu.log").open("w") as log:
            p = sp.Popen(cmd, stdin=sp.PIPE, stdout=sp.PIPE, stderr=log, cwd=work, text=True)
            try:
                vm = Monitor(p, Path(work))
                result = exercise(vm, dest)
                vm.exec("quit")
                p.wait(timeout=10)
            finally:
                if p.poll() is None:
                    p.kill()
                    p.wait()
        for filename in ("test.wav", "test.pcap"):
            shutil.copyfile(Path(work)/filename, dest/filename)
    levels = check_sound(dest/"test.wav")
    print(f"PASS PS/2 + AC97 · two 480/640 Hz tones · stereo 48 kHz · peaks {levels}")
    ip = dhcp(dest/"test.pcap")
    require(ip == "10.0.2.15" and ip in result,
            f"E1000 DHCP ACK for {ip}, no matching address on screen. Check net.png")
    print(f"PASS E1000 · DISCOVER/OFFER/REQUEST/ACK · guest reported {ip}")
    require(initial_hash == hashlib.sha256(args.iso.read_bytes()).hexdigest(), "ISO changed during test")
    report = {"iso": args.iso.name, "sha256": initial_hash,
              "machine": args.machine, "lan": "isolated", "dhcp": ip, "ac97_peaks": levels}
    (dest/"devices.json").write_text(json.dumps(report, indent=2)+"\n")


if __name__ == "__main__":
    main()
