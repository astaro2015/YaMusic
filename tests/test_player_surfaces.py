import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def read(rel):
    return (ROOT / rel).read_text(encoding="utf-8")

class PlayerSurfaceTests(unittest.TestCase):
    def test_mini_player_uses_opaque_panel(self):
        text = read("qml/Components/MiniPlayer.qml")
        self.assertIn('color: AppTheme.panel', text)
        self.assertNotIn('Qt.rgba(root.playerAccent.r, root.playerAccent.g, root.playerAccent.b, 0.18)', text)
        self.assertNotIn('AppTheme.macchiato', text)
        # Vinyl-style spinning art is intentional; preserve it.
        for token in ['image://yandex/circle/', 'id: spinAnim', 'loops: Animation.Infinite',
                      'running: root.hasTrack && root.playing', 'id: discHole', 'radius: width / 2']:
            self.assertIn(token, text)
    def test_now_playing_bar_uses_opaque_panel(self):
        text = read("qml/Components/NowPlayingBar.qml")
        self.assertIn('color: AppTheme.panel', text)
        self.assertNotIn('Qt.rgba(root.playerAccent.r, root.playerAccent.g, root.playerAccent.b, 0.09)', text)
    def test_now_playing_cover_has_nontransparent_backplate(self):
        self.assertIn('color: AppTheme.panelSecondary', read("qml/Components/NowPlayingBar.qml"))

if __name__ == '__main__':
    unittest.main(verbosity=2)
