import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def read(rel):
    return (ROOT / rel).read_text(encoding="utf-8")

class PlayerSurfaceTests(unittest.TestCase):
    def test_mini_player_uses_opaque_panel(self):
        text = read("qml/Components/MiniPlayer.qml")
        self.assertIn('color: root.miniPanel', text)
        self.assertIn(': AppTheme.panel', text)
        self.assertNotIn('Qt.rgba(root.playerAccent.r, root.playerAccent.g, root.playerAccent.b, 0.18)', text)
        self.assertNotIn('AppTheme.macchiato', text)
        # Vinyl-style spinning art is intentional; preserve it.
        for token in ['image://yandex/circle/', 'id: spinAnim', 'loops: Animation.Infinite',
                      'running: vinylGrooves.animating', 'id: discHole', 'radius: width / 2']:
            self.assertIn(token, text)
    def test_mini_meter_theme_and_read_only_contract(self):
        text = read('qml/Components/MiniPlayer.qml')
        for token in ['designWidth: meterMode ? 800 : 500', 'designHeight: meterMode ? 440 : 164', 'visible && meterMode && playing', 'objectName: "miniTransportControls"', 'miniMeterLevels()', 'root.meterValues.length === 2']:
            self.assertIn(token, text)
        self.assertEqual(text.count('AnalogLevelMeter {'), 2)
        theme = read('src/Core/ThemeController.cpp')
        self.assertIn('settings.value("theme/mini", 0)', theme)
        self.assertIn('QSettings().setValue("theme/mini", theme)', theme)
        self.assertIn('theme<0 || theme>6', theme)
        self.assertIn('buffer.constData<unsigned char>()', read('src/Player/PlayerService.cpp'))
        self.assertIn('std::span(static_cast<const unsigned char*>(out)', read('src/NativeAudio/NativeOutputMain.cpp'))
        self.assertIn('add_test(NAME level_meter', read('CMakeLists.txt'))

    def test_independent_hifi_styles_and_migration(self):
        mini=read('qml/Components/MiniPlayer.qml')
        dial=read('qml/Components/AnalogLevelMeter.qml')
        settings=read('qml/Pages/SettingsPage.qml')
        theme=read('src/Core/ThemeController.cpp')
        self.assertIn('miniTheme >= 3 && miniTheme <= 6',mini)
        self.assertEqual(mini.count('dialStyle: root.miniTheme'),2)
        self.assertIn('x: root.meterMode ? (parent.width - width) / 2 : infoColumn.x',mini)
        self.assertIn('root.meterMode ? transportControls.x - 12',mini)
        self.assertIn('legacy && mini == 4 ? 3 : mini',theme)
        self.assertIn('theme/miniStyleVersion',theme)
        for name in ('Аккуфейз','Ямаха','Макинтош','Маранц'):
            self.assertIn('qsTr("'+name+'")',settings)
        self.assertNotIn('Стрелки — тёмные',settings)
        self.assertNotIn('darkDial',dial)
        for token in ('dialStyle === 4','dialStyle === 5','dialStyle === 6','root.pivotY','root.scaleRadius','root.angleForDb(d)','onDialStyleChanged()','needleClip'):
            self.assertIn(token,dial)

    def test_hifi_scale_labels_fit_face(self):
        import math, re
        dial=read('qml/Components/AnalogLevelMeter.qml')
        def values(name):
            line=re.search(r'readonly property real '+name+r': ([^\n]+)',dial).group(1)
            if name=='pivotY':
                nums=list(map(int,re.findall(r'\d+',line)))
                return [nums[2],nums[0],nums[1],nums[2]]
            nums=list(map(int,re.findall(r'\d+',line)))
            return [nums[3],nums[0],nums[1],nums[2]]
        sweeps,pivots,radii=map(values,('sweep','pivotY','scaleRadius'))
        for style,(sweep,pivot,r) in enumerate(zip(sweeps,pivots,radii),3):
            for d in range(-50,1,10):
                t=(d+50)/30*.45 if d<=-20 else .45+(d+20)/20*.55
                a=math.radians(270-sweep+2*sweep*t)
                if style in (4,6):
                    baseline=122 if style==4 else 117
                    x=175+(pivot-baseline+20)*math.tan(a-math.radians(270))
                    y=64 if style==4 else 55
                else:
                    radius=r-37 if style==3 else r+14
                    x=175+radius*math.cos(a); y=pivot+radius*math.sin(a)
                self.assertGreaterEqual(x,12)
                self.assertLessEqual(x,338)
                self.assertGreaterEqual(y,10)
                self.assertLessEqual(y,270)
                if style==5:
                    self.assertGreaterEqual(x,20)
                    self.assertLessEqual(x,330)
                    self.assertGreaterEqual(y,55)
                    self.assertLessEqual(y,205)

    def test_straight_scale_needle_alignment(self):
        import math
        dial=read('qml/Components/AnalogLevelMeter.qml')
        for token in ('straightScale: yamaha || marantz', 'scaleXAt(d, y)',
                      'c.moveTo(root.scaleXAt(d, y), y)',
                      'c.lineTo(root.scaleXAt(d, top), top)',
                      'y: -root.needleLength; height: root.needleLength + 6'):
            self.assertIn(token,dial)
        self.assertNotIn("needleLengthForAngle",dial)
        for sweep,pivot,baseline,label_y in [(40,262,122,64),(41,250,117,55)]:
            previous=-1
            for d in range(-50,1):
                t=(d+50)/30*.45 if d<=-20 else .45+(d+20)/20*.55
                a=math.radians(-sweep+2*sweep*t)
                x=175+(pivot-baseline)*math.tan(a)
                length=(pivot-baseline)/math.cos(math.radians(sweep))+1
                tip_x=175+length*math.sin(a)
                tip_y=pivot-length*math.cos(a)
                self.assertGreater(x,previous)
                self.assertTrue(0<tip_x<350)
                self.assertLessEqual(tip_y,baseline)
                self.assertGreater(tip_y,label_y+7)
                self.assertAlmostEqual(math.hypot(tip_x-175,tip_y-pivot),length)
                self.assertAlmostEqual(175+(tip_x-175)*(pivot-baseline)/(pivot-tip_y),x)
                previous=x

    def test_native_meter_gate_and_tone_identity(self):
        helper = read('src/NativeAudio/NativeOutputMain.cpp')
        player = read('src/Player/PlayerService.cpp')
        callback = helper.split('static int callback(',1)[1].split('bool open(',1)[0]
        self.assertIn('AudioMeter::Mailbox::enabled(meterToken)', callback)
        self.assertNotIn('WaitForSingleObject', callback)
        self.assertNotIn('SetEvent', callback)
        self.assertIn('clock.restart();refreshMeter()', helper)
        self.assertIn('if(AudioMeter::Mailbox::enabled(meter.token()))', helper)
        self.assertIn('CreateEventW', player)
        self.assertIn('ResetEvent(event)', player)
        self.assertIn('CloseHandle(event)', player)
        self.assertIn('expectedEndpoint.isEmpty() || endpointId(d)!=expectedEndpoint', helper)
        self.assertIn('*requested<observed', read('src/Player/EndpointVolume.h'))

    def test_meter_requires_exposed_window_and_active_playback(self):
        mini=read('qml/Components/MiniPlayer.qml'); app=read('src/Core/AppController.cpp'); player=read('src/Player/PlayerService.cpp')
        self.assertIn('visibility !== Window.Minimized',mini)
        self.assertIn('controller.miniMeterRendering === true',mini)
        self.assertIn('running: root.meterRendering && root.hasController',mini)
        self.assertIn('m_meterWindow->isExposed()',app)
        self.assertIn('QEvent::Expose',app)
        self.assertIn('SurfaceAboutToBeDestroyed',app)
        self.assertIn('setMiniMeterWindow(nullptr, false)',app)
        self.assertIn('m_meterEnabled && !nativeOutput()',player)
        self.assertIn('(!m_fading && second!=m_secondVoiceActive)',player)
        self.assertIn('player.playbackState()!=QMediaPlayer::PlayingState',player)

    def test_meter_algorithm_routes_and_gates(self):
        theme=read('src/Core/ThemeController.cpp'); app=read('src/Core/AppController.cpp')
        player=read('src/Player/PlayerService.cpp'); helper=read('src/NativeAudio/NativeOutputMain.cpp')
        settings=read('qml/Pages/SettingsPage.qml'); mini=read('qml/Components/MiniPlayer.qml')
        self.assertIn('settings.value("theme/miniMeterMode",0)',theme)
        self.assertIn('QSettings().setValue("theme/miniMeterMode",mode)',theme)
        self.assertIn('setMeterMode(m_themeController->miniMeterMode())',app)
        self.assertIn('objectName: "miniMeterModeSelector"',settings)
        self.assertIn('onMeterAlgorithmChanged: meterValues = []',mini)
        self.assertIn('meterAlgorithmLabel',mini)
        self.assertIn('if(m_meterEnabled && m_meterEvents[m_meterMode])',player)
        self.assertIn('o.value("meterMode").toInt(-1)==m_meterMode',player)
        self.assertIn('meter.select(selected)',helper)
        self.assertIn('AudioMeter::Mailbox::modeOf(meterToken)',helper)
        self.assertIn('"--meter-events"',helper)
        self.assertIn('"--meter-events"',player)
        switch=player.split('void PlayerService::setMeterMode(',1)[1].split('void PlayerService::updateNativeMeterEvents',1)[0]
        self.assertNotIn('start(',switch)
        self.assertNotIn('stop(',switch)
        self.assertIn('m_meterClock.invalidate()',switch)
        self.assertIn('resetSharedMeters()',switch)

    def test_crossfade_meter_and_warning_cancel(self):
        player=read('src/Player/PlayerService.cpp'); playback=read('src/Playback/PlaybackController.cpp')
        self.assertIn('m_sharedMeters[incomingIsSecond?1:0].reset()',player)
        self.assertIn('m_sharedMeters[second?1:0].reset()',player)
        self.assertIn('AudioMeter::estimateOverlap(',player)
        self.assertIn('m_firstMeterGain=firstFactor; m_secondMeterGain=secondFactor;',player)
        self.assertIn('clearUnlaunchedNativeWarning()',playback)
        self.assertIn('mp3WarningChanged, sound,',playback)
        self.assertIn('finish(true,true)',playback)
        self.assertIn('if (m_mp3Warning != sound) return;',playback)
        self.assertIn('!m_qualityController->mp3FallbackEnabled()) return;',playback)

    def test_endpoint_com_isolated_and_bounded(self):
        player=read('src/Player/PlayerService.cpp'); helper=read('src/NativeAudio/NativeOutputMain.cpp'); endpoint=read('src/Player/EndpointVolume.h')
        self.assertNotIn('EndpointVolume::access',player)
        self.assertNotIn('CoInitializeEx',player)
        self.assertLess(helper.index('args[1]=="--endpoint-volume"'),helper.index('PortAudio pa;'))
        self.assertIn('session.open(args[2])',helper)
        self.assertIn('std::fgets(input,sizeof input,stdin)',helper)
        self.assertIn('m_pendingEndpointVolume=requested',player)
        self.assertIn('m_endpointVolumeDeadline.start(5000)',player)
        self.assertIn('m_volumeProcessEndpoint!=m_volumeEndpoint',player)
        self.assertIn('m_endpointVolumeReply,1024',player)
        self.assertIn('m_endpointVolumeProcess.kill()',player)
        self.assertIn('ENDPOINT_HARDWARE_SUPPORT_VOLUME',endpoint)
        self.assertIn('ENDPOINT_HARDWARE_SUPPORT_MUTE',endpoint)
        self.assertNotIn('GetDefaultAudioEndpoint',endpoint)
        self.assertNotIn('SetMute(',endpoint)

    def test_large_dial_and_work_area(self):
        mini=read('qml/Components/MiniPlayer.qml')
        dial=read('qml/Components/AnalogLevelMeter.qml')
        for token in ('height: 304', 'root.designWidth - 12', 'root.fitScale', 'miniWindowWorkArea(root)', 'objectName: "miniMeterVolume"'):
            self.assertIn(token, mini)
        self.assertIn('height: 280', dial)
        self.assertIn('d += 2', dial)
        self.assertIn('screen->availableGeometry()', read('src/Core/AppController.cpp'))

    def test_mini_transport_has_fixed_parent_and_disjoint_rows(self):
        mini = read('qml/Components/MiniPlayer.qml')
        transport = mini.split('id: transportControls', 1)[1].split('// Прогресс-бар', 1)[0]
        self.assertNotIn('parent: root.meterMode', mini)
        self.assertIn('y: root.meterMode ? progressTrack.y - 10 - height', transport)
        self.assertIn('(parent.height + infoColumn.height + 4 - height) / 2', transport)
        self.assertIn('width: 196', transport)
        self.assertIn('height: 36', transport)
        self.assertNotIn('implicitWidth', transport)
        self.assertNotIn('implicitHeight', transport)
        host = mini.split('id: meterControlsHost', 1)[1].split('// Инфо и кнопки.', 1)[0]
        self.assertIn('y: transportControls.y + (transportControls.height - height) / 2', host)
        self.assertIn('width: 208; height: 26', host)
        self.assertIn('height: root.meterMode ? 20 : 24', mini)
        info = mini.split('id: infoColumn',1)[1].split('id: transportControls',1)[0]
        self.assertIn('height: root.meterMode ? 64 : 56', info)
        self.assertIn('y: root.meterMode ? progressTrack.y - 8 - height : transportControls.y - 4 - height', info)
        self.assertNotIn('anchors.verticalCenterOffset',info)
        # Fixed design-space geometry; runtime test separately checks actual items.
        for meter in (False, True):
            card_w, card_h = (788,428) if meter else (388,122)
            progress_top = card_h - 8 - (4 if meter else 3)
            transport_y = progress_top - (10 if meter else 5) - 36
            info_h = 64 if meter else 56
            info_y = progress_top - 8 - info_h if meter else transport_y - 4 - info_h
            info_x = 16 if meter else 16+84+14
            info_right = (card_w-196)/2-12 if meter else card_w-36
            transport_x = (card_w-196)/2 if meter else info_x
            self.assertGreaterEqual(info_y,0)
            self.assertGreater(info_right,info_x)
            self.assertLessEqual(info_y+info_h,progress_top)
            self.assertLessEqual(transport_y+36,progress_top)
            self.assertLessEqual(transport_x+196,card_w)
            if meter:
                host_y = transport_y + (36-26)/2
                self.assertLessEqual(12+304+5+16,min(info_y,host_y))
                self.assertLessEqual(316+20,host_y)
                self.assertLessEqual(transport_x+196,card_w-16-228)
                self.assertLessEqual(host_y+26,progress_top)
                self.assertEqual(transport_x+196/2,card_w/2)
                self.assertLessEqual(info_right,transport_x)
            else:
                self.assertLessEqual(info_y+info_h,transport_y)
                self.assertLessEqual(info_right,card_w-6-24)
        # Extract the five actual button rectangles from QML, not just their container.
        import re
        buttons = re.findall(r'objectName: "miniTransportButton(\d)"\s*x: (\d+); y: (\d+)\s*width: (\d+)\s*height: (\d+)', transport)
        self.assertEqual(len(buttons),5)
        previous_right=0
        for index,(n,x,y,w,h) in enumerate(buttons):
            self.assertEqual(int(n),index)
            x,y,w,h=map(int,(x,y,w,h))
            self.assertGreaterEqual(x,previous_right)
            self.assertGreaterEqual(y,0)
            self.assertLessEqual(y+h,36)
            self.assertLessEqual(x+w,196)
            previous_right=x+w
        self.assertEqual(previous_right,196)

    def test_mini_runtime_reports_exact_geometry_and_has_ai_fixture(self):
        qml=read('tests/qml_runtime/tst_mini_meter.qml')
        self.assertIn('function currentAiReason()',qml)
        self.assertIn('function geometryProblem()',qml)
        self.assertIn('Overlap: ',qml)
        self.assertIn('mapToItem',qml)
        self.assertIn('transport.children.length !== 5',qml)
        self.assertIn('AI/BP*, theme=',qml)
        self.assertIn('No badges, theme=',qml)
        self.assertIn('Qt.rect(-600,10,600,300)',qml)

    def test_now_playing_bar_uses_opaque_panel(self):
        text = read("qml/Components/NowPlayingBar.qml")
        self.assertIn('color: AppTheme.panel', text)
        self.assertNotIn('Qt.rgba(root.playerAccent.r, root.playerAccent.g, root.playerAccent.b, 0.09)', text)
    def test_now_playing_cover_has_nontransparent_backplate(self):
        self.assertIn('color: AppTheme.panelSecondary', read("qml/Components/NowPlayingBar.qml"))

    def test_now_playing_cover_uses_panel_height(self):
        text = read("qml/Components/NowPlayingBar.qml")
        self.assertIn('height: 124', text)
        self.assertIn('Math.min(height - 16,', text)
        self.assertIn('Math.max(84, 84 + (width - 1100) / 10)', text)
        self.assertIn('anchors.leftMargin: 8', text)
        self.assertIn('anchors.topMargin: 8', text)
        self.assertIn('anchors.bottomMargin: 8', text)
        cover = text.split('id: cover', 1)[1].split('ColumnLayout {', 1)[0]
        for dimension in ('Width', 'Height'):
            for bound in ('minimum', 'preferred', 'maximum'):
                self.assertIn(f'Layout.{bound}{dimension}: root.coverSide', cover)
        self.assertIn('fillMode: Image.PreserveAspectCrop', cover)
        self.assertIn('clip: true', cover)
        self.assertNotIn('Layout.preferredWidth: 58', cover)

if __name__ == '__main__':
    unittest.main(verbosity=2)
