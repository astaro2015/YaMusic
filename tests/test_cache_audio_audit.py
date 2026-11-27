"""Real synthetic media: exercise the offline decoder audit, including corruption."""
import hashlib
import pathlib
import subprocess
import sys
import tempfile

root = pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
    folder = pathlib.Path(d)
    cache = folder / 'cache'; cache.mkdir()
    variants = [
        ('mp3', 'mp3', ['-c:a', 'libmp3lame', '-b:a', '128k']),
        ('flac', 'flac', ['-c:a', 'flac']),
        ('flac-mp4', 'm4a', ['-c:a', 'flac', '-strict', '-2', '-f', 'mp4']),
        ('aac-m4a', 'm4a', ['-c:a', 'aac']),
        ('aac-adts', 'aac', ['-c:a', 'aac', '-f', 'adts']),
        ('opus', 'opus', ['-c:a', 'libopus']),
    ]
    for name, ext, opts in variants:
        path = cache / f'{name}.{ext}'
        subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-f', 'lavfi', '-i',
                        'sine=frequency=997:sample_rate=48000:duration=1', *opts, str(path)], check=True)
        path.with_name(path.name+'.sha256').write_text(hashlib.sha256(path.read_bytes()).hexdigest(), encoding='ascii')
    good = cache / 'flac.flac'; data = good.read_bytes()
    broken = cache / 'changed.flac'
    changed = bytearray(data); changed[-20] ^= 0x80
    broken.write_bytes(changed)
    broken.with_name(broken.name+'.sha256').write_text(hashlib.sha256(data).hexdigest(), encoding='ascii')
    missing = cache / 'missing.flac'; missing.write_bytes(data)
    missing.with_suffix('.meta').write_text('flac\n500\nsha256-v1', encoding='ascii')
    truncated = cache / 'truncated.flac'; truncated.write_bytes(data[:-20])
    legacy = cache / 'legacy.flac'; legacy.write_bytes(data)
    empty = cache / 'zero.flac'
    empty.write_bytes(data[:4] + b'\x80' + data[5:42] + b'\xff\xf8\0\0\0\0')
    empty.with_name(empty.name+'.sha256').write_text(hashlib.sha256(empty.read_bytes()).hexdigest(), encoding='ascii')
    for name, ext, raw in [('stub-mp3','mp3',b'\xff\xfb\x90\x64'+b'\xff'*413),
                            ('stub-aac','aac',b'\xff\xf1'+b'\0'*5),
                            ('stub-opus','opus',b'OggS'+b'\0'*6+b'OpusHead'+b'\0'*18)]:
        stub=cache/f'{name}.{ext}'; stub.write_bytes(raw)
        stub.with_name(stub.name+'.sha256').write_text(hashlib.sha256(raw).hexdigest(), encoding='ascii')
    log = folder / 'audit.log' 
    result = subprocess.run([sys.executable, str(root/'scripts/cache_audio_audit.py'), '--cache', str(cache), '--log', str(log)], capture_output=True, text=True)
    print(result.stdout, end='')
    assert result.returncode == 1, (result.returncode, result.stderr)
    text = log.read_text(encoding='utf-8')
    for name, ext, _ in variants:
        assert f'PASS {name}.{ext} | SHA256 OK | full decode' in text
    assert 'FAIL changed.flac | SHA-256 mismatch' in text
    assert 'FAIL missing.flac | required SHA-256' in text
    assert 'FAIL truncated.flac | decode error' in text
    assert 'PASS legacy.flac | LEGACY' in text
    assert 'FAIL zero.flac |' in text
    assert all(f'FAIL stub-{name}.' in text for name in ('mp3','aac','opus'))
    assert 'SUMMARY files=14 pass=7 fail=7 legacy=2' in text
    assert broken.read_bytes() == changed and truncated.read_bytes() == data[:-20]
    print('Offline cache audit: 14 expected results, no mutation PASS')
