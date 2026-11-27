#!/usr/bin/env python3
"""Compare two PCM or float WAV captures from the same Windows output and passage."""
import argparse
import math
from pathlib import Path
import sys
import struct
import wave


def wav_layout(stream):
    """Strict little-endian RIFF/WAVE parser for PCM and IEEE float, including WASAPI extensible format."""
    header = stream.read(12)
    if len(header) != 12 or header[:4] != b'RIFF' or header[8:] != b'WAVE':
        raise ValueError('Expected RIFF/WAVE recording')
    end = int.from_bytes(header[4:8], 'little') + 8
    stream.seek(0, 2)
    if end > stream.tell() or end < 12:
        raise ValueError('Truncated or invalid RIFF file')
    stream.seek(12)
    fmt = data = None
    while stream.tell() + 8 <= end:
        chunk = stream.read(8)
        size = int.from_bytes(chunk[4:], 'little')
        offset = stream.tell()
        following = offset + size + (size & 1)
        if following > end:
            raise ValueError('Truncated WAV chunk')
        if chunk[:4] == b'fmt ' and fmt is None:
            if size < 16 or size > 256:
                raise ValueError('Invalid WAV format size')
            fmt = stream.read(size)
        elif chunk[:4] == b'data' and data is None:
            data = (offset, size)
        stream.seek(following)
    if fmt is None or data is None:
        raise ValueError('Missing WAV format or data')
    tag, channels, rate, byte_rate, align, bits = struct.unpack_from('<HHIIHH', fmt)
    valid = bits
    if tag == 0xfffe:
        if len(fmt) < 40 or int.from_bytes(fmt[16:18], 'little') < 22:
            raise ValueError('Incomplete extensible WAV format')
        subtype = fmt[24:40]
        if subtype[4:] != bytes.fromhex('00001000800000aa00389b71'):
            raise ValueError('Unsupported extensible WAV subtype')
        tag = int.from_bytes(subtype[:4], 'little')
        valid = int.from_bytes(fmt[18:20], 'little')
        if not 0 < valid <= bits:
            raise ValueError('Invalid valid-bits field')
    width = bits // 8
    if not (1 <= channels <= 32 and 1 <= rate <= 768000 and bits % 8 == 0 and
            align == channels * width and byte_rate == rate * align and align > 0 and data[1] % align == 0):
        raise ValueError('Invalid WAV layout')
    if not (tag == 1 and width in (2, 3, 4) or tag == 3 and width in (4, 8)):
        raise ValueError('Use PCM 16/24/32 bit or IEEE float WAV')
    if tag == 3 and valid != bits:
        raise ValueError('Invalid floating-point valid-bits field')
    return tag, channels, width, rate, data[0], data[1] // align, valid


def measure(path, start, seconds):
    with open(path, 'rb') as wav:
        tag, channels, width, rate, offset, frames, valid = wav_layout(wav)
        first, count = round(start * rate), round(seconds * rate)
        if first < 0 or count <= 0 or first + count > frames:
            raise ValueError(f'{path.name}: requested measurement window is outside recording')
        wav.seek(offset + first * channels * width)
        sums = [0.0] * channels; peaks = [0.0] * channels; clips = [0] * channels
        full = 1 << (width * 8 - 1)
        left = count
        while left:
            n = min(left, 4096)
            data = wav.read(n * channels * width)
            if len(data) != n * channels * width:
                raise ValueError('Truncated WAV data')
            for i in range(0, len(data), width):
                c = (i // width) % channels
                if tag == 3:
                    v = struct.unpack_from('<f' if width == 4 else '<d', data, i)[0]
                    if not math.isfinite(v) or abs(v) > 1e6:
                        raise ValueError('Invalid floating-point audio sample')
                    clipped = abs(v) >= 1.0
                else:
                    sample = int.from_bytes(data[i:i+width], 'little', signed=True)
                    v = sample / full
                    # WAVEFORMATEXTENSIBLE PCM stores valid bits left-aligned.
                    step = 1 << (width * 8 - valid)
                    clipped = sample <= -full or sample >= full-step
                sums[c] += v*v; peaks[c] = max(peaks[c], abs(v))
                clips[c] += int(clipped)
            left -= n
        rms = [math.sqrt(v/count) for v in sums]
        if any(v < 1e-5 for v in rms):
            raise ValueError(f'{path.name}: silent or too quiet channel; cannot compare reliably')
        return (channels, rate), rms, peaks, clips


def compare(off, on, expected, start_off=0, start_on=0, seconds=5, tolerance=0.25):
    if off.resolve() == on.resolve():
        raise ValueError('Use two separate recordings.')
    if not all(math.isfinite(x) for x in (expected,start_off,start_on,seconds,tolerance)) or tolerance <= 0:
        raise ValueError('Invalid measurement parameters.')
    a, b = measure(off,start_off,seconds), measure(on,start_on,seconds)
    if a[0] != b[0]:
        raise ValueError('Channel count and sampling rates must match.')
    lines = [f'Expected correction: {expected:+.3f} dB; tolerance: {tolerance:.3f} dB',
             f'Capture: {a[0][0]} channels, {a[0][1]} Hz, {seconds:g} s',
             'Measured RMS ratio (not integrated LUFS or true peak):']
    ok = True
    for i, (x,y) in enumerate(zip(a[1],b[1])):
        delta = 20*math.log10(y/x)
        clipped = a[3][i] + b[3][i]
        match = abs(delta-expected) <= tolerance and clipped == 0
        ok &= match
        lines.append(f'Channel {i+1}: {delta:+.3f} dB; sample peak OFF/ON {20*math.log10(a[2][i]):.2f}/{20*math.log10(b[2][i]):.2f} dBFS; full-scale/over-range samples OFF/ON {a[3][i]}/{b[3][i]}; {"PASS" if match else "FAIL"}')
    lines += ['RESULT: '+('PASS' if ok else 'FAIL'), 'Valid only for aligned identical passages, unchanged system/app volume and identical capture settings.']
    return ok, '\n'.join(lines)+'\n'


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--off',type=Path,required=True); p.add_argument('--on',type=Path,required=True)
    p.add_argument('--expected-db',type=float,required=True); p.add_argument('--start-off',type=float,default=0)
    p.add_argument('--start-on',type=float,default=0); p.add_argument('--seconds',type=float,default=5)
    p.add_argument('--tolerance-db',type=float,default=.25); p.add_argument('--log',type=Path,required=True)
    a=p.parse_args()
    try:
        if a.log.resolve() in (a.off.resolve(),a.on.resolve()): raise ValueError('Log must not overwrite audio.')
        ok, text=compare(a.off,a.on,a.expected_db,a.start_off,a.start_on,a.seconds,a.tolerance_db)
        a.log.write_text(text,encoding='utf-8'); print(text,end=''); return 0 if ok else 1
    except (OSError,ValueError,wave.Error,EOFError) as e:
        print(f'ERROR: {e}',file=sys.stderr); return 2

if __name__ == '__main__': sys.exit(main())
