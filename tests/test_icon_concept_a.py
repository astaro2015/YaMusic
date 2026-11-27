"""Static check of the actual QML vector registry and its literal consumers."""
from pathlib import Path
import re
import unittest
from qml_source_scope import production_qml_files
import struct
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]

class IconRegistry(unittest.TestCase):
    def test_registry(self):
        code = (ROOT / 'qml/Components/Icon.qml').read_text(encoding='utf-8')
        paths = re.findall(r'^\s*(\w+): \["([^"]+)"\]', code, re.M)
        self.assertEqual(len(paths), 45)
        self.assertEqual(len(dict(paths)), 45)
        for name, path in paths:
            self.assertTrue(path.startswith('M'), name)
            self.assertTrue(re.fullmatch(r'[MmLlHhVvCcSsQqTtAaZz0-9., +\-]+', path), name)
        registry = dict(paths)
        for f in production_qml_files(ROOT):
            for line in f.read_text(encoding='utf-8').splitlines():
                # Includes model entries and both branches of dynamic glyph expressions.
                if 'glyph:' in line and 'property string glyph:' not in line:
                    expr = line.split('glyph:',1)[1].split(';',1)[0].split('}',1)[0]
                    for g in re.findall(r'"([A-Za-z][A-Za-z0-9]*)"', expr):
                        self.assertIn(g, registry, f'{f}: {line}')
        for g in ['home','aiControl','localMusic','normalization','download','volume','volumeOff','heartOff']:
            self.assertIn(g, registry)

    def test_sidebar(self):
        sidebar = (ROOT / 'qml/Components/Sidebar.qml').read_text(encoding='utf-8')
        rows = re.findall(r'section: "(\w+)", glyph: "(\w+)"', sidebar)
        self.assertEqual(len(rows), 13)
        self.assertEqual(len(set(g for _, g in rows)), 13)
        self.assertIn(('localMusic', 'localMusic'), rows)
        self.assertNotIn(('aiControl', 'aiControl'), rows)
        self.assertIn('LocalIcons.Icon {', sidebar)
        self.assertIn('size: 22', sidebar)
        self.assertIn('objectName: "navIcon_"', sidebar)
        # The offline deployment probe must check exactly the actual navigation.
        main = (ROOT / 'main.cpp').read_text(encoding='utf-8')
        match = re.search(r'const QStringList sections\s*=\s*\{([^}]+)\}', main)
        self.assertIsNotNone(match, 'Missing deployment sidebar probe list')
        smoke_sections = re.findall(r'"(\w+)"', match.group(1))
        self.assertEqual(smoke_sections, [section for section, _ in rows],
                         'Deployment check and Sidebar.qml navigation differ')

    def test_app_icon(self):
        svg = ET.parse(ROOT / 'resources/YaMusic.svg').getroot()
        self.assertEqual(svg.attrib['viewBox'], '0 0 1024 1024')
        self.assertEqual((ROOT / 'resources/YaMusic.ico').read_bytes()[:4], b'\0\0\x01\0')
        self.assertEqual((ROOT / 'resources/YaMusic.icns').read_bytes()[:4], b'icns')
        ico = (ROOT / 'resources/YaMusic.ico').read_bytes()
        count = struct.unpack_from('<H', ico, 4)[0]
        sizes = set()
        for i in range(count):
            width, height, _, _, _, _, size, offset = struct.unpack_from('<BBBBHHII', ico, 6 + 16*i)
            sizes.add((width or 256, height or 256))
            self.assertLessEqual(offset+size, len(ico))
        self.assertTrue({(x,x) for x in (16,24,32,48,64,128,256)} <= sizes)
        cmake = (ROOT / 'CMakeLists.txt').read_text()
        self.assertIn('enable_language(RC)', cmake)
        self.assertIn('OBJECT_DEPENDS "${YAMUSIC_ICON_ICO}"', cmake)
        self.assertIn('target_sources(YaMusicLauncher PRIVATE "${YAMUSIC_RC}")', cmake)
        self.assertIn('app.setWindowIcon(appIcon)', (ROOT/'main.cpp').read_text())

if __name__ == '__main__':
    unittest.main(verbosity=2)
