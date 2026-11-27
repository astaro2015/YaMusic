import QtQuick
import QtQuick.Shapes
import YaMusic 1.0

// Concept A: original rounded 24-unit vector glyphs, theme-controlled.
Item {
    id: root

    property string glyph: ""
    property color color: AppTheme.textPrimary
    property real size: 20
    property real strokeWidth: 2.0

    readonly property bool filled: root.glyph === "play" || root.glyph === "pause" || root.glyph === "heartFilled"

    readonly property string pathData:
        (glyphMap[root.glyph] || []).join(" ")

    implicitWidth: root.size
    implicitHeight: root.size
    width: implicitWidth
    height: implicitHeight

    readonly property var glyphMap: ({
        play: ["M8 5.3Q7 4.7 7 6v12q0 1.3 1 .7l10-6q1-.7 0-1.4z"],
        pause: ["M7.5 5h2.3q.7 0 .7.7v12.6q0 .7-.7.7H7.5q-.7 0-.7-.7V5.7q0-.7.7-.7z M14.2 5h2.3q.7 0 .7.7v12.6q0 .7-.7.7h-2.3q-.7 0-.7-.7V5.7q0-.7.7-.7z"],
        next: ["M18.5 5v14 M5.5 5.5l9 6.5-9 6.5"],
        prev: ["M5.5 5v14 M18.5 5.5 9.5 12l9 6.5"],
        shuffle: ["M3.5 6h2.8c4.2 0 6 12 10.4 12h3.8 M17 14.5l3.5 3.5-3.5 3.5 M3.5 18h2.8c1.6 0 2.8-1.7 4-4 M13.7 10c1.1-2.4 2.4-4 4-4h2.8 M17 2.5 20.5 6 17 9.5"],
        repeat: ["M17 3.8 20.5 7.3 17 10.8 M20.5 7.3H8A4.5 4.5 0 0 0 3.5 11.8 M7 20.2 3.5 16.7 7 13.2 M3.5 16.7H16a4.5 4.5 0 0 0 4.5-4.5"],
        repeatOne: ["M17 3.8 20.5 7.3 17 10.8 M20.5 7.3H8A4.5 4.5 0 0 0 3.5 11.8 M7 20.2 3.5 16.7 7 13.2 M3.5 16.7H16a4.5 4.5 0 0 0 4.5-4.5 M11 10.8l1.5-1.2v4.8"],
        chevronLeft: ["M15 5.5 8.5 12l6.5 6.5"],
        chevronRight: ["M9 5.5l6.5 6.5L9 18.5"],
        chevronDown: ["M5.5 9 12 15.5 18.5 9"],
        heart: ["M12 20.5C9.4 18.6 3.1 14.4 3.1 9.5c0-4.7 5.7-6.2 8.9-2 3.2-4.2 8.9-2.7 8.9 2 0 4.9-6.3 9.1-8.9 11z"],
        heartFilled: ["M12 20.5C9.4 18.6 3.1 14.4 3.1 9.5c0-4.7 5.7-6.2 8.9-2 3.2-4.2 8.9-2.7 8.9 2 0 4.9-6.3 9.1-8.9 11z"],
        heartOff: ["M4.6 8.1C2.5 11.7 6.4 16.1 12 20.2l3.1-2.3 M8 5.7c1.5.1 2.9.9 4 2 3.3-4.1 8.6-2.5 8.6 1.8 0 1.8-1 3.6-2.5 5.2 M3.5 3.5l17 17"],
        lyrics: ["M3.5 5.5h11 M9 5.5v13 M13.5 11h7 M13.5 15h7 M13.5 19h7"],
        queue: ["M4 5.5h16 M4 11h16 M4 16.5h8 M16 14.5v7l5-3.5z"],
        expand: ["M4 9V4h5 M15 4h5v5 M20 15v5h-5 M9 20H4v-5"],
        mini: ["M5.5 5h13A2.5 2.5 0 0 1 21 7.5v9a2.5 2.5 0 0 1-2.5 2.5h-13A2.5 2.5 0 0 1 3 16.5v-9A2.5 2.5 0 0 1 5.5 5z M13 12h5v4h-5z"],
        close: ["M6 6l12 12 M18 6 6 18"],
        note: ["M9 17V5.5l10-2v11.2 M9 17c0 1.5-1.5 2.6-3.3 2.6S3 18.8 3 17.5 4.5 15 6.2 15c1.6 0 2.8.8 2.8 2z M19 14.7c0 1.5-1.5 2.6-3.3 2.6S13 16.5 13 15.2s1.5-2.5 3.2-2.5c1.6 0 2.8.8 2.8 2z"],
        artist: ["M15.5 8a3.5 3.5 0 1 1-7 0 3.5 3.5 0 0 1 7 0z M4.5 20v-1.3a7.5 5 0 0 1 15 0V20z"],
        home: ["M3.3 10.1 11.1 3.9q.9-.7 1.8 0l7.8 6.2v9a1.2 1.2 0 0 1-1.2 1.2h-4.1v-5.8a1 1 0 0 0-1-1h-4.8a1 1 0 0 0-1 1v5.8H4.5a1.2 1.2 0 0 1-1.2-1.2z"],
        wave: ["M3 8.5c2-2.8 4.5-3.1 6.9-.7s4.4 3.2 6.8.8c1.6-1.6 2.9-2 4.3-1.4 M3 15.6c2-2.8 4.5-3.1 6.9-.7s4.4 3.2 6.8.8c1.6-1.6 2.9-2 4.3-1.4"],
        chart: ["M5 18V10 M12 20V4 M19 16V8"],
        genre: ["M3.2 13v-1a8.8 8.8 0 0 1 17.6 0v1 M3.2 13.2h2.4a2 2 0 0 1 2 2v3.7H5.4a2.2 2.2 0 0 1-2.2-2.2z M20.8 13.2h-2.4a2 2 0 0 0-2 2v3.7h2.2a2.2 2.2 0 0 0 2.2-2.2z"],
        station: ["M3 14.5a9 9 0 0 1 18 0 M6.8 14.5a5.2 5.2 0 0 1 10.4 0 M12 12.7a1.8 1.8 0 1 0 0 3.6 1.8 1.8 0 1 0 0-3.6z"],
        podcast: ["M9 5a3 3 0 0 1 6 0v5.8a3 3 0 0 1-6 0z M5.3 10.3v.8a6.7 6.7 0 0 0 13.4 0v-.8 M12 17.8v3 M8.7 21h6.6"],
        search: ["M10.1 3.2a6.9 6.9 0 1 0 0 13.8 6.9 6.9 0 1 0 0-13.8z M15.1 15.1l5.5 5.5"],
        playlist: ["M3.5 5.5h17 M3.5 10.5H16 M3.5 15.5h7 M15.5 13.2l5.4 3.4-5.4 3.4z"],
        stats: ["M4 4.5V19a1 1 0 0 0 1 1h15 M8.5 15.5v-4 M13 15.5V7 M17.5 15.5v-6"],
        settings: ["M9.94 5.10 L10.57 4.94 L10.79 2.78 L13.21 2.78 L13.43 4.94 L14.06 5.10 L15.42 5.67 L15.98 6.00 L17.67 4.63 L19.37 6.33 L18.00 8.02 L18.33 8.58 L18.90 9.94 L19.06 10.57 L21.22 10.79 L21.22 13.21 L19.06 13.43 L18.90 14.06 L18.33 15.42 L18.00 15.98 L19.37 17.67 L17.67 19.37 L15.98 18.00 L15.42 18.33 L14.06 18.90 L13.43 19.06 L13.21 21.22 L10.79 21.22 L10.57 19.06 L9.94 18.90 L8.58 18.33 L8.02 18.00 L6.33 19.37 L4.63 17.67 L6.00 15.98 L5.67 15.42 L5.10 14.06 L4.94 13.43 L2.78 13.21 L2.78 10.79 L4.94 10.57 L5.10 9.94 L5.67 8.58 L6.00 8.02 L4.63 6.33 L6.33 4.63 L8.02 6.00 L8.58 5.67 Z M15.1 12a3.1 3.1 0 1 1-6.2 0 3.1 3.1 0 0 1 6.2 0z"],
        normalization: ["M12 2.8v6 M9 5.8l3 3 3-3 M12 21.2v-6 M9 18.2l3-3 3 3 M2.8 12h6 M5.8 9l3 3-3 3 M21.2 12h-6 M18.2 9l-3 3 3 3"],
        sport: ["M8 12h8 M4 8.8v6.4 M7.5 6v12 M16.5 6v12 M20 8.8v6.4 M2 12h2 M20 12h2"],
        localMusic: ["M3 7a2 2 0 0 1 2-2h4l2.2 2H19a2 2 0 0 1 2 2v9a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z M14.5 15.5v-5l3 1.2 M14.5 15.5c0 1.1-1 2-2.3 2s-2.2-.6-2.2-1.6 1-1.8 2.3-1.8c1.2 0 2.2.6 2.2 1.4z"],
        aiControl: ["M12 3.1 20 6.5v5c0 4.1-3.5 7.4-8 9.4-4.5-2-8-5.3-8-9.4v-5z M8.4 12l2.4 2.4 4.8-4.8"],
        download: ["M12 3.5V15 M7.5 10.5 12 15l4.5-4.5 M4.5 19.5h15"],
        downloadBusy: ["M12 3a9 9 0 1 1-6.4 2.6 M12 7v5l3 2"],
        downloadDone: ["M4.5 19.5h15 M6.5 10.5l3.5 3.5 7.5-7.5"],
        downloadError: ["M12 3 21 19H3z M12 8.5v4.5 M12 16v.2"],
        volume: ["M3 9h4l5-4v14l-5-4H3z M15.5 8a5.5 5.5 0 0 1 0 8 M18 5a9.5 9.5 0 0 1 0 14"],
        volumeOff: ["M3 9h4l5-4v14l-5-4H3z M15.5 9l5.5 6 M21 9l-5.5 6"],
        add: ["M12 4.5v15 M4.5 12h15"],
        check: ["M5 12.5l4.5 4.5L19 7.5"],
        edit: ["M4.5 19.5l4-.8L20 7.2 16.8 4 5.3 15.5z M14.5 6.3l3.2 3.2"],
        delete: ["M4 6.5h16 M9 6.5V4h6v2.5 M6 6.5l1 13h10l1-13 M10 10v6 M14 10v6"],
        more: ["M5 12h.2 M11.9 12h.2 M18.8 12h.2"]
    })

    Shape {
        anchors.centerIn: parent

        width: 24
        height: 24

        antialiasing: true
        smooth: true

        transform: Scale {
            origin.x: 12
            origin.y: 12
            xScale: root.width / 24
            yScale: root.height / 24
        }

        ShapePath {
            strokeWidth: root.strokeWidth
            joinStyle: ShapePath.RoundJoin
            capStyle: ShapePath.RoundCap

            strokeColor: root.filled ? "transparent" : root.color
            fillColor: root.filled ? root.color : "transparent"

            PathSvg { path: root.pathData }
        }
    }
}