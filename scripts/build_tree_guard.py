"""Prevent stale Ninja objects when ZIP extraction preserves old mtimes.
Only manages the normal UCRT64 build tree; never deletes an existing tree.
"""
from pathlib import Path
import hashlib
import os
import sys

BUILD = 'build-mingw-ucrt64'
STAMP = '.yamusic-source-sha256-v1'
INPUT_DIRS = ('src', 'qml', 'resources', 'data', 'cmake', 'packaging', 'tests', 'scripts')
INPUT_FILES = ('CMakeLists.txt', 'CMakePresets.json', 'Main.qml', 'main.cpp', 'BUILD_MINGW_V3.bat', 'LICENSE', 'AUTHORS.md')


def fingerprint(root, toolchain):
    root = root.resolve()
    digest = hashlib.sha256()
    def add(data):
        digest.update(len(data).to_bytes(8, 'big'))
        digest.update(data)
    add(b'YaMusic build tree v1')
    add(os.fsencode(str(root)))
    add(toolchain.encode('utf-8'))
    files = [root / name for name in INPUT_FILES if (root / name).is_file()]
    for name in INPUT_DIRS:
        files.extend(p for p in (root / name).rglob('*') if p.is_file()
                     and '__pycache__' not in p.parts and p.suffix not in ('.pyc', '.pyo'))
    for path in sorted(files, key=lambda p: p.relative_to(root).as_posix()):
        add(path.relative_to(root).as_posix().encode('utf-8'))
        add(path.read_bytes())
    return digest.hexdigest()


def prepare(root, toolchain):
    root = root.resolve()
    if not (root / 'CMakeLists.txt').is_file():
        raise ValueError('Missing project CMakeLists.txt')
    key = fingerprint(root, toolchain)
    build = root / BUILD
    if build.is_symlink() or getattr(build, 'is_junction', lambda: False)():
        raise ValueError(f'Build path is a link: {build}')
    backup = None
    if build.exists():
        if not build.is_dir():
            raise ValueError(f'Build path is not a directory: {build}')
        stamp = build / STAMP
        if stamp.is_file() and stamp.read_text(encoding='ascii').strip() == key:
            return key, None
        if any(build.iterdir()):
            cache = build / 'CMakeCache.txt'
            known = stamp.is_file() or (cache.is_file() and
                    'CMAKE_PROJECT_NAME:STATIC=YaMusic' in cache.read_text(encoding='utf-8', errors='replace').splitlines())
            if not known:
                raise ValueError(f'Unrecognized build directory; move it manually: {build}')
            i = 1
            while True:
                backup = root / f'{BUILD}.previous-{i}'
                if not backup.exists() and not backup.is_symlink():
                    break
                i += 1
            build.rename(backup)
    build.mkdir(exist_ok=True)
    # The stamp describes inputs for this tree, not successful compilation.
    # A failed compile may be resumed with identical input bytes.
    temporary = build / (STAMP + '.tmp')
    temporary.write_text(key + '\n', encoding='ascii')
    temporary.replace(build / STAMP)
    return key, backup


if __name__ == '__main__':
    try:
        key, backup = prepare(Path(__file__).resolve().parents[1], sys.argv[1])
        print(f'[CHECK] Build source fingerprint: {key}')
        if backup:
            print(f'[INFO] Source/toolchain changed; starting a clean build. Previous tree: {backup}')
    except (OSError, ValueError, IndexError) as exc:
        print(f'[ERROR] Build tree guard: {exc}', file=sys.stderr)
        sys.exit(1)
