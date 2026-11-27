"""Run the actual native FFmpeg decoder path without opening any sound device.
Only registered when YaMusicNativeAudio has been built. SHA-256 compares the
exact PCM bytes (including 24-bit packing) against generated reference PCM.
"""
import hashlib
import json
from pathlib import Path
import random
import shutil
import subprocess
import sys
import tempfile


def run(cmd):
    proc = subprocess.run([str(x) for x in cmd], stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, timeout=30, check=False)
    if proc.returncode:
        raise RuntimeError(f"{cmd[0]} returned {proc.returncode}: {proc.stderr!r} {proc.stdout!r}")
    return proc.stdout


def main():
    helper = Path(sys.argv[1]).resolve()
    ffmpeg = shutil.which('ffmpeg')
    assert ffmpeg and helper.is_file()
    rng = random.Random(52)
    frames = 8000
    with tempfile.TemporaryDirectory(prefix='yamusic PCM проверка ') as d:
        base = Path(d)
        for width, rate in ((2, 44100), (3, 96000)):
            vals = [-(1 << (width * 8 - 1)), (1 << (width * 8 - 1)) - 1, 0, -1, 1]
            vals += [rng.randrange(-(1 << (width * 8 - 1)), 1 << (width * 8 - 1)) for _ in range(frames * 2 - len(vals))]
            reference = b''.join(v.to_bytes(width, 'little', signed=True) for v in vals)
            raw, flac, m4a = (base / (f'{rate}-{width}.' + ext) for ext in ('raw', 'flac', 'm4a'))
            raw.write_bytes(reference)
            run([ffmpeg,'-nostdin','-v','error','-y','-f',f's{width*8}le','-ar',rate,'-ac',2,'-i',raw,'-c:a','flac',flac])
            run([ffmpeg,'-nostdin','-v','error','-y','-i',flac,'-c:a','copy','-strict','-2','-f','mp4',m4a])
            for path in (flac,m4a):
                for target in range(width,5):
                    expected=b''.join((v << ((target-width)*8)).to_bytes(target,'little',signed=True) for v in vals)
                    line=run([helper,'--decode-check',path,target]).decode().splitlines()[-1]
                    result=json.loads(line)
                    assert result['event']=='decoded_hash',result
                    assert result['sha256']==hashlib.sha256(expected).hexdigest(),(path,target,result)
                    assert result['frames']==frames and result['rate']==rate and result['channels']==2,result
                    print(f'PASS {path.suffix} {rate} Hz source {width*8} -> {target*8} PCM exact')
        # Long deterministic source: seek must be sample-exact, including a
        # target inside a FLAC frame. Exercise raw and MP4 demuxers.
        for width, rate in ((2, 44100), (3, 96000)):
            frames = rate * 8
            raw = base / f'seek-{rate}.raw'
            flac = base / f'seek-{rate}.flac'
            mp4 = base / f'seek-{rate}.m4a'
            ref = b''.join(rng.randrange(-(1 << (width*8-1)), 1 << (width*8-1)).to_bytes(width,'little',signed=True) for _ in range(frames*2))
            raw.write_bytes(ref)
            run([ffmpeg,'-nostdin','-v','error','-y','-f',f's{width*8}le','-ar',rate,'-ac',2,'-i',raw,'-c:a','flac',flac])
            run([ffmpeg,'-nostdin','-v','error','-y','-i',flac,'-c:a','copy','-strict','-2','-f','mp4',mp4])
            for path in (flac,mp4):
                for ms in (137, 5237):
                    offset=ms*rate//1000
                    result=json.loads(run([helper,'--decode-check',path,width,ms]).decode().splitlines()[-1])
                    assert result['frames']==frames-offset,result
                    assert result['sha256']==hashlib.sha256(ref[offset*2*width:]).hexdigest(),(path,ms,result)
                    print(f'PASS sample-exact seek {path.suffix} {rate} Hz {ms} ms')
    print('18 actual decoder/container/precision/seek tests PASS; no audio device opened')

if __name__=='__main__':
    main()
