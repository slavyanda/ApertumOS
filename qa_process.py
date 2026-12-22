"""Install a local A1 app, control the scheduler by PID and shut down."""
from qa_desktop import runDesktop, expect, ImageChops
from pathlib import Path
import sys
import time
with runDesktop(sys.argv[1] if len(sys.argv)>1 else 'qa-process',2,board='pc') as vm:
    vm.key('f4')
    vm.write('pkg install counter')
    vm.write('run counter')
    vm.shot('counter',1.0)
    # Counter's numeric field should really change.
    def field(name):
        return vm.shot(name, .8).crop((136,235,365,268))
    expect(ImageChops.difference(field('one'),field('two')).getbbox() is not None, 'A1 counter advancing')
    vm.key('f4')
    vm.write('nice 100 3')
    vm.write('kill -STOP 100')
    vm.write('ps | grep STOP')
    vm.shot('ps-stop')
    vm.key('esc')
    expect(ImageChops.difference(field('paused1'),field('paused2')).getbbox() is None, 'STOP freezes counter')
    vm.key('f4')
    vm.write('kill -CONT 100')
    vm.key('esc')
    expect(ImageChops.difference(field('go1'),field('go2')).getbbox() is not None,'CONT resumes counter')
    vm.key('f4')
    vm.write('kill 100')
    vm.write('ps')
    vm.write('pkg remove counter')
    vm.shot('finished')
    vm.key('f9')
    vm.key('4')
    vm.key('ret')
    expect(vm.p.wait(timeout=12)==0,'guest power off')
