import QtQuick
import QtQuick.Window
import QtTest
import YaMusic 1.0

Item {
    width: 800; height: 450
    QtObject {
        id: fake
        property var themeController: QtObject { property int miniTheme: 0; property int miniMeterMode: 0 }
        property var accentController: QtObject { property color playerAccent: "transparent" }
        property string currentTrackTitle: "Тестовая композиция"
        property string currentTrackId: "123"
        property string currentTrackCoverUri: ""
        property string currentTrackAlbumId: ""
        property var currentTrackArtists: [{id:"",name:"Тестовый исполнитель"}]
        property bool playing: true
        property real volume: 0.45
        property rect area: Qt.rect(0,0,1200,800)
        function miniWindowWorkArea(w) { return area }
        property bool currentTrackLiked: false
        property bool aiTopMatched: true
        property bool aiFlag: false
        property int aiRevision: 0
        property int dislikesRevision: 0
        property var playbackSettingsController: QtObject { property bool bitPerfectCandidate: true; property bool nativeOutput: false; property bool hardwareVolumeAvailable: false; property bool hardwareMuted: false }
        property int position: 10000
        property int duration: 60000
        property bool meterEnabled: false
        property bool exposedForTest: true
        readonly property bool miniMeterRendering: meterEnabled && exposedForTest
        property int meterReads: 0
        property bool mixEstimate: false
        function miniMeterMixEstimated() { return mixEstimate }
        function currentTrackIsAi() { return aiFlag }
        function currentAiReason() { return "Тестовая AI-отметка" }
        function isTrackDisliked(id) { return false }
        function setMiniMeterWindow(window, value) { meterEnabled = value }
        function miniMeterLevels() { meterReads++; return [0.5, 0.25] }
    }
    MiniPlayer { id: mini; controller: fake }
    AnalogLevelMeter { id: dial; width: 350; height: 136 }
    TestCase {
        name: "MiniMeter"
        when: windowShown
        function cleanup() {
            mini.hidePlayer(); fake.themeController.miniTheme = 0; fake.themeController.miniMeterMode = 0; fake.playing = true; fake.exposedForTest = true
            fake.accentController.playerAccent = "transparent"
            fake.area = Qt.rect(0,0,1200,800); mini.updateWorkArea()
            fake.currentTrackTitle = "Тестовая композиция"
            fake.currentTrackArtists = [{id:"",name:"Тестовый исполнитель"}]
            fake.mixEstimate = false
            fake.aiTopMatched = true; fake.aiFlag = false; fake.playbackSettingsController.bitPerfectCandidate = true
        }
        function test_transport_follows_player_color_in_all_themes() {
            mini.showPlayer()
            const button = findChild(mini.contentItem, "miniTransportButton3")
            const fill = findChild(mini.contentItem, "miniProgressFill")
            verify(fill)
            for (const theme of [0, 1, 2, 3, 4, 5, 6]) {
                fake.themeController.miniTheme = theme
                fake.accentController.playerAccent = "#142a51"
                compare(button.children[0].color, fake.accentController.playerAccent)
                compare(button.children[1].color, Qt.color("white"))
                const firstFill = String(fill.color)
                fake.accentController.playerAccent = "#ffc956"
                compare(button.children[0].color, fake.accentController.playerAccent)
                compare(button.children[1].color, Qt.color("black"))
                verify(firstFill !== String(fill.color),
                       "Progress stayed " + fill.color + " in theme " + theme)
            }
        }
        function test_vinyl_crops_disc_and_keeps_original_label_size() {
            for (const theme of [0,1,2]) {
                fake.themeController.miniTheme = theme
                mini.showPlayer()
                const disc = findChild(mini.contentItem,"miniDiscSlot")
                const label = findChild(mini.contentItem,"miniVinylLabel")
                compare(label.width,84)
                compare(label.height,84)
                compare(disc.width,184)
                compare(label.x,(disc.width-label.width)/2)
                verify(disc.parent.clip)
                verify(disc.y < 0 && disc.y + disc.height > disc.parent.height)
                const labelOrigin = label.mapToItem(disc.parent,0,0)
                verify(labelOrigin.y >= 0 && labelOrigin.y + label.height <= disc.parent.height)
                const grooves = findChild(mini.contentItem,"miniVinylGrooves")
                verify(!!grooves)
                compare(grooves.width,disc.width)
                fake.playing = false
                compare(grooves.animating,false)
                fake.playing = true
                compare(grooves.animating,true)
                const initialPhase = grooves.phase
                tryVerify(function() { return grooves.phase !== initialPhase })
                fake.playing = false
                const frozenPhase = grooves.phase
                wait(100)
                compare(grooves.phase,frozenPhase)
            }
        }
        function geometryProblem() {
            const card = findChild(mini.contentItem,"miniCard")
            const info = findChild(mini.contentItem,"miniInfoColumn")
            const transport = findChild(mini.contentItem,"miniTransportControls")
            const progress = findChild(mini.contentItem,"miniProgressTrack")
            const row = findChild(mini.contentItem,"miniMeterRow")
            const host = findChild(mini.contentItem,"meterControlsHost")
            const volume = findChild(mini.contentItem,"miniVolumeRow")
            const slider = findChild(mini.contentItem,"miniMeterVolume")
            const status = findChild(mini.contentItem,"miniMeterStatus")
            const expand = findChild(mini.contentItem,"miniExpandButton")
            const title = findChild(mini.contentItem,"miniTitleSlot")
            const artist = findChild(mini.contentItem,"miniArtistSlot")
            const badges = findChild(mini.contentItem,"miniBadgeSlot")
            const disc = findChild(mini.contentItem,"miniVinylViewport")
            const aiBadge = findChild(mini.contentItem,"miniAiBadge")
            const topBadge = findChild(mini.contentItem,"miniTopBadge")
            const bpBadge = findChild(mini.contentItem,"bitPerfectBadge")
            if (!(disc && aiBadge && topBadge && bpBadge && card && info && transport && progress && row && host && volume && slider && status && expand && title && artist && badges)) return "Missing item"
            function bounds(item, target) {
                const a = item.mapToItem(target,0,0), b = item.mapToItem(target,item.width,item.height)
                return {l:a.x,t:a.y,r:b.x,b:b.y}
            }
            function inside(b, w, h) { return b.l >= -0.5 && b.t >= -0.5 && b.r <= w+0.5 && b.b <= h+0.5 && b.r>b.l && b.b>b.t }
            function before(a,b) { return a.b <= b.t+0.5 }
            function overlap(a,b) { return Math.min(a.r,b.r)-Math.max(a.l,b.l)>0.5 && Math.min(a.b,b.b)-Math.max(a.t,b.t)>0.5 }
            function detail(item,target) { return item.objectName+" "+JSON.stringify(bounds(item,target)) }
            const i = bounds(info,card), t = bounds(transport,card), p = bounds(progress,card)
            if (transport.parent !== card) return "Transport parent changed"
            if (!inside(bounds(card,mini.contentItem),mini.width,mini.height)) return detail(card,mini.contentItem)+" outside window "+mini.width+"x"+mini.height
            const visible = [info,transport,progress,expand]
            if (mini.meterMode) visible.push(row,status,volume)
            else visible.push(disc)
            if (aiBadge.visible !== fake.aiFlag || topBadge.visible !== (!fake.aiFlag && fake.aiTopMatched) || bpBadge.visible !== (fake.playing && fake.playbackSettingsController.bitPerfectCandidate)) return "Badge visibility mismatch"
            for (const item of visible) {
                if (!item.visible) return item.objectName+" hidden"
                if (!inside(bounds(item,card),card.width,card.height)) return detail(item,card)+" outside card "+card.width+"x"+card.height
            }
            for (let a=0;a<visible.length;a++) for (let b=a+1;b<visible.length;b++) {
                if (overlap(bounds(visible[a],card),bounds(visible[b],card))) return "Overlap: "+detail(visible[a],card)+" / "+detail(visible[b],card)
            }
            if (!before(t,p) || !before(i,p)) return "Progress order"
            for (const item of [title,artist,badges]) {
                if (!inside(bounds(item,info),info.width,info.height)) return detail(item,info)+" outside metadata"
            }
            if (!before(bounds(title,info),bounds(artist,info)) || !before(bounds(artist,info),bounds(badges,info))) return "Metadata order"
            // Validate actual hit areas and their ordering, not only the container.
            if (transport.children.length !== 5) return "Transport child count: "+transport.children.length
            let right=0
            for (let n=0;n<5;n++) {
                const child=findChild(transport,"miniTransportButton"+n)
                if (!child || !child.visible) return "Missing or hidden button "+n
                const b=bounds(child,transport)
                if (!inside(b,transport.width,transport.height) || b.l<right-0.5) return detail(child,transport)+" outside/overlapping hit area"
                right=b.r
            }
            if (mini.meterMode) {
                const v = bounds(volume,card), m = bounds(row,card), h = bounds(host,card), st = bounds(status,card), e = bounds(expand,card)
                if (!inside(h,card.width,card.height) || !inside(bounds(slider,volume),volume.width,volume.height)) return "Volume/host overflow"
                if (!(before(m,st) && before(st,i) && before(st,v) && before(e,v) && before(st,t) &&
                    i.r <= t.l+0.5 && t.r <= h.l+0.5 && Math.abs((t.l+t.r)/2-card.width/2)<=0.5 && Math.abs((t.t+t.b)/2-(v.t+v.b)/2)<=0.5)) return "Meter order: "+JSON.stringify({i:i,t:t,v:v,m:m,h:h,st:st,e:e})
            } else if (!before(i,t)) return "Vinyl metadata/transport order"
            return ""
        }
        function verifyGeometry(label) {
            let problem=geometryProblem()
            for (let i=0;i<30 && problem!=="";i++) { wait(50); problem=geometryProblem() }
            verify(problem==="",label+": "+problem)
        }
        function test_transport_geometry_all_themes() {
            mini.showPlayer()
            fake.currentTrackTitle = "Очень длинное название композиции ".repeat(12)
            fake.currentTrackArtists = [{id:"1",name:"Очень длинный исполнитель ".repeat(12)}, {id:"2",name:"Второй исполнитель"}]
            for (const area of [Qt.rect(0,0,1200,800), Qt.rect(-600,10,600,300)]) {
                fake.area = area; mini.updateWorkArea()
                for (const theme of [3,0,4,1,5,2,6,3,5,6,4,0]) {
                    fake.themeController.miniTheme = theme
                    fake.mixEstimate = false
            fake.aiTopMatched = true; fake.playbackSettingsController.bitPerfectCandidate = true
                    fake.aiFlag=false
                    verifyGeometry("AI?/BP*, theme="+theme)
                    fake.aiTopMatched = false; fake.playbackSettingsController.bitPerfectCandidate = false
                    verifyGeometry("No badges, theme="+theme)
                    fake.aiFlag=true; fake.playbackSettingsController.bitPerfectCandidate=true
                    verifyGeometry("AI/BP*, theme="+theme)
                    fake.aiFlag=false
                }
            }
        }
        function test_scale() {
            dial.dialStyle = 3; dial.available = false; dial.level = 1; compare(dial.db,-50)
            dial.available = true; compare(dial.db,0)
            dial.level = 0.1; fuzzyCompare(dial.db,-20,0.001)
            dial.level = 0; compare(dial.db,-50)
            fuzzyCompare(dial.angleForDb(-50),-65,0.001)
            fuzzyCompare(dial.angleForDb(0),65,0.001)
            verify(dial.angleForDb(-5)-dial.angleForDb(-15) > dial.angleForDb(-30)-dial.angleForDb(-40))
        }
        function test_straight_scale_needle_alignment() {
            for (const style of [3,4,5,6]) {
                dial.dialStyle=style
                compare(dial.straightScale,style===4 || style===6)
                if (!dial.straightScale) continue
                let previous=-1
                const fixedLength=dial.needleLength
                for (let d=-50;d<=0;d++) {
                    const a=dial.angleForDb(d), rad=a*Math.PI/180
                    dial.level=Math.pow(10,d/20)
                    fuzzyCompare(dial.needleLength,fixedLength,0.001)
                    const length=dial.needleLength
                    const x=dial.scaleXAt(d,dial.scaleY)
                    const tipX=175+length*Math.sin(rad)
                    const tipY=dial.pivotY-length*Math.cos(rad)
                    verify(x>previous && tipX>0 && tipX<350)
                    verify(tipY <= dial.scaleY && tipY > dial.scaleLabelY+7)
                    fuzzyCompare(Math.sqrt(Math.pow(tipX-175,2)+Math.pow(tipY-dial.pivotY,2)),fixedLength,0.001)
                    fuzzyCompare(175+(tipX-175)*(dial.pivotY-dial.scaleY)/(dial.pivotY-tipY),x,0.001)
                    previous=x
                }
            }
        }
        function test_all_hifi_faces() {
            mini.showPlayer()
            const previousDark=AppTheme.dark
            for (const style of [3,4,5,6]) {
                fake.themeController.miniTheme=style
                tryCompare(fake,"meterEnabled",true)
                const panel=mini.miniPanel
                AppTheme.dark=!previousDark
                compare(mini.miniPanel,panel)
                AppTheme.dark=previousDark
                dial.dialStyle=style; dial.available=true; dial.level=0.1
                fuzzyCompare(dial.db,-20,0.001)
                fuzzyCompare(dial.angleForDb(-50),-dial.sweep,0.001)
                fuzzyCompare(dial.angleForDb(0),dial.sweep,0.001)
                verify(dial.angleForDb(-5)>dial.angleForDb(-15))
                verifyGeometry("Hi-fi style="+style)
            }
            fake.themeController.miniTheme=0; tryCompare(fake,"meterEnabled",false)
            const reads=fake.meterReads; wait(250); compare(fake.meterReads,reads)
        }
        function test_meter_subscription_lifecycle() {
            fake.playing=true; fake.exposedForTest=true; fake.themeController.miniTheme=3
            mini.showPlayer(); tryCompare(fake,"meterEnabled",true)
            tryVerify(function(){return mini.meterValues.length===2})
            // Fake exposure is separate from the QML window's requested visibility.
            fake.exposedForTest=false; tryCompare(mini,"meterRendering",false)
            compare(mini.meterValues.length,0); var reads=fake.meterReads; wait(250); compare(fake.meterReads,reads)
            fake.exposedForTest=true; tryCompare(mini,"meterRendering",true)
            tryVerify(function(){return mini.meterValues.length===2})
            fake.themeController.miniTheme=2; tryCompare(fake,"meterEnabled",false)
            reads=fake.meterReads; wait(250); compare(fake.meterReads,reads)
            fake.themeController.miniTheme=4; tryCompare(fake,"meterEnabled",true)
            mini.hidePlayer(); tryCompare(fake,"meterEnabled",false)
            compare(mini.meterValues.length,0); reads=fake.meterReads; wait(250); compare(fake.meterReads,reads)
            mini.showPlayer(); tryCompare(fake,"meterEnabled",true)
            fake.playing=false; tryCompare(fake,"meterEnabled",false)
            compare(mini.meterValues.length,0)
        }
        function test_meter_algorithm_selection() {
            fake.themeController.miniTheme=3
            mini.showPlayer(); tryCompare(fake,"meterEnabled",true)
            tryVerify(function(){return mini.meterValues.length===2})
            const status=findChild(mini.contentItem,"miniMeterStatus")
            verify(status !== null)
            for (const mode of [1,2,0]) {
                fake.themeController.miniMeterMode=mode
                tryCompare(mini,"meterAlgorithm",mode)
                tryVerify(function(){return mini.meterValues.length===2})
                verify(status.text.indexOf(mode===1?"Peak":mode===2?"VU/RMS":"RMS")>=0)
                verify(fake.meterEnabled)
                verifyGeometry("Meter algorithm="+mode)
            }
            fake.themeController.miniTheme=0; tryCompare(fake,"meterEnabled",false)
            const reads=fake.meterReads
            fake.themeController.miniMeterMode=2; wait(250)
            compare(fake.meterReads,reads)
        }
        function test_mix_estimate_label() {
            fake.themeController.miniTheme=3
            mini.showPlayer(); tryCompare(fake,"meterEnabled",true)
            const status=findChild(mini.contentItem,"miniMeterStatus")
            verify(status !== null)
            fake.mixEstimate=true
            tryVerify(function(){return status.text.indexOf("Crossfade")>=0})
            verify(status.text.indexOf("оценка")>=0)
            fake.mixEstimate=false
            tryVerify(function(){return status.text.indexOf("PCM")>=0})
        }
        function test_independent_theme_and_geometry() {
            mini.showPlayer()
            tryCompare(mini,"width",500)
            verify(!fake.meterEnabled)
            fake.themeController.miniTheme=3
            tryCompare(mini,"width",800); tryCompare(mini,"height",440)
            tryCompare(fake,"meterEnabled",true)
            tryVerify(function(){return mini.meterValues.length===2})
            const row=findChild(mini.contentItem,"miniMeterRow")
            const info=findChild(mini.contentItem,"miniInfoColumn")
            const host=findChild(mini.contentItem,"meterControlsHost")
            const controls=findChild(mini.contentItem,"miniTransportControls")
            verify(row && info && host && controls)
            verify(row.y+row.height < info.y)
            verify(info.x+info.width <= controls.x)
            verify(controls.x+controls.width <= host.x)
            compare(controls.parent,findChild(mini.contentItem,"miniCard"))
            verifyGeometry("Independent theme, theme="+fake.themeController.miniTheme)
            const before=mini.miniPanel
            AppTheme.dark=!AppTheme.dark
            compare(mini.miniPanel,before)
            AppTheme.dark=!AppTheme.dark
            fake.playing=false;tryVerify(function(){return mini.meterValues.length===0}); tryCompare(fake,"meterEnabled",false)
            fake.area=Qt.rect(-600,10,600,300); mini.updateWorkArea(); mini.fitPosition()
            verify(mini.width<=600 && mini.height<=300)
            verify(mini.x>=-600 && mini.x+mini.width<=0)
            verify(mini.y>=10 && mini.y+mini.height<=310)
            fake.area=Qt.rect(0,0,1200,800); mini.updateWorkArea()
            fake.themeController.miniTheme=4;tryCompare(mini,"width",800)
            fake.themeController.miniTheme=2;tryCompare(mini,"width",500)
            tryCompare(fake,"meterEnabled",false)
            compare(controls.parent,findChild(mini.contentItem,"miniCard"))
            verifyGeometry("Independent theme, theme="+fake.themeController.miniTheme)
        }
    }
}
