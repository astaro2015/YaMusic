import QtQuick
import QtTest
import YaMusic 1.0

Item {
    id: scene
    width: 1100; height: 720
    QtObject {
        id: catalog
        property var podcastItems: []
        property string podcastQuery: ""
        property string podcastStatus: ""
        property bool podcastBusy: false
        property bool podcastMore: true
        property bool podcastAuthenticated: true
        property int requested: 0
        property int ensureCalls: 0
        function ensurePodcasts() { ++ensureCalls }
        function searchPodcasts(query) { podcastQuery = query; podcastItems = [] }
        function loadMorePodcasts() { ++requested }
        signal podcastCatalogChanged()
    }
    QtObject {
        id: fake
        property var personalController: QtObject { property var podcastCatalog: catalog }
        property var podcasts: []
        property string openedAlbum: ""
        function loadAlbum(id) { openedAlbum = id }
    }
    Item {
        id: host
        width: 900; height: 560
        PodcastsPage { id: page; anchors.fill: parent; controller: fake }
    }
    TestCase {
        name: "Podcasts"
        when: windowShown
        function makeCards(count) {
            let out = []
            for (let i = 1; i <= count; ++i)
                out.push({id: String(i), title: "Подкаст " + i, description: "Описание", trackCount: i})
            return out
        }
        function init() {
            catalog.podcastQuery = ""; catalog.podcastItems = []; catalog.podcastMore = true
            catalog.podcastBusy = false; catalog.requested = 0; fake.openedAlbum = ""
        }
        function test_catalog() {
            const grid = findChild(page, "podcastGrid")
            verify(grid && grid.clip && grid.height > 100)
            catalog.podcastItems = makeCards(40)
            tryCompare(grid, "count", 40)
            grid.positionViewAtIndex(12, GridView.Beginning)
            tryVerify(function() { return grid.contentY > 0 })
            const before = grid.contentY
            catalog.podcastItems = makeCards(80)
            tryCompare(grid, "count", 80)
            verify(Math.abs(grid.contentY - before) < 2)
            const more = findChild(page, "podcastMoreButton")
            verify(more.enabled)
            mouseClick(more)
            compare(catalog.requested, 1)
            catalog.podcastBusy = true
            tryCompare(more, "enabled", false)
            grid.positionViewAtBeginning()
            tryVerify(function() { return grid.itemAtIndex(0) !== null })
            mouseClick(grid.itemAtIndex(0))
            compare(fake.openedAlbum, "1")
            for (const w of [600, 900, 1100]) {
                host.width = w
                tryVerify(function() {
                    const point = grid.mapToItem(page,0,0)
                    return point.x >= 0 && point.y >= 0 && point.y + grid.height <= page.height && point.x + grid.width <= page.width
                })
            }
        }
        function test_search() {
            const input = findChild(page, "podcastSearchField")
            input.text = "Наука"
            mouseClick(findChild(page, "podcastSearchButton"))
            compare(catalog.podcastQuery, "Наука")
        }
    }
}
