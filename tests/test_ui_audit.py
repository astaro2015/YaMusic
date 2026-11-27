"""Source inventory and invariants, not a Qt runtime or rendering test."""
from pathlib import Path
import re
import unittest
from qml_source_scope import production_qml_files
from qml_binding_check import duplicate_bindings

ROOT = Path(__file__).resolve().parents[1]

def read(name):
    return (ROOT / name).read_text(encoding='utf-8')

class UiAudit(unittest.TestCase):
    def test_registered_source_inventory(self):
        cmake = read('CMakeLists.txt')
        registered = re.findall(r'"\$\{YAMUSIC_QML_ROOT\}/([^"\n]+\.qml)"', cmake)
        sources = {p.relative_to(ROOT / 'qml').as_posix() for p in (ROOT / 'qml').rglob('*.qml')}
        self.assertEqual(set(registered), sources)
        self.assertIn('"${YAMUSIC_ROOT}/Main.qml"', cmake)
        navigation = read('qml/Layout/NavigationController.qml')
        sidebar = read('qml/Components/Sidebar.qml')
        for section in re.findall(r'section: "(\w+)"', sidebar):
            self.assertIn(f'case "{section}":', navigation)
        for page in re.findall(r'\.\./Pages/([^"\n]+\.qml)', navigation):
            self.assertIn('Pages/' + page, sources)

    def test_shared_controls(self):
        for native, modern in [('TextField','ModernTextField'), ('Slider','ModernSlider'), ('Dialog','ModernDialog'), ('Menu','ModernMenu'), ('MenuItem','ModernMenuItem')]:
            component = ROOT / f'qml/Components/{modern}.qml'
            for path in production_qml_files(ROOT):
                if path == component:
                    continue
                self.assertIsNone(re.search(rf'\b{native}\s*\{{', path.read_text(encoding='utf-8')), str(path))
            self.assertIn('AppTheme.', component.read_text(encoding='utf-8'))
            self.assertIn(f'{modern} 1.0 {modern}.qml', read('CMakeLists.txt'))

    def test_rename_wiring(self):
        card = read('qml/Home/PersonalPlaylistsSection.qml')
        page = read('qml/Pages/PlaylistPage.qml')
        dialog = read('qml/Components/RenamePlaylistDialog.qml')
        self.assertIn('renamePlaylist(uid, kind, renameDialog.requestedName)', card)
        self.assertIn('renameCurrentPlaylist(renameDialog.requestedName)', page)
        self.assertNotIn('playlistCard.renameDialog', card)
        self.assertNotIn('playlistCard.cardMenu', card)
        self.assertIn('nameField.text.trim()', dialog)
        self.assertIn('nameField.text = root.newName', dialog)
        self.assertNotIn('text: "Слушать"', card)
        self.assertIn('visible: !playlistCard.isAlbumCard', card)
        self.assertIn('root.requestedName.length > 0', dialog)

    def test_track_titles_are_plain_text(self):
        for name in ['NowPlayingBar', 'ExpandedNowPlaying', 'MiniPlayer']:
            text = read(f'qml/Components/{name}.qml')
            self.assertRegex(text, r'textFormat: Text\.PlainText\s+(?:width: parent\.width\s+)?text: root\.hasTrack\s*\? (?:String\()?root\.controller\.currentTrackTitle', name)

    def test_no_duplicate_explicit_bindings(self):
        paths = list(production_qml_files(ROOT))
        paths += sorted((ROOT / 'tests/qml_runtime').glob('*.qml'))
        errors = []
        for path in paths:
            for name, first, second in duplicate_bindings(path.read_text(encoding='utf-8')):
                errors.append(f'{path.relative_to(ROOT)}:{second}: duplicate {name} (first at {first})')
        self.assertFalse(errors, '\n' + '\n'.join(errors))

    def test_duplicate_binding_checker(self):
        original = "Text {\n    textFormat: Text.PlainText\n    width: parent.width\n    textFormat: Text.PlainText\n}"
        self.assertEqual(duplicate_bindings(original), [('textFormat', 2, 4)])
        self.assertEqual(duplicate_bindings('Text { text: "a"; text: "b" }'), [('text', 1, 1)])
        self.assertEqual(duplicate_bindings('Rectangle {\n    property int value: 1\n    value: 2\n}'), [('value', 2, 3)])
        self.assertEqual(duplicate_bindings('''Item {
    Text { text: "{ text: false }" }
    Text { text: "different" }
    // width: 3
    /* width: 4 */
    width: 5
    Component.onCompleted: {
        const object = { text: "a" }
        const other = { text: "b" }
    }
}'''), [])

    def test_compact_top_navigation(self):
        layout = read('qml/Layout/MainLayout.qml')
        bar = read('qml/Layout/TopBar.qml')
        self.assertIn('topBarHeight: root.canGoBack ? topBar.barHeight : 0', layout)
        self.assertRegex(layout, r'height: root\.topBarHeight\s+visible: root\.canGoBack')
        self.assertIn('anchors.top: topBar.bottom', layout)
        self.assertIn('anchors.topMargin: 8', layout)
        self.assertIn('barHeight: 40', bar)
        self.assertIn('onClicked: root.backRequested()', bar)
        self.assertIn('onBackRequested: navigationController.goBack()', layout)

    def test_release_audio_copy(self):
        for name in ['SettingsPage', 'HelpContent']:
            text = read(f'qml/Pages/{name}.qml')
            self.assertNotRegex(text.lower(), r'эксперимент|experimental')
        settings = read('qml/Pages/SettingsPage.qml')
        self.assertIn('Bit-perfect до ЦАП требует проверки', settings)
        self.assertIn('Нет автоматического перехода в Shared', settings)

    def test_local_context_menu(self):
        menu = read('qml/Components/TrackContextMenu.qml')
        self.assertIn('!root.trackId.trim().toLowerCase().startsWith("local:")', menu)
        self.assertEqual(menu.count('enabled: root.onlineTrack'), 7)
        self.assertIn('root.controller.copyTrack(root.trackTitle, root.artist)', menu)

if __name__ == '__main__':
    unittest.main(verbosity=2)
