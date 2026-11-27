import importlib.util
import os
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location('build_tree_guard', Path(__file__).resolve().parents[1] / 'scripts/build_tree_guard.py')
guard = importlib.util.module_from_spec(spec)
spec.loader.exec_module(guard)


class BuildTreeGuard(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='YaMusic build guard ')
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        (self.root / 'CMakeLists.txt').write_text('project(YaMusic)')
        (self.root / 'src').mkdir()
        self.source = self.root / 'src/helper.cpp'
        self.source.write_text('old')
        self.build = self.root / guard.BUILD

    def prepare(self, toolchain='Qt6 GCC'):
        return guard.prepare(self.root, toolchain)

    def test_legacy_and_changed_bytes_even_with_older_timestamp(self):
        self.build.mkdir()
        (self.build / 'CMakeCache.txt').write_text('CMAKE_PROJECT_NAME:STATIC=YaMusic\n')
        (self.build / 'helper.obj').write_bytes(b'old object')
        _, backup = self.prepare()
        self.assertEqual((backup / 'helper.obj').read_bytes(), b'old object')
        self.assertFalse((self.build / 'helper.obj').exists())
        (self.build / 'helper.obj').write_bytes(b'new object')
        old = self.source.stat().st_mtime
        self.source.write_text('new')
        os.utime(self.source, (old - 3600, old - 3600))
        _, backup2 = self.prepare()
        self.assertNotEqual(backup, backup2)
        self.assertFalse((self.build / 'helper.obj').exists())
        self.assertEqual((backup2 / 'helper.obj').read_bytes(), b'new object')

    def test_identical_content_and_timestamp_changes_reuse(self):
        key, _ = self.prepare()
        (self.build / 'helper.obj').write_bytes(b'keep')
        os.utime(self.source, None)
        (self.root / 'README.md').write_text('docs')
        self.assertEqual(self.prepare(), (key, None))
        self.assertEqual((self.build / 'helper.obj').read_bytes(), b'keep')

    def test_toolchain_and_source_inventory_changes(self):
        self.prepare()
        self.assertIsNotNone(self.prepare('Qt7 GCC')[1])
        extra = self.root / 'src/extra.h'
        extra.write_text('added')
        self.assertIsNotNone(self.prepare('Qt7 GCC')[1])
        extra.unlink()
        self.assertIsNotNone(self.prepare('Qt7 GCC')[1])

    def test_unknown_directory_not_moved_or_deleted(self):
        self.build.mkdir()
        (self.build / 'personal.txt').write_text('keep')
        with self.assertRaises(ValueError):
            self.prepare()
        self.assertEqual((self.build / 'personal.txt').read_text(), 'keep')

    def test_portable_and_other_build_untouched(self):
        self.prepare()
        for name in ('portable-mingw', 'build-mingw-static'):
            folder = self.root / name
            folder.mkdir()
            (folder / 'payload').write_text('keep')
        self.source.write_text('changed')
        self.prepare()
        for name in ('portable-mingw', 'build-mingw-static'):
            self.assertEqual((self.root / name / 'payload').read_text(), 'keep')


if __name__ == '__main__':
    unittest.main(verbosity=2)
