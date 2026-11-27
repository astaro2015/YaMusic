#!/usr/bin/env python3
"""Exercise the actual production FFmpeg-report parser with real decoder output.
Usage: python tests/decode_validation_integration.py <tst_native_lifecycle executable>
No account, network or audio device required.
"""
import pathlib
import subprocess
import sys
import tempfile
probe = str(pathlib.Path(sys.argv[1]).resolve())
with tempfile.TemporaryDirectory() as d:
    folder = pathlib.Path(d)
    variants = [
        ('mp3', ['-c:a','libmp3lame','-b:a','128k'], 'mp3'),
        ('flac', ['-c:a','flac'], 'flac'),
        ('flac-mp4', ['-c:a','flac','-strict','-2','-f','mp4'], 'm4a'),
        ('aac-m4a',['-c:a','aac'],'m4a'),
        ('aac-adts',['-c:a','aac','-f','adts'],'aac'),
        ('opus',['-c:a','libopus'],'opus'),
    ]
    def decode(path):
        return subprocess.run(['ffmpeg','-nostdin','-hide_banner','-v','error','-xerror','-err_detect','explode',
            '-protocol_whitelist','file,pipe','-format_whitelist','flac,mov,mp4,m4a,3gp,3g2,mj2,mp3,aac,ogg',
            '-i',str(path),'-nostats','-progress','pipe:1','-stats_period','10',
            '-map','0:a:0','-c:a','pcm_s32le','-f','hash','-hash','sha256','-'],capture_output=True,timeout=30)
    def accepted(report, duration):
        if report.returncode or report.stderr: return False
        return subprocess.run([probe,'--validate-report',str(duration)],input=report.stdout,timeout=10).returncode==0
    for name, codec, ext in variants:
        path = folder / f'{name}.{ext}'
        subprocess.run(['ffmpeg','-nostdin','-v','error','-f','lavfi','-i','sine=frequency=997:sample_rate=48000:duration=1',*codec,str(path)],check=True,timeout=30)
        report=decode(path)
        assert accepted(report,1000), (name,report.stdout,report.stderr)
        assert not accepted(report,10000), (name,'wrong duration accepted')
        print(f'PASS {name}: complete PCM and duration; mismatched duration rejected')
    data=(folder/'flac.flac').read_bytes()
    zero=folder/'zero.flac';zero.write_bytes(data[:4]+b'\x80'+data[5:42]+b'\xff\xf8\0\0\0\0')
    report=decode(zero)
    assert not accepted(report,1000),(report.stdout,report.stderr)
    print('PASS zero PCM rejected')
