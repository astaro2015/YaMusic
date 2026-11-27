import importlib.util
import math
from pathlib import Path
import tempfile
import unittest
import wave
import struct

spec=importlib.util.spec_from_file_location('measure_output',Path(__file__).resolve().parents[1]/'scripts/measure_output.py')
m=importlib.util.module_from_spec(spec); spec.loader.exec_module(m)

class OutputTest(unittest.TestCase):
    def test_measurement(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d)
            def write(name,gain,rate=8000,clip=False,width=2):
                p=root/name
                with wave.open(str(p),'wb') as w:
                    w.setparams((2,width,rate,0,'NONE','not compressed'))
                    full=1<<(width*8-1)
                    samples=[]
                    for i in range(rate):
                        v=round(full*.4*gain*math.sin(2*math.pi*400*i/rate))
                        samples.extend([full-1 if clip and i==5 else v, v])
                    w.writeframes(b''.join(v.to_bytes(width,'little',signed=True) for v in samples))
                return p
            off=write('off.wav',1)
            for db in (0,-3,-6,-12):
                on=write('on.wav',10**(db/20))
                self.assertTrue(m.compare(off,on,db,seconds=1)[0])
            self.assertFalse(m.compare(off,on,-6,seconds=1)[0])
            self.assertFalse(m.compare(off,write('clip.wav',1,clip=True),0,seconds=1)[0])
            with self.assertRaises(ValueError): m.compare(off,write('silent.wav',0),0,seconds=1)
            with self.assertRaises(ValueError): m.compare(off,write('rate.wav',1,16000),0,seconds=1)
            with self.assertRaises(ValueError): m.compare(off,on,-12,seconds=2)
            with self.assertRaises(ValueError): m.compare(off,off,0,seconds=1)
            for width in (3,4):
                self.assertTrue(m.compare(write('wideoff.wav',1,width=width),write('wideon.wav',.5,width=width),20*math.log10(.5),seconds=1)[0])

    def test_wasapi_extensible_float(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d)
            def write(name,gain,tag=3,clip=False,nan=False):
                subtype=struct.pack('<I',tag)+bytes.fromhex('00001000800000aa00389b71')
                fmt=struct.pack('<HHIIHHHHI',0xfffe,2,8000,64000,8,32,22,32,3)+subtype
                values=[0.35*gain*math.sin(2*math.pi*400*i/8000) for i in range(8000)]
                if clip: values[11]=1.01
                if nan: values[11]=float('nan')
                data=b''.join(struct.pack('<ff',v,v) for v in values)
                chunks=b'fmt '+struct.pack('<I',len(fmt))+fmt+b'data'+struct.pack('<I',len(data))+data
                p=root/name; p.write_bytes(b'RIFF'+struct.pack('<I',4+len(chunks))+b'WAVE'+chunks); return p
            off=write('off.wav',1)
            on=write('on.wav',10**(-6/20))
            self.assertTrue(m.compare(off,on,-6,seconds=1)[0])
            self.assertFalse(m.compare(off,write('over.wav',1,clip=True),0,seconds=1)[0])
            with self.assertRaises(ValueError): m.measure(write('nan.wav',1,nan=True),0,1)
            broken=root/'broken.wav'; broken.write_bytes(off.read_bytes()[:-1])
            with self.assertRaises(ValueError): m.measure(broken,0,1)
            with self.assertRaises(ValueError): m.measure(write('bad.wav',1,tag=7),0,1)

    def test_extensible_pcm_24_in_32_clipping(self):
        with tempfile.TemporaryDirectory() as d:
            path=Path(d)/'pcm.wav'
            subtype=struct.pack('<I',1)+bytes.fromhex('00001000800000aa00389b71')
            fmt=struct.pack('<HHIIHHHHI',0xfffe,1,8000,32000,4,32,22,24,4)+subtype
            data=struct.pack('<iii',0x7fffff00,-0x80000000,0x10000000)
            chunks=b'fmt '+struct.pack('<I',len(fmt))+fmt+b'data'+struct.pack('<I',len(data))+data
            path.write_bytes(b'RIFF'+struct.pack('<I',4+len(chunks))+b'WAVE'+chunks)
            self.assertEqual(m.measure(path,0,3/8000)[3],[2])

if __name__=='__main__': unittest.main(verbosity=2)
