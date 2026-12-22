"""Measure pointer displacement and clipping in the final framebuffer, via PS/2."""
import sys
import time
from qa_desktop import runDesktop, expect, at


def verify(vm):
    def point(x, y, label):
        im = vm.shot(label)
        expect(at(im, (x, y), 'f3f6fc') and at(im, (x+2, y+9), '152c4b'), label)
    vm.key('f5')
    vm.key('4')
    time.sleep(1.1)
    vm.click(892, 424)
    vm.hmp("mouse_move -60 22")
    point(772, 468, 'fast-double')
    vm.hmp("mouse_move -40 -22")
    point(692, 424, 'fast-return')
    vm.btn(1)
    vm.btn(0)
    vm.hmp("mouse_move 60 22")
    point(752, 446, 'normal-one-to-one')
    for _ in range(10):
        vm.hmp("mouse_move -92 -92")
        time.sleep(.095)
    vm.hmp("mouse_move 25 63")
    point(25, 63, 'top-left-clipping')
    for _ in range(15):
        vm.hmp("mouse_move 92 92")
        time.sleep(.095)
    vm.hmp("mouse_move -25 -63")
    point(vm.W-26, vm.H-64, 'bottom-right-clipping')
    vm.key('f9')
    vm.key('4')
    vm.key('ret')
    expect(vm.p.wait(timeout=12) == 0, 'power off')


if __name__ == '__main__':
    with runDesktop(sys.argv[1] if len(sys.argv)>1 else 'qa-pointer',3) as vm:
        verify(vm)
