"""Static source coverage. Does not replace Qt runtime/visual tests."""
from pathlib import Path
import re
import unittest
from tempfile import TemporaryDirectory
from qml_source_scope import production_qml_files
ROOT = Path(__file__).resolve().parents[1]
BUTTON = ROOT / 'qml/Components/ModernButton.qml'
def read(name):
    return (ROOT / name).read_text(encoding='utf-8')
class ButtonStyle(unittest.TestCase):
    def test_no_default_action_buttons(self):
        for path in production_qml_files(ROOT):
            if path == BUTTON:
                continue
            code = path.read_text(encoding='utf-8')
            self.assertIsNone(re.search(r'\b(?:Button|ToolButton|RoundButton|DelayButton)\s*\{', code), str(path))
        self.assertIn('Basic.Button {', BUTTON.read_text(encoding='utf-8'))
    def test_source_scope_with_in_tree_build(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            sources = ['Main.qml', 'qml/Components/ModernButton.qml',
                       'qml/Pages/Nested/NewPage.qml']
            generated = ['build-mingw-ucrt64/qml-test-imports/YaMusic/ModernButton.qml',
                         'build/YaMusic/Pages/NewPage.qml',
                         'portable-mingw/runtime/qml/QtQuick/Controls/Button.qml',
                         'tests/qml_runtime/tst_modern_button.qml']
            for name in sources + generated:
                path = root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text('Basic.Button {}', encoding='utf-8')
            self.assertEqual({p.relative_to(root).as_posix() for p in production_qml_files(root)},
                             set(sources))
    def test_pages(self):
        for page, minimum in {'HomePage':5, 'ReleasesPage':4, 'LocalMusicPage':2,
                              'SettingsPage':12,'LoginPage':2,'ArtistPage':1,'SearchPage':1}.items():
            self.assertGreaterEqual(read(f'qml/Pages/{page}.qml').count('ModernButton {'), minimum, page)
        self.assertNotIn('component ActionButton:', read('qml/Pages/HomePage.qml'))
        self.assertIn('playAllReleases()', read('qml/Pages/ReleasesPage.qml'))
        self.assertIn('aiSelfTest()', read('qml/Pages/SettingsPage.qml'))
        self.assertIn('controller.aiEvents', read('qml/Pages/SettingsPage.qml'))
        obsolete = ROOT / 'qml/Pages/AiControlPage.qml'
        self.assertFalse(obsolete.exists(),
                         f'Obsolete source file: {obsolete}. AI controls moved to Settings in 0.18.20. '
                         'Move this file outside the source tree or extract the new archive into an empty directory.')
        self.assertNotIn('Pages/AiControlPage.qml', read('CMakeLists.txt'))
        self.assertIn('Pages/LocalMusicPage.qml', read('CMakeLists.txt'))
        self.assertIn('localMusic', read('qml/Components/Sidebar.qml'))
    def test_confirmation_delegates(self):
        for file in production_qml_files(ROOT):
            code = file.read_text(encoding='utf-8')
            self.assertEqual(len(re.findall(r'\bstandardButtons:', code)),
                             code.count('footer: DialogButtonBox { delegate: ModernButton {} }'), str(file))
    def test_states_and_registration(self):
        code = BUTTON.read_text(encoding='utf-8')
        for token in ['radius: 12', 'control.enabled', 'control.down', 'control.hovered',
                      'control.visualFocus', 'Qt.StrongFocus', 'AppTheme.dark', 'control.checked',
                      'control.destructive', 'Text.ElideRight']:
            self.assertIn(token, code)
        self.assertIn('Components/ModernButton.qml', read('CMakeLists.txt'))
        self.assertIn('NAME modern_buttons', read('CMakeLists.txt'))
        self.assertRegex(read('CMakeLists.txt'), r'project\s*\(\s*YaMusic\s+VERSION\s+\d+\.\d+\.\d+')
        self.assertIn('Qt.application.version', read('Main.qml'))
    def test_checkboxes_use_shared_theme(self):
        component = ROOT / 'qml/Components/ModernCheckBox.qml'
        for path in production_qml_files(ROOT):
            if path != component:
                self.assertIsNone(re.search(r'\bCheckBox\s*\{', path.read_text(encoding='utf-8')), str(path))
        code = component.read_text(encoding='utf-8')
        for token in ['Basic.CheckBox {', 'radius: 4', 'implicitWidth: 20',
                      'AppTheme.textPrimary', 'AppTheme.textSecondary',
                      'control.checked', 'control.visualFocus', 'Text.Wrap', 'Qt.StrongFocus']:
            self.assertIn(token, code)
        self.assertEqual(read('qml/Pages/SettingsPage.qml').count('ModernCheckBox {'), 18)
        self.assertIn('Components/ModernCheckBox.qml', read('CMakeLists.txt'))
        self.assertIn('get_filename_component(_name "${_file}" NAME_WE)', read('CMakeLists.txt'))
        self.assertIn('${_name} 1.0 ${_rel}', read('CMakeLists.txt'))

    def test_comboboxes_use_shared_theme(self):
        component = ROOT / 'qml/Components/ModernComboBox.qml'
        for path in production_qml_files(ROOT):
            if path != component:
                self.assertIsNone(re.search(r'\bComboBox\s*\{', path.read_text(encoding='utf-8')), str(path))
        code = component.read_text(encoding='utf-8')
        for token in ['Basic.ComboBox {', 'Basic.ItemDelegate {', 'radius: 12',
                      'AppTheme.textPrimary', 'AppTheme.textDisabled', 'control.visualFocus',
                      'control.delegateModel', 'control.textAt(index)', 'Qt.StrongFocus']:
            self.assertIn(token, code)
        self.assertEqual(read('qml/Pages/SettingsPage.qml').count('ModernComboBox {'), 8)
        self.assertIn('objectName: "miniThemeSelector"', read('qml/Pages/SettingsPage.qml'))
        self.assertIn('Components/ModernComboBox.qml', read('CMakeLists.txt'))
        self.assertIn('get_filename_component(_name "${_file}" NAME_WE)', read('CMakeLists.txt'))
        self.assertIn('${_name} 1.0 ${_rel}', read('CMakeLists.txt'))

    def test_no_upstream_update_channel(self):
        source = read('src/Core/UpdateController.cpp')
        self.assertNotIn('m_checker->check()', source)
        self.assertIn('m_autoCheckEnabled = false', source)
        settings = read('qml/Pages/SettingsPage.qml')
        self.assertNotIn('checkForUpdates()', settings)
        self.assertIn('Канал обновлений этой версии пока не настроен', settings)

    def test_normalization_keeps_db_and_padding(self):
        code = read('qml/Components/NowPlayingBar.qml')
        part = code[code.index('id: normalizationButton'):code.index('id: volumeSlider')]
        for token in ['normalizationDisplay', 'normalizationState', 'checkable: true',
                      'normalizationEnabled = checked', 'leftPadding: 2', 'bottomPadding: 2']:
            self.assertIn(token, part)
if __name__ == '__main__':
    unittest.main(verbosity=2)
