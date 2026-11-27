"""Exercise the actual packaging shell script on a synthetic windeployqt tree."""
from pathlib import Path
import subprocess
import tempfile
import unittest
import hashlib

SCRIPT = Path(__file__).resolve().parents[1] / 'scripts/organize_portable.sh'

class PortableLayout(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='YaMusic layout ')
        self.addCleanup(self.temp.cleanup)
        base = Path(self.temp.name)
        self.stage = base / 'portable stage'
        self.stage.mkdir()
        self.launcher = base / 'launcher.exe'
        self.launcher.write_bytes(b'launcher fixture')
        self.files = ['YaMusic.exe', 'ffmpeg.exe', 'ffprobe.exe', 'Qt6Core.dll',
                      'libavcodec.dll', 'libstdc++-6.dll', 'qt.conf', 'LICENSE', 'AUTHORS.md',
                      'platforms/qwindows.dll', 'multimedia/ffmpegmediaplugin.dll',
                      'tls/qopensslbackend.dll', 'imageformats/qjpeg.dll',
                      'qml/QtQuick/qmldir', 'qml/QtQuick/Controls/plugin.dll']
        for name in self.files:
            p = self.stage / name
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(name.encode())

    def run_script(self):
        return subprocess.run(['bash', SCRIPT.as_posix(), self.stage.as_posix(), self.launcher.as_posix()], capture_output=True)

    def test_move_preserves_payload(self):
        result = self.run_script()
        self.assertEqual(result.returncode, 0, result.stderr.decode())
        self.assertEqual({p.name for p in self.stage.iterdir()}, {'YaMusic.exe','runtime','LICENSE','AUTHORS.md'})
        self.assertEqual((self.stage/'YaMusic.exe').read_bytes(), self.launcher.read_bytes())
        for name in self.files:
            if name == 'qt.conf': continue
            if name in ('LICENSE','AUTHORS.md'): dest = self.stage/name
            elif name.startswith('qml/'): dest = self.stage/'runtime'/name
            elif '/' in name: dest = self.stage/'runtime/plugins'/name
            else: dest = self.stage/'runtime/bin'/name
            self.assertEqual(hashlib.sha256(dest.read_bytes()).digest(), hashlib.sha256(name.encode()).digest(), name)
        self.assertEqual((self.stage/'runtime/bin/qt.conf').read_text(), '[Paths]\nPrefix=..\nBinaries=bin\nLibraries=bin\nPlugins=plugins\nQmlImports=qml\n')
        self.assertTrue((self.stage/'runtime/bin/.yamusic-layout').is_file())

    def test_missing_dependency_rejected_before_move(self):
        (self.stage/'multimedia/ffmpegmediaplugin.dll').unlink()
        self.assertNotEqual(self.run_script().returncode, 0)
        self.assertFalse((self.stage/'runtime').exists())
        self.assertEqual((self.stage/'YaMusic.exe').read_bytes(), b'YaMusic.exe')

    def test_second_run_rejected(self):
        self.assertEqual(self.run_script().returncode, 0)
        self.assertNotEqual(self.run_script().returncode, 0)
        self.assertEqual((self.stage/'YaMusic.exe').read_bytes(), b'launcher fixture')

if __name__ == '__main__': unittest.main(verbosity=2)
