"""Check the x86-64 build boundary without executing the sample ELF."""
import struct
import unittest

from build_native import image, TEXT, RODATA


def elf(*sections):
    raw=bytearray(64*(1+len(sections)))
    raw[:6]=b'\x7fELF\x02\x01'
    struct.pack_into('<HHIQ',raw,16,2,62,1,TEXT)
    struct.pack_into('<Q',raw,40,64)
    struct.pack_into('<HH',raw,58,64,len(sections))
    for i,(kind,flags,va,data) in enumerate(sections):
        struct.pack_into('<IIQQQQIIQQ',raw,64*(i+1),0,kind,flags,va,len(raw),len(data),0,0,1,0)
        raw.extend(data)
    return raw


class NativeImages(unittest.TestCase):
    code=(1,6,TEXT,b'\xc3')
    text=(1,2,RODATA,b'Data')

    def test_header_and_permissions(self):
        raw=elf(self.code,self.text)
        self.assertEqual(image(raw),struct.pack('<4sIII',b'APN1',1,4,0)+b'\xc3Data')
        for end in range(len(raw)):
            with self.assertRaises(ValueError):
                image(raw[:end])
        for offset in (0,4,5,16,18,24,40,58):
            other=raw.copy()
            other[offset]^=1
            with self.assertRaises(ValueError):
                image(other)

    def test_forbidden_sections(self):
        for kind,flags,va in [(1,7,TEXT),(1,3,RODATA),(1,6,TEXT+4096),
                              (1,6,RODATA),(1,2,RODATA+1),(8,3,RODATA),
                              (4,0,0),(6,2,RODATA),(9,0,0)]:
            extra=(kind,flags,va,b'X')
            with self.assertRaises(ValueError):
                image(elf(self.code,extra))

    def test_maximum_sizes(self):
        image(elf((1,6,TEXT,bytes(65536)),(1,2,RODATA,bytes(45056))))
        for parts in ([],[self.text],[self.code,self.code],
                      [(1,6,TEXT,bytes(65537))],[self.code,(1,2,RODATA,bytes(45057))]):
            with self.assertRaises(ValueError):
                image(elf(*parts))


if __name__=='__main__':
    unittest.main()
