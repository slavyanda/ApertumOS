"""Exercise a silent PCM transfer to the virtual HDA and AC97 null sinks."""
import argparse
import mmap
from pathlib import Path
import shutil
import tempfile
import time
import wave

from account_test import output
from desktop_test import BLUE, click
from inbox import stage
from ssd_test import capture, desktop, guest, line


def test(folder,model):
    disk=folder/'audio.raw'
    shutil.copyfile('reference.raw',disk)
    good,bad=folder/'zero.wav',folder/'bad.wav'
    with wave.open(str(good),'wb') as stream:
        stream.setparams((1,2,8000,0,'NONE','not compressed'))
        stream.writeframes(bytes(16000))
    bad.write_bytes(good.read_bytes()[:-2])
    with disk.open('r+b') as f,mmap.mmap(f.fileno(),0) as raw:
        stage(raw,[good,bad])
    with guest(folder,'ahci',disk,sound=model,tablet=True) as q:
        desktop(q)
        q.key_delay=.23
        line(q,'audio')
        output(q,'Stopped')
        capture(q,model+'-start')
        output(q,'AC97' if model=='ac97' else 'Intel HD Audio',9)
        output(q,'HDA status      0',8)
        line(q,'play bad.wav')
        output(q,'Expected PCM16 WAV')
        line(q,'play zero.wav')
        output(q,'Submitted frames 48000')
        time.sleep(1.7)
        line(q,'audio')
        output(q,'Submitted       1',2)
        output(q,'Completed       1',1)
        output(q,'HDA status      0',8)
        output(q,'Stopped')
        capture(q,model+'-done')
        q.keys('f5','3')
        q.wait('audio settings',lambda p:p((610,414))==BLUE)
        capture(q,model+'-settings')
        click(q,804,375)
        q.keys('f4')
        line(q,'audio')
        output(q,'Volume percent  25',5)
        line(q,'play zero.wav')
        output(q,'Submitted frames 48000')
        line(q,'audio stop')
        output(q,'Submitted       2',2)
        output(q,'Stopped')
        if model=='output':
            q.keys('f2')
            click(q,555,355)
            q.wait('Downloads in Files',lambda p:p((494,358))==BLUE and p((850,311))==BLUE)
            capture(q,'wav-folder')
            click(q,850,311)
            q.click()
            q.wait('open WAV from Files',lambda p:p((610,414))==BLUE)
            capture(q,'wav-file')
            q.keys('f4')
            line(q,'audio')
            output(q,'Submitted       3',2)
        q.request('quit')
        print('PASS',model,'PCM16 mono 8 kHz, stereo 48 kHz DMA completion, truncated input and reuse')


if __name__=='__main__':
    models=['output','duplex','micro','ac97']
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('model',choices=models+['all'],default='all',nargs='?')
    args=parser.parse_args()
    for model in (models if args.model=='all' else [args.model]):
        with tempfile.TemporaryDirectory() as work:
            test(Path(work),model)
