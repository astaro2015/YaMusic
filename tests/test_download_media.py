"""Synthetic, offline FFmpeg regression; Python 3 + ffmpeg/ffprobe on PATH."""
import json, pathlib, subprocess, tempfile


def run(*args):
    p = subprocess.run([str(x) for x in args], capture_output=True, check=True)
    if p.stderr.strip():
        raise AssertionError(p.stderr.decode(errors='replace'))
    return p.stdout


def ff(*args):
    return run('ffmpeg', '-nostdin', '-v', 'error', '-xerror', *args)


def inspect(p):
    return json.loads(run('ffprobe', '-v', 'error', '-show_streams', '-show_format', '-of', 'json', p))


def pcm_hash(p):
    return ff('-i', p, '-map', '0:a:0', '-c:a', 'pcm_s32le', '-f', 'hash', '-hash', 'sha256', '-')


def packets(p):
    data = json.loads(run('ffprobe', '-v', 'error', '-select_streams', 'a', '-show_packets', '-show_data_hash', 'sha256', '-show_entries', 'packet=data_hash', '-of', 'json', p))
    return [x['data_hash'] for x in data['packets']]


with tempfile.TemporaryDirectory() as d:
    d = pathlib.Path(d)
    source = d / 'source.mp4'
    mp3 = d / 'source.mp3'
    cover = d / 'cover.jpg'
    # Synthetic 24-bit source with low-level information, no copyrighted music.
    ff('-f', 'lavfi', '-i', 'aevalsrc=0.1*sin(2*PI*850*t):s=48000:d=2', '-c:a', 'flac', '-sample_fmt', 's32', '-strict', '-2', source)
    ff('-f', 'lavfi', '-i', 'sine=frequency=850:duration=2:sample_rate=48000', '-c:a', 'libmp3lame', '-b:a', '320k', mp3)
    ff('-f', 'lavfi', '-i', 'color=c=blue:s=100x100', '-frames:v', '1', '-update', '1', cover)
    for input_file, codec in [(source, 'flac'), (mp3, 'mp3')]:
        out = d / ('Тест.' + codec)
        args = ['-n', '-i', input_file, '-i', cover, '-map', '0:a:0', '-map', '1:v:0', '-c:v', 'copy', '-disposition:v:0', 'attached_pic', '-c:a', 'copy', '-map_metadata', '0', '-metadata', 'title=Тест', '-metadata', 'artist=Артист', '-metadata', 'album=Альбом', '-metadata', 'date=2026']
        if codec == 'mp3': args += ['-id3v2_version', '3']
        ff(*args, out)
        result = inspect(out)
        assert [x['codec_name'] for x in result['streams'] if x['codec_type']=='audio'] == [codec]
        assert any(x['disposition']['attached_pic'] for x in result['streams'])
        tags = {k.lower():v for k,v in result['format']['tags'].items()}
        assert tags['title']=='Тест' and tags['artist']=='Артист' and tags['album']=='Альбом' and tags['date']=='2026'
        assert abs(float(result['format']['duration'])-float(inspect(input_file)['format']['duration'])) < .5
        ff('-err_detect','explode','-i',out,'-map','0:a:0','-f','null','-')
        assert packets(input_file)==packets(out), codec
        if codec=='flac':
            assert pcm_hash(input_file)==pcm_hash(out)
        print(codec.upper()+': codec, duration, Unicode tags, year, cover, full decode, packet hashes PASS')
    print('FLAC: decoded PCM32 SHA-256 identical PASS')
    # FFmpeg must refuse an already existing destination.
    old = out.read_bytes()
    p = subprocess.run(['ffmpeg','-nostdin','-v','error','-n','-i',str(mp3),'-c:a','copy',str(out)], capture_output=True)
    assert old == out.read_bytes()
    print('No overwrite: PASS')
