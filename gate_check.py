"""Reject any build that would put transition instructions outside their page."""
import struct


def check_gate(efi):
    pe,=struct.unpack_from('<I',efi,60)
    if efi[pe:pe+4]!=b'PE\x00\x00':
        raise ValueError('Expected PE image')
    count,header=struct.unpack_from('<H12xH',efi,pe+6)
    alignment,=struct.unpack_from('<I',efi,pe+24+32)
    if not 1<=count<=32 or alignment!=4096 or pe+24+header+count*40>len(efi):
        raise ValueError('Unexpected kernel section table')
    found=False
    for i in range(count):
        name,size,va,n,offset,flags=struct.unpack_from('<8s4I12xI',efi,pe+24+header+i*40)
        if name!=b'.gate\x00\x00\x00':
            continue
        if (found or va%4096 or not 1<=size<=n<=4096 or not offset or
                offset+n>len(efi) or flags&0xe0000020!=0x60000020):
            raise ValueError('Transition gates must fit a single read-only executable page')
        found=True
    if not found:
        raise ValueError('Missing .gate')
