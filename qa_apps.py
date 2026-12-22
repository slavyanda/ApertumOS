"""App tests in a disposable 1280x720 Live VM, based on QEMU framebuffer reads.

Run after python3 build.py --setup. Requires the same tools as qa_install.py.
No mock application or guest instrumentation. Test assertions compare the output
of independent GUI actions, including a pixel-perfect BMP round trip.
"""
import sys
import time
from pathlib import Path
from qa_desktop import runDesktop

BLUE = (0x30, 0x5E, 0xE7)
RED = (0xE6, 0x42, 0x62)
WHITE = (255, 255, 255)


def crop(im, x, y, w, h):
    return im.crop((x, y, x + w, y + h))


def expect(flag, label):
    if not flag:
        raise RuntimeError(label)
    print("PASS", label, flush=True)


def launch(vm, slot):
    # Click the dock icon, then wait for the open-window animation to settle.
    vm.click((vm.W - 560)//2 + 90 + 48*slot, vm.H - 37)
    x = (vm.W - 1024)//2 + 220 + 32*(slot % 5)
    y = (vm.H - 768)//2 + 198 + 28*(slot % 5)
    accent = (0xbde78b, 0xffad81, 0x83ead4, 0xa9caff, 0xd1afff)[slot-5]
    deadline = time.monotonic()+8
    while time.monotonic()<deadline:
        # First row of the title icon only occupies this location after lift.
        im = vm.shot(delay=.16)
        if im.getpixel((x-6, y-60)) == tuple(accent.to_bytes(3, 'big')):
            return x, y
    vm.shot(f'failure-app-{slot}')
    raise RuntimeError(f'app {slot} window did not finish opening')


def calc(vm):
    x, y = launch(vm, 6)
    buttons = "c<~/789*456-123+%0.="

    def press(s):
        for char in s:
            idx = buttons.index(char)
            vm.click(x + idx%4*94 + 44, y + idx//4*50 + 115)

    def digits(tag):
        return crop(vm.shot(tag), x+25, y+28, 330, 45).tobytes()

    zero = digits('calc-zero')
    press("6*7=")
    result = digits('calc-product')
    expect(result != zero, 'calculator updates after mouse input')
    vm.write('c42', execute=False)
    expect(digits('calc-42') == result, 'mouse 6*7 equals 42 typed via keyboard')
    vm.write('c9/0')
    err = vm.shot('calc-error')
    # Glyph coverage peaks at 255/256, so compare antialiased RGB within 2 levels.
    colors = crop(err, x, y+30, 280, 45).getcolors(280*45)
    expect(sum(n for n, (r,g,b) in colors if abs(r-178) <= 2 and abs(g-36) <= 2 and abs(b-69) <= 2) > 40,
           'division by zero displays an error')
    vm.write('42', execute=False)
    expect(digits('calc-recovery') == result, 'next digit recovers from calculator error')


def painting(vm):
    x, y = launch(vm, 7)

    def canvas(tag):
        return crop(vm.shot(tag), x, y+47, 464, 248)

    def drag(x1, y1, x2, y2):
        vm.move(x+x1, y+47+y1)
        vm.btn(1)
        vm.move(x+x2, y+47+y2)
        vm.btn(0)
        vm.move(x+504, y+22)

    blank = canvas('paint-blank')
    expect(blank.getcolors() == [(464*248, WHITE)], 'Paint opens an empty white canvas')
    drag(48, 116, 393, 116)
    stroke = canvas('paint-stroke')
    expect(all(stroke.getpixel((i, 116)) == BLUE for i in range(48, 394)),
           'mouse drag makes a continuous 346-pixel blue line')
    vm.click(x+526, y+45+6*38+17)
    expect(canvas('paint-undo').tobytes() == blank.tobytes(), 'undo restores exact canvas')
    vm.key('z')
    expect(canvas('paint-redo').tobytes() == stroke.tobytes(), 'Z restores stroke')
    vm.click(x+26*4+12, y+16)
    vm.click(x+526, y+45+3*38+17)
    drag(100, 54, 350, 199)
    drawing = canvas('paint-box')
    expect(all(drawing.getpixel(q) == RED for q in [(100,54),(100,199),(350,54),(350,199)]),
           'red palette and frame tool draw all corners')
    vm.click(x+498, y+16)
    vm.shot('paint-save')
    u, v = launch(vm, 8)

    def viewed(tag):
        return crop(vm.shot(tag), u+56, v+51, 464, 248)

    expect(viewed('gallery').tobytes() == drawing.tobytes(),
           'Gallery reopens the saved AFS3 BMP with all 115072 pixels intact')
    vm.move(u+25, v+20)
    vm.wheel(-1)
    expect(viewed('gallery-zoom').tobytes() != drawing.tobytes(), 'wheel zooms in')
    vm.wheel(1)
    expect(viewed('gallery-back').tobytes() == drawing.tobytes(), 'wheel returns to 1x')
    vm.click(u+500, v+17)
    expect(canvas('paint-reopen').tobytes() == drawing.tobytes(), 'Gallery sends image back to Paint')


def stopwatch(vm):
    x, y = launch(vm, 5)

    def display(tag):
        return crop(vm.shot(tag), x, y+40, 140, 55).tobytes()

    idle = display('timer-zero')
    vm.click(x+68,y+146)
    time.sleep(1.7)
    vm.click(x+68,y+146)
    paused = display('timer-paused')
    expect(paused != idle, 'stopwatch advances')
    time.sleep(1.2)
    expect(display('timer-hold') == paused, 'pause keeps elapsed seconds')
    vm.click(x+226,y+146)
    expect(display('timer-reset') == idle, 'reset returns to zero')


def boards(vm):
    x, y = launch(vm, 9)
    first = vm.shot('game-start')
    vm.click(x+32, y+34)
    vm.move(x+510, y+16)
    face = vm.shot('game-pair')
    expect(first.getpixel((x+14,y+14)) != face.getpixel((x+14,y+14)),
           'pairs game reveals a card')
    vm.click(x+510,y+16)
    initial = vm.shot('game-lights')
    vm.click(x+155, y+155)
    vm.move(x+510, y+16)
    final = vm.shot('game-toggled')
    changed = {i for i in range(25) if initial.getpixel((x+64*(i%5)+10,y+64*(i//5)+10)) !=
               final.getpixel((x+64*(i%5)+10,y+64*(i//5)+10))}
    expect(changed == {7, 11, 12, 13, 17}, 'Lights toggles the chosen square and its four neighbours')


if __name__ == '__main__':
    tests = {'calc':calc, 'paint':painting, 'timer':stopwatch, 'games':boards}
    folder = Path(sys.argv[1] if len(sys.argv)>1 else 'qa-apps')
    failures = []
    with runDesktop(folder, 3) as vm:
        expect((vm.W, vm.H) == (1280,720), 'Live 1280x720')
        for name in sys.argv[2:] or tests:
            try:
                tests[name](vm)
            except RuntimeError as err:
                print('FAIL',name,err,flush=True)
                failures.append(name)
    if failures:
        raise SystemExit('Failed: '+', '.join(failures))
