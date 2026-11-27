"""Generate synthetic fixtures, compare lossless PCM and run native helper when supplied.
APE encoder is not part of FFmpeg; set YAMUSIC_TEST_APE to a real local fixture to test it.
Without helper this exercises FFmpeg CLI only, not YaMusic or a physical audio output.
"""
import hashlib
import json
import os
from pathlib import Path
import random
import shutil
import subprocess
import sys
import tempfile


def run(*args):
    proc = subprocess.run([str(x) for x in args], capture_output=True, timeout=30)
    if proc.returncode:
        raise RuntimeError(f'{args[0]} {proc.returncode}: {proc.stderr!r} {proc.stdout!r}')
    return proc.stdout


def main():
    ffmpeg = shutil.which('ffmpeg')
    ffprobe = shutil.which('ffprobe')
    helper = Path(sys.argv[1]).resolve() if len(sys.argv)>1 else None
    assert ffmpeg and ffprobe and (helper is None or helper.is_file())
    rng = random.Random(112)
    rate = 44100
    frames = rate * 3
    native_count = 0
    cli_count = 0
    def verify(path, reference, width, sr, seek=0, cue=None, channels=2):
        nonlocal native_count
        if helper is None:
            return
        args=[helper,'--decode-check',path,width,seek]
        if cue is not None:
            args.extend(cue)
        result=json.loads(run(*args).decode().splitlines()[-1])
        assert result['event']=='decoded_hash' and result['rate']==sr and result['channels']==channels, result
        assert result['frames']==len(reference)//(channels*width), result
        assert result['sha256']==hashlib.sha256(reference).hexdigest(), (path, result)
        native_count+=1
    with tempfile.TemporaryDirectory(prefix='yamusic local PCM ') as tmp:
        base=Path(tmp)
        for width in (2,3,4):
            bound=1 << (width*8-1)
            vals=[-bound,bound-1,-1,0,1]+[rng.randrange(-bound,bound) for _ in range(frames*2-5)]
            reference=b''.join(v.to_bytes(width,'little',signed=True) for v in vals)
            raw=base/f'pcm{width}.raw';raw.write_bytes(reference)
            cases=[('wav',f'pcm_s{width*8}le',[]),('wv','wavpack',['-bits_per_raw_sample',width*8])]
            if width<4:
                cases.append(('m4a','alac',['-bits_per_raw_sample',width*8]))
            for ext, codec, extra in cases:
                path=base/f'pcm{width}.{ext}'
                run(ffmpeg,'-nostdin','-v','error','-y','-f',f's{width*8}le','-ar',rate,'-ac',2,'-i',raw,'-c:a',codec,*extra,path)
                actual=run(ffmpeg,'-nostdin','-v','error','-i',path,'-f',f's{width*8}le','-c:a',f'pcm_s{width*8}le','-')
                assert actual==reference,(ext,width,len(actual),len(reference))
                cli_count+=1
                verify(path,reference,width,rate)
                # Exact CUE start/end (including sub-second CD frames), seek relative to track.
                start,end=17,151
                first=start*rate//75;last=end*rate//75
                verify(path,reference[first*2*width:last*2*width],width,rate,0,(start,end))
                seek=137
                verify(path,reference[(first+seek*rate//1000)*2*width:last*2*width],width,rate,seek,(start,end))
                verify(path,reference[first*2*width:],width,rate,0,(start,-1))
                print(f'PASS FFmpeg CLI {ext} {width*8}-bit PCM exact' + ('; helper full/CUE/seek/EOF exact' if helper else ''))
        raw=base/'pcm2.raw'
        for ext,codec in [('mp3','libmp3lame'),('aac','aac'),('ogg','libvorbis'),('opus','libopus')]:
            path=base/f'lossy.{ext}'
            run(ffmpeg,'-nostdin','-v','error','-y','-f','s16le','-ar',rate,'-ac',2,'-i',raw,'-c:a',codec,path)
            decoded=run(ffmpeg,'-nostdin','-v','error','-i',path,'-f','s16le','-c:a','pcm_s16le','-')
            assert len(decoded)>0
            cli_count+=1
            print(f'PASS FFmpeg CLI {ext} decodes (lossy, no PCM equality claim)')
        ape=os.environ.get('YAMUSIC_TEST_APE')
        if ape:
            path=Path(ape).resolve();assert path.is_file()
            info=json.loads(run(ffprobe,'-v','error','-show_streams','-select_streams','a:0','-of','json',path))['streams'][0]
            assert info['codec_name']=='ape' and info['channels'] in (1,2)
            precision=info.get('bits_per_raw_sample') or info.get('bits_per_sample') or 0
            bits=int(precision) if str(precision).isdigit() else 0
            width=2 if 0<bits<=16 else 3 if 16<bits<=24 else 4
            sr=int(info['sample_rate'])
            reference=run(ffmpeg,'-nostdin','-v','error','-i',path,'-f',f's{width*8}le','-c:a',f'pcm_s{width*8}le','-')
            assert reference
            cli_count+=1;verify(path,reference,width,sr,channels=info['channels'])
        else:
            print('APE sample not supplied; decoder availability only (not an APE playback test)')
            assert 'ape ' in run(ffmpeg,'-hide_banner','-decoders').decode()
    print(f'FFmpeg CLI fixtures PASS: {cli_count}; YaMusic native helper hashes PASS: {native_count}'+(' (helper not available)' if helper is None else ''))

if __name__=='__main__':
    main()
