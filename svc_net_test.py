"""Apertum e1000 / VirtIO Net integration test. Only virtual DHCP, DNS and HTTP are reachable."""
import argparse
import os
from pathlib import Path
import select
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time

# QEMU guestfwd starts one copy for each connection, using stdio exclusively.
if __name__ == '__main__' and sys.argv[1:] == ['--http']:
    request = sys.stdin.buffer.readline(256)
    assert request in (b'GET / HTTP/1.1\r\n', b'GET /page HTTP/1.1\r\n')
    assert sys.stdin.buffer.readline(256) == b'Host: lab\r\n'
    while sys.stdin.buffer.readline(256) not in (b'\r\n', b''):
        pass
    page = request.startswith(b'GET /page ')
    body = (b'<title>private</title><h1>Isolated &amp; readable</h1>'
            b'<script>hidden</script><p>worker-complete</p>' if page else b'local-ok')
    kind = b'text/html' if page else b'text/plain'
    sys.stdout.buffer.write(b'HTTP/1.1 200 OK\r\nContent-Type: '+kind+b'\r\nContent-Length: '+
                            str(len(body)).encode()+b'\r\nConnection: close\r\n\r\n'+body)
    sys.exit(0)

from account_test import output
from ssd_test import capture, desktop, line, Monitor


def dns_response(frame):
    # Answer only the test name. This UDP datagram stays inside the socketpair.
    query = frame[42:]
    assert query[12:] == b'\x03lab\0\0\1\0\1'
    answer = (query[:2] + struct.pack('!HHHHH', 0x8180, 1, 1, 0, 0) + query[12:] +
              struct.pack('!HHHIH4s', 0xc00c, 1, 1, 60, 4, socket.inet_aton('10.0.2.4')))
    udp = frame[36:38] + frame[34:36] + struct.pack('!HH', len(answer)+8, 0) + answer
    ip = bytearray(frame[14:34])
    ip[12:20] = ip[16:20]+ip[12:16]
    struct.pack_into('!H', ip, 2, len(udp)+20)
    ip[10:12] = bytes(2)
    checksum = sum(struct.unpack('!10H', ip))
    while checksum >> 16:
        checksum = (checksum >> 16) + (checksum & 65535)
    struct.pack_into('!H', ip, 10, checksum ^ 65535)
    return frame[6:12] + frame[:6] + frame[12:14] + ip + udp


def relay(nic, lan, events):
    # QEMU socket netdev frames have a big-endian size prefix. The guest NIC
    # has no route to usernet except this allowlist. No host DNS or web access.
    while True:
        ready, _, _ = select.select([nic, lan], [], [])
        for src in ready:
            header = src.recv(4, socket.MSG_WAITALL)
            if not header:
                return
            size, = struct.unpack('!I', header)
            assert 14 <= size <= 65536
            frame = src.recv(size, socket.MSG_WAITALL)
            assert len(frame) == size
            dest = lan if src is nic else nic
            if src is nic:
                events.append('tx')
            if frame[12:14] == b'\x08\x00' and frame[14] == 0x45:
                ports = struct.unpack_from('!HH', frame, 34)
                if frame[23] == 17 and ports in ((68, 67), (67, 68)):
                    if src is nic and (ports != (68, 67) or frame[30:34] != bytes([255])*4):
                        continue
                    events.append('dhcp-tx' if src is nic else 'dhcp-rx')
                elif src is nic and frame[23] == 17 and ports[1] == 53:
                    if frame[54:] == b'\x04hold\0\0\1\0\1':
                        # Leave one lookup pending while stopping the HTTP client.
                        events.append('held')
                        continue
                    events.append('dns')
                    frame = dns_response(frame)
                    dest = nic
                elif frame[23] == 6:
                    if src is nic and (frame[30:34] != socket.inet_aton('10.0.2.4') or ports[1] != 80):
                        continue
                    if b'GET / HTTP/1.1' in frame:
                        events.append('get')
                else:
                    continue
            elif frame[12:14] != b'\x08\x06':
                continue
            dest.sendall(struct.pack('!I', len(frame)) + frame)


def get(q, host='lab'):
    q.keys(*'get http', 'shift-semicolon', 'slash', 'slash', *host, 'ret')


MODELS={'e1000':'82540EM','e1000-82544gc':'82544GC','e1000-82545em':'82545EM',
        'e1000e':'82574L','virtio':'VirtIO Net'}


def check_lease(q, events, start, adapter):
    # "net" prints a snapshot. Wait for the relay to see the DHCP reply
    # to this request before asking the guest to print its lease.
    deadline = time.monotonic() + 30
    while events[start:].count('dhcp-rx') < 2:
        if time.monotonic() >= deadline:
            raise AssertionError(('DHCP exchange timed out', events[start:]))
        time.sleep(.05)
    assert events[start:].count('dhcp-tx') >= 2, events[start:]
    line(q, 'net')
    output(q, 'Ready', 7)
    output(q, MODELS[adapter]+' / link up', 6)
    output(q, 'IPv4  10.0.2.15', 5)


def check(q, events, adapter):
    desktop(q)
    q.key_delay = .27
    check_lease(q, events, 0, adapter)
    print('PASS', adapter, 'DHCP address', flush=True)
    capture(q, 'network')
    line(q, 'svc stop net')
    line(q, 'svc list')
    output(q, 'net  stopped', 7)
    output(q, 'http  waiting', 6)
    count = len(events)
    line(q, 'net renew')
    output(q, 'Network disabled')
    get(q)
    output(q, 'HTTP disabled')
    assert len(events) == count, events
    line(q, 'svc start net')
    check_lease(q, events, count, adapter)
    print('PASS stop, disabled renewal and fresh DHCP exchange', flush=True)
    get(q)
    output(q, 'GET complete')
    output(q, 'local-ok', 1)
    assert 'dns' in events and 'get' in events
    capture(q, 'http')
    get(q, 'hold')
    line(q, 'svc stop http')
    output(q, 'HTTP request cancelled', 6)
    output(q, 'http  stopped', 5)
    assert 'held' in events
    print('PASS pending HTTP request cancelled during DNS lookup', flush=True)
    count = len(events)
    get(q)
    output(q, 'HTTP disabled')
    assert len(events) == count
    line(q, 'svc start http')
    get(q)
    output(q, 'GET complete')
    output(q, 'local-ok', 1)
    assert 'dns' in events[count:] and 'get' in events[count:]
    print('PASS local DNS, HTTP over TCP, revoke and restore', flush=True)
    for state, expected in [('running',1),('stopped',1),('running',2)]:
        line(q, 'svc '+('stop' if state=='stopped' else 'start')+' web')
        before = events.count('dns')
        q.keys(*'browser http','shift-semicolon','slash','slash',*'lab','slash',*'page','ret')
        if state=='running':
            output(q,'Page loaded',bottom=288)
            output(q,'Isolated & readable',bottom=320)
            output(q,'worker-complete',bottom=341)
            capture(q,'web')
        else:
            output(q,'Web service disabled',bottom=288)
            assert events.count('dns') == before
        q.keys('f4')
        line(q,'svc status web')
        output(q,'CPL3 requests   '+str(expected),1)
        output(q,'Worker faults   0')
    print('PASS HTML worker, service stop without a kernel fallback and restart', flush=True)
    q.request('quit')


def run(folder,adapter,*,source=None,cores=1,scenario=check):
    disk = folder/'network.raw'
    if source is not None and (not source.is_file() or source.is_symlink()):
        raise ValueError('Use a regular image for the installed guest')
    shutil.copyfile(source or 'reference.raw', disk)
    if source is None:
        assert disk.stat().st_size == 268435456
    ovmf = Path(os.environ.get('OVMF', '/usr/share/OVMF'))
    nic, dev = socket.socketpair()
    lan, uplink = socket.socketpair()
    console, qmp = socket.socketpair()
    events = []
    # Hub 1 deliberately joins two backends (QEMU warns about no NIC on
    # this hub). The NIC is on the other side of the private socket relay.
    cmd = ['qemu-system-x86_64', '-machine', 'q35,i8042=off', '-cpu', 'max', '-smp', str(cores), '-m', '1536',
           '-vga', 'std', '-display', 'none',
           '-drive', f'if=pflash,readonly=on,format=raw,file={ovmf}/OVMF_CODE_4M.fd',
           '-drive', f'if=pflash,snapshot=on,format=raw,file={ovmf}/OVMF_VARS_4M.fd',
           '-drive', f'file={disk},format=raw,if=none,id=disk',
           '-device', 'ide-hd,drive=disk,bus=ide.0,serial=NET10',
           '-device', 'qemu-xhci,id=xhci', '-device', 'usb-kbd,bus=xhci.0',
           '-netdev', f'socket,id=guest,fd={dev.fileno()}',
           *(['-device', 'pcie-root-port,id=lanport,slot=1,chassis=1'] if adapter in ('virtio','e1000e') else []),
           '-device', ('virtio-net-pci,disable-legacy=on,bus=lanport' if adapter=='virtio' else 'e1000e,bus=lanport' if adapter=='e1000e' else adapter)+',netdev=guest,romfile=',
           '-netdev', f'socket,id=uplink,fd={uplink.fileno()}',
           '-netdev', 'user,id=lan,ipv6=off,guestfwd=tcp:10.0.2.4:80-cmd:python3 svc_net_test.py --http',
           '-netdev', 'hubport,id=src,hubid=1,netdev=lan',
           '-netdev', 'hubport,id=dest,hubid=1,netdev=uplink',
           '-chardev', f'socket,id=control,fd={qmp.fileno()}', '-mon', 'chardev=control,mode=control']
    for key in ('BIOS', 'QDIR'):
        if os.getenv(key):
            cmd += ['-L', os.environ[key]]
    with nic, lan, console:
        with dev, uplink, qmp:
            process = subprocess.Popen(cmd, pass_fds=(dev.fileno(), uplink.fileno(), qmp.fileno()))
        worker = threading.Thread(target=relay, args=(nic, lan, events), daemon=True)
        worker.start()
        console.settimeout(30)
        try:
            q = Monitor(console, folder)
            try:
                scenario(q, events, adapter)
            except Exception:
                print(events, flush=True)
                if process.poll() is None:
                    capture(q, 'net-error')
                raise
            assert process.wait(timeout=20) == 0
        finally:
            if process.poll() is None:
                process.terminate()
            process.wait(timeout=10)
            worker.join(timeout=3)


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('adapter',nargs='?',choices=MODELS,default='e1000')
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        run(Path(work),args.adapter)
