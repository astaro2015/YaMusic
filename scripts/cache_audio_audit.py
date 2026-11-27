#!/usr/bin/env python3
"""Read-only full cache decode audit; no network, no modification of audio."""
import argparse
import hashlib
import pathlib
import re
import shutil
import subprocess
import sys

AUDIO = {'.mp3', '.flac', '.m4a', '.opus', '.aac'}
MAX_BYTES = 256 * 1024 * 1024


def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b''):
            h.update(chunk)
    return h.hexdigest()


def audit(folder, ffmpeg, log):
    if not folder.is_dir():
        raise ValueError(f'Cache directory does not exist: {folder}')
    if not shutil.which(str(ffmpeg)) and not pathlib.Path(ffmpeg).is_file():
        raise ValueError('FFmpeg not found; supply --ffmpeg with the bundled executable')
    files = sorted(p for p in folder.iterdir() if p.is_file() and not p.is_symlink() and p.suffix.lower() in AUDIO)
    passed = failed = legacy = 0
    with log.open('w', encoding='utf-8') as report:
        def line(s):
            print(s, flush=True)
            report.write(s + '\n')
            report.flush()
        for path in files:
            try:
                if not 0 < path.stat().st_size <= MAX_BYTES:
                    raise ValueError('invalid file size')
                sidecar = path.with_name(path.name + '.sha256')
                if sidecar.is_symlink():
                    raise ValueError('checksum sidecar is a symlink')
                meta = path.with_suffix('.meta')
                meta_lines = meta.read_bytes().splitlines() if meta.is_file() and not meta.is_symlink() and meta.stat().st_size <= 1024 else []
                required = b'sha256-v1' in meta_lines or b'decoded-v2' in meta_lines
                if path.with_name(path.name + '.pending').exists():
                    raise ValueError('incomplete cache publication')
                if b'decoded-v2' in meta_lines and (len(meta_lines) != 4 or meta_lines[2] != b'decoded-v2' or not sidecar.is_file() or sidecar.stat().st_size != 64 or meta_lines[3] != sidecar.read_bytes()):
                    raise ValueError('invalid decoded-v2 manifest')
                if sidecar.exists():
                    if sidecar.stat().st_size != 64 or sidecar.read_text(encoding='ascii') != digest(path):
                        raise ValueError('SHA-256 mismatch or malformed sidecar')
                    integrity = 'SHA256 OK'
                elif required:
                    raise ValueError('required SHA-256 sidecar missing')
                else:
                    integrity = 'LEGACY (no original SHA-256)'
                    legacy += 1
                proc = subprocess.run([str(ffmpeg), '-nostdin', '-hide_banner', '-v', 'error', '-xerror',
                                       '-err_detect', 'explode', '-protocol_whitelist', 'file,pipe',
                                       '-format_whitelist', 'flac,mov,mp4,m4a,3gp,3g2,mj2,mp3,aac,ogg',
                                       '-i', str(path), '-map', '0:a:0', '-c:a', 'pcm_s32le',
                                       '-f', 'hash', '-hash', 'sha256', '-'], capture_output=True, timeout=180)
                if proc.returncode != 0 or proc.stderr:
                    raise ValueError('decode error: ' + proc.stderr.decode('utf-8', errors='replace').strip()[:500])
                pcm_hash = proc.stdout.strip()
                if not re.fullmatch(rb'SHA256=[0-9a-f]{64}', pcm_hash) or pcm_hash == b'SHA256=' + hashlib.sha256(b'').hexdigest().encode('ascii'):
                    raise ValueError('no decoded PCM')
                passed += 1
                line(f'PASS {path.name} | {integrity} | full decode')
            except (OSError, ValueError, UnicodeError, subprocess.TimeoutExpired) as exc:
                failed += 1
                line(f'FAIL {path.name} | {exc}')
        line(f'SUMMARY files={len(files)} pass={passed} fail={failed} legacy={legacy}')
        line('Read-only audit. No files deleted. Successful decoding does not prove original mastering quality.')
    return 1 if failed else 0


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cache', required=True, type=pathlib.Path)
    parser.add_argument('--ffmpeg', default='ffmpeg')
    parser.add_argument('--log', required=True, type=pathlib.Path)
    args = parser.parse_args()
    try:
        sys.exit(audit(args.cache, args.ffmpeg, args.log))
    except (OSError, ValueError) as exc:
        print(f'ERROR: {exc}', file=sys.stderr)
        sys.exit(2)
