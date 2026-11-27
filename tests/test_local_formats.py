import re
import unittest
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]

def read(name):
    return (ROOT/name).read_text(encoding='utf-8')

class LocalFormats(unittest.TestCase):
    def test_extensions_match_ui_and_selection(self):
        qml=read('qml/Pages/LocalMusicPage.qml')
        source=read('src/Core/LocalMusic.h').split('inline bool localUrl',1)[0]
        cpp=set(re.findall(r'QStringLiteral\("([a-z0-9]+)"\)',source))
        ui=set(re.findall(r'"\*\.([a-z0-9]+)"',qml))
        self.assertEqual(cpp,{'flac','mp3','ape','wav','m4a','alac','wv','aac','ogg','oga','opus'})
        self.assertEqual(ui,cpp|{'cue'})
        native=read('src/NativeAudio/NativeOutputMain.cpp')
        self.assertIn('ape,wv',native)
        self.assertIn('AV_CODEC_ID_APE',native)
        self.assertIn('AV_CODEC_ID_ALAC',native)
        self.assertIn('AV_CODEC_ID_WAVPACK',native)
        self.assertIn('av_sample_fmt_is_planar(fmt)',native)
        self.assertIn('packExactValid',native)

    def test_cue_is_local_and_no_silent_fallback(self):
        controller=read('src/Core/AppController+Playback.cpp')
        playback=read('src/Playback/PlaybackController.cpp')
        service=read('src/Player/PlayerService.cpp')
        self.assertIn('cueStartFrame>=0 && !m_playerService->nativeOutput()',controller)
        self.assertIn('m_playerService->playLocalCue(track.localPath,track.cueStartFrame,track.cueEndFrame)',playback)
        self.assertIn('m_nativeCueStart=-1;m_nativeCueEnd=-1',service)
        self.assertIn('return track.isLocal() ? QString() : track.id;',read('src/Core/AppController.cpp'))
        self.assertIn('currentLocalTrackKey',read('qml/Pages/LocalMusicPage.qml'))
        self.assertIn('CUE endpoint exceeds decoded audio',read('src/NativeAudio/NativeOutputMain.cpp'))

    def test_local_browser_navigation_and_queue_indices(self):
        qml=read('qml/Pages/LocalMusicPage.qml')
        self.assertIn('headerPositioning: ListView.InlineHeader', qml)
        self.assertEqual(qml.count('header: ParentEntry {'),2)
        self.assertIn('showDotAndDotDot: false',qml)
        self.assertIn('acceptedButtons: Qt.BackButton | Qt.ForwardButton',qml)
        self.assertIn('locationHistory.slice(0, locationIndex + 1)',qml)
        self.assertIn('if (!location || !applyLocation(location)) return false',qml)
        self.assertNotIn('qsTr("Вверх")',qml)
        self.assertIn('return LocalMusic::normalizedFolder(folder)',read('src/Core/AppController+Playback.cpp'))
        self.assertIn('onClicked: if (entry.fileIsDir) root.navigate(entry.fileUrl); else root.playAt(entry.index)',qml)

    def test_local_browser_playing_marker_and_follow(self):
        qml=read('qml/Pages/LocalMusicPage.qml')
        self.assertIn('visible: entry.playing; audioPlaying: root.audioPlaying',qml)
        self.assertIn('visible: cueRow.playing; audioPlaying: root.audioPlaying',qml)
        self.assertIn('filesView.resumeFollowing()',qml)
        self.assertIn('cueView.resumeFollowing()',qml)
        self.assertIn('root.pathKey(filePath) === filesView.followKey',qml)
        self.assertIn('cueKey === cueView.followKey',qml)
        runtime=read('tests/qml_runtime/tst_local_browser.qml')
        self.assertIn('mouseClick(list, 30, 80, Qt.BackButton)',runtime)
        self.assertIn('mouseClick(list, 30, 80, Qt.ForwardButton)',runtime)
        self.assertIn('list.playingIndex === 79',runtime)
        self.assertIn('compare(fake.playCalls,before)',runtime)

if __name__=='__main__':
    unittest.main(verbosity=2)
