import QtQuick

// Static, style-specific face; the moving needle is a separate scene-graph item.
// All faces use the same read-only PCM level and truthful dBFS calibration.
Rectangle {
    id: root
    property int dialStyle: 3 // 3 Accuphase, 4 Yamaha, 5 McIntosh, 6 Marantz
    property string channelLabel: "LEFT"
    property bool available: false
    property real level: 0
    readonly property bool yamaha: dialStyle === 4
    readonly property bool mcintosh: dialStyle === 5
    readonly property bool marantz: dialStyle === 6
    readonly property real db: available && isFinite(level) && level > 0 ? Math.max(-50, Math.min(0, 20 * Math.log(level) / Math.LN10)) : -50
    readonly property real sweep: yamaha ? 40 : mcintosh ? 25 : marantz ? 41 : 65
    readonly property real pivotY: yamaha ? 262 : mcintosh ? 440 : 250
    readonly property real scaleRadius: yamaha ? 198 : mcintosh ? 345 : marantz ? 190 : 162
    readonly property bool outerLabels: mcintosh
    readonly property bool straightScale: yamaha || marantz
    readonly property real scaleY: yamaha ? 122 : 117
    readonly property real scaleLabelY: yamaha ? 64 : 55
    // Fixed physical length. The ray crosses the straight tick baseline,
    // but its tip follows an arc, just as on a mechanical meter.
    readonly property real needleLength: straightScale ? (pivotY - scaleY) / Math.cos(sweep * Math.PI / 180) + 1 : scaleRadius - 2
    // Straight scales are intersections of the actual needle rays with one
    // horizontal baseline, not a linear interpolation of screen positions.
    function scaleXAt(d, y) {
        return 175 + (pivotY - y) * Math.tan(angleForDb(d) * Math.PI / 180)
    }
    // Expand the useful -20..0 dBFS range without falsifying labels.
    function angleForDb(d) {
        return -sweep + 2 * sweep * (d <= -20 ? (d + 50) / 30 * 0.45 : 0.45 + (d + 20) / 20 * 0.55)
    }
    readonly property real angle: angleForDb(db)
    readonly property color ink: yamaha ? "#eee8d8" : mcintosh ? "#062f49" : marantz ? "#51321a" : "#614d32"
    readonly property color warningInk: yamaha ? "#ffab83" : mcintosh ? "#872f31" : "#bb4232"
    readonly property color needleInk: yamaha ? "#ee8969" : mcintosh ? "#07273a" : marantz ? "#5c341b" : "#34291e"
    radius: yamaha ? 0 : mcintosh ? 5 : marantz ? 4 : 9
    color: yamaha ? "#090909" : mcintosh ? "#080a0b" : marantz ? "#9e6429" : "#a18a5e"
    border.color: yamaha ? "#090909" : mcintosh ? "#171b1c" : marantz ? "#d2a15c" : "#b19b70"
    border.width: yamaha ? 0 : 1
    clip: true
    Rectangle {
        anchors.fill: parent; anchors.margins: root.marantz ? 6 : 8
        visible: !root.mcintosh && !root.yamaha
        radius: root.marantz ? 2 : 6
        gradient: Gradient {
            GradientStop { position: 0; color: root.marantz ? "#f1dfba" : "#f4e7bd" }
            GradientStop { position: 0.56; color: root.marantz ? "#e8c38b" : "#efdfb4" }
            GradientStop { position: 0.92; color: root.marantz ? "#f1ac45" : "#eddbad" }
            GradientStop { position: 1; color: root.marantz ? "#ffe6a2" : "#eddbad" }
        }
        border.width: 1
        border.color: root.marantz ? "#e8bc78" : "#cdbb8c"
    }
    Item {
        id: face
        width: 350; height: 280
        anchors.centerIn: parent
        scale: Math.max(0, Math.min((root.width - 16) / width, (root.height - 16) / height))
        Rectangle {
            visible: root.yamaha
            x: 0; y: 7; width: 350; height: 266; radius: 2
            gradient: Gradient {
                GradientStop { position: 0; color: "#28201b" }
                GradientStop { position: 0.19; color: "#100d0b" }
                GradientStop { position: 0.65; color: "#070707" }
                GradientStop { position: 1; color: "#151712" }
            }
        }
        Rectangle {
            visible: root.mcintosh
            x: 9; y: 45; width: 332; height: 171; radius: 4
            gradient: Gradient {
                GradientStop { position: 0; color: "#086aa8" }
                GradientStop { position: 0.35; color: "#04b6e9" }
                GradientStop { position: 0.72; color: "#16c5ef" }
                GradientStop { position: 1; color: "#057aaf" }
            }
            border.color: "#06446b"; border.width: 2
        }
        Canvas {
            id: scaleCanvas
            anchors.fill: parent
            onPaint: {
                const c = getContext("2d")
                c.clearRect(0, 0, width, height)
                const cx = 175, cy = root.pivotY, r = root.scaleRadius
                if (root.straightScale) {
                    const y = root.scaleY
                    if (root.yamaha) {
                        c.beginPath(); c.strokeStyle = root.ink; c.lineWidth = 1.8
                        c.moveTo(root.scaleXAt(-50, y)-8, y)
                        c.lineTo(root.scaleXAt(0, y)+8, y); c.stroke()
                    }
                    for (let d = -50; d <= 0; d += 2) {
                        const major = d % 10 === 0
                        const top = y - (major ? 20 : 10)
                        c.beginPath(); c.lineWidth = major ? 2.5 : 1.25
                        c.strokeStyle = d >= -4 ? root.warningInk : root.ink
                        c.moveTo(root.scaleXAt(d, y), y)
                        c.lineTo(root.scaleXAt(d, top), top); c.stroke()
                        if (major) {
                            c.fillStyle = d === 0 ? root.warningInk : root.ink
                            c.font = root.yamaha ? "12px sans-serif" : "14px sans-serif"
                            c.textAlign = "center"; c.textBaseline = "middle"
                            c.fillText(d === 0 ? "0" : "−" + Math.abs(d), root.scaleXAt(d, top), root.scaleLabelY)
                        }
                    }
                    if (root.marantz) {
                        c.beginPath(); c.lineWidth = 4; c.strokeStyle = root.warningInk
                        c.moveTo(root.scaleXAt(-4,y), y)
                        c.lineTo(root.scaleXAt(0,y), y); c.stroke()
                    }
                    return
                }
                const start = (270 - root.sweep) * Math.PI / 180
                const end = (270 + root.sweep) * Math.PI / 180
                c.beginPath(); c.strokeStyle = root.ink; c.lineWidth = root.mcintosh ? 2.8 : 1.7
                c.arc(cx, cy, r, start, end); c.stroke()
                for (let d = -50; d <= 0; d += 2) {
                    const a = (270 + root.angleForDb(d)) * Math.PI / 180
                    const major = d % 10 === 0
                    const inner = r - (major ? 20 : 10)
                    c.beginPath(); c.lineWidth = major ? 2.5 : 1.25
                    c.strokeStyle = d >= -4 ? root.warningInk : root.ink
                    c.moveTo(cx + r * Math.cos(a), cy + r * Math.sin(a))
                    c.lineTo(cx + inner * Math.cos(a), cy + inner * Math.sin(a)); c.stroke()
                    if (major) {
                        c.fillStyle = d === 0 ? root.warningInk : root.ink
                        c.font = root.mcintosh || root.yamaha ? "12px sans-serif" : "14px sans-serif"
                        c.textAlign = "center"; c.textBaseline = "middle"
                        const labelR = root.outerLabels ? r+14 : r-37
                        c.fillText(d === 0 ? "0" : "−" + Math.abs(d), cx + labelR * Math.cos(a), cy + labelR * Math.sin(a))
                    }
                }
            }
            Connections { target: root; function onDialStyleChanged() { scaleCanvas.requestPaint() } }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            y: root.yamaha ? 24 : root.mcintosh ? 22 : root.marantz ? 181 : 29
            text: root.yamaha || root.mcintosh ? root.channelLabel : "LEVEL"
            color: root.mcintosh ? "#7dce78" : root.ink
            font.pixelSize: root.yamaha ? 13 : root.mcintosh ? 14 : root.marantz ? 13 : 17
            font.letterSpacing: root.yamaha || root.mcintosh ? 2 : 4
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            y: root.yamaha ? 166 : root.mcintosh ? 167 : root.marantz ? 202 : 166
            text: root.yamaha || root.mcintosh ? "PCM LEVEL" : root.channelLabel
            color: root.ink
            font.pixelSize: root.yamaha ? 13 : root.mcintosh ? 16 : root.marantz ? 17 : 22
            font.letterSpacing: root.mcintosh ? 2 : 0
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            y: root.yamaha ? 186 : root.mcintosh ? 143 : root.marantz ? 224 : 196
            text: "dBFS"; color: root.ink; font.pixelSize: root.yamaha || root.mcintosh ? 12 : 15
        }
        // The blue dial has a hidden pivot below its glass; clip the moving line
        // to that glass, not to the full instrument or the surrounding panel.
        Item {
            id: needleClip
            x: root.mcintosh ? 11 : 0; y: root.mcintosh ? 47 : 0
            width: root.mcintosh ? 328 : 350; height: root.mcintosh ? 167 : 280
            clip: true
            Item {
                id: needle
                objectName: "levelNeedle"
                x: 175 - needleClip.x; y: root.pivotY - needleClip.y; width: 0; height: 0
                rotation: root.angle
                Behavior on rotation { enabled: root.available && root.visible; NumberAnimation { duration: root.angle > needle.rotation ? 65 : 150; easing.type: Easing.OutQuad } }
                Rectangle {
                    width: root.yamaha ? 1.8 : root.mcintosh ? 1.7 : root.marantz ? 1.8 : 2.7
                    x: -width/2; y: -root.needleLength; height: root.needleLength + 6
                    color: root.needleInk; antialiasing: true
                }
            }
        }
        Rectangle {
            visible: !root.mcintosh
            x: 166; y: root.pivotY-9; width: 18; height: 18; radius: 9
            color: root.yamaha ? "#5d615b" : root.ink
            border.color: root.yamaha ? "#c4c6b8" : root.ink
            antialiasing: true
        }
        Rectangle {
            visible: root.marantz
            x: 0; y: 274; width: 350; height: 3; color: "#fff0b0"; radius: 1
        }
    }
}
