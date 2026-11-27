"""Static source wiring checks. Runtime behavior is covered separately by Qt tests."""
from pathlib import Path
import unittest
ROOT = Path(__file__).resolve().parents[1]

def read(name):
    return (ROOT / name).read_text(encoding='utf-8')

class PodcastCatalog(unittest.TestCase):
    def test_api_routes_and_pagination(self):
        src = read('src/Yandex/Personal/PersonalLanding.cpp')
        self.assertIn('"/landing3/podcasts"', src)
        self.assertIn('m_podcastIds.mid(m_podcastOffset, 40)', src)
        self.assertIn('query.addQueryItem("type", "podcast")', src)
        self.assertIn('query.addQueryItem("page", QString::number(m_podcastPage))', src)
        self.assertIn('m_podcastOffset += batch.size()', src)
        self.assertIn('PodcastCatalogParser::hasNext', src)

    def test_cancel_and_authentication(self):
        src = read('src/Yandex/Personal/PersonalLanding.cpp')
        self.assertIn('ReplySlot::cancel(m_podcastReply)', src)
        self.assertIn('reply != m_podcastReply', src)
        self.assertIn('token != m_auth->token()', src)
        self.assertIn('m_podcastSeen.clear()', src)
        self.assertIn('emit podcastsReceived({})', src)

    def test_ui_virtualization_and_navigation(self):
        qml = read('qml/Pages/PodcastsPage.qml')
        self.assertIn('readonly property bool fillHeight: true', qml)
        self.assertIn('GridView {', qml)
        self.assertIn('clip: true', qml)
        self.assertIn('cardModel.append(next)', qml)
        self.assertIn('root.controller.loadAlbum(podcastId)', qml)
        self.assertIn('root.catalog.loadMorePodcasts()', qml)
        self.assertIn('root.authenticated && root.more && !root.busy', qml)
        self.assertIn('currentAlbumPodcast', read('qml/Pages/AlbumPage.qml'))

if __name__ == '__main__':
    unittest.main()
