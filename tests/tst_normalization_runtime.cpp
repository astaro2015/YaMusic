#include "../src/Player/PlayerService.h"
#include "../src/Yandex/Parsers.h"
#include <QAudioOutput>
#include <QBuffer>
#include <QDataStream>
#include <QJsonObject>
#include <QtTest>

class NormalizationRuntimeTest : public QObject {
  Q_OBJECT
private slots:
  void metadata() {
    using Playback::NormalizationSource;
    QCOMPARE(int(parseTrack(QJsonObject{}).normalization.source), int(NormalizationSource::Missing));
    const QJsonObject valid{{"r128", QJsonObject{{"i", -8.0}, {"tp", -0.2}}}};
    const auto info = parseTrack(valid).normalization;
    QVERIFY(info.valid());
    QVERIFY(std::abs(Playback::gainDb(info.gain) + 6.0) < 1e-8);
    const QJsonObject quiet{{"r128", QJsonObject{{"i", -22.0}, {"tp", -5.0}}}};
    QVERIFY(parseTrack(quiet).normalization.valid());
    QCOMPARE(parseTrack(quiet).normalization.gain, 1.0);
    const QJsonObject bad{{"r128", QJsonObject{{"i", -8.0}}}};
    QCOMPARE(int(parseTrack(bad).normalization.source), int(NormalizationSource::Invalid));
    auto fallback = bad;
    fallback.insert("normalization", QJsonObject{{"gain", "-5"}, {"peak", 32768}});
    QCOMPARE(int(parseTrack(fallback).normalization.source), int(NormalizationSource::Legacy));
  }
  void outputReadback() {
    // Test actual Qt volume properties, without audio device or account.
    QAudioOutput output;
    output.setVolume(0.8f);
    QVERIFY(Playback::outputMatches(0.8, output.volume()));
    const auto gain = Playback::r128Info(-8, -0.2).gain;
    output.setVolume(float(0.8 * gain));
    QVERIFY(Playback::outputMatches(0.8 * gain, output.volume()));
    QVERIFY(!Playback::outputMatches(0.8, output.volume()));
    output.setVolume(0.8f);
    QVERIFY(Playback::outputMatches(0.8, output.volume()));
  }
  void playerReadback() {
    // Source is an in-memory silent PCM WAV; no assertion about acoustic output.
    QByteArray wav;
    QDataStream out(&wav, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    constexpr int bytes = 16000;
    out.writeRawData("RIFF", 4); out << quint32(bytes+36);
    out.writeRawData("WAVEfmt ", 8); out << quint32(16) << quint16(1) << quint16(1)
      << quint32(8000) << quint32(16000) << quint16(2) << quint16(16);
    out.writeRawData("data", 4); out << quint32(bytes);
    QByteArray silence(bytes, '\0'); out.writeRawData(silence.constData(), silence.size());
    QBuffer buffer(&wav); QVERIFY(buffer.open(QIODevice::ReadOnly));
    PlayerService player(nullptr,false);
    player.setVolume(0.8f);
    player.setNextNormalization("test", Playback::r128Info(-8, -0.2));
    player.setNormalizationEnabled(true);
    player.playDevice(&buffer);
    QCOMPARE(player.normalizationState(), int(PlayerService::NormApplied));
    QVERIFY(player.normalizationOutputMatches());
    QVERIFY(player.normalizationDisplay().contains("-6.0"));
    QVERIFY(player.normalizationReport().contains("observed_gain_db=-6.000"));
    player.setNormalizationEnabled(false);
    QCOMPARE(player.normalizationState(), int(PlayerService::NormOff));
    QVERIFY(!player.normalizationDisplay().contains("-6.0"));
    QVERIFY(player.normalizationReport().contains("observed_gain_db=0.000"));
    player.stop();
    player.setNormalizationEnabled(true);
    QCOMPARE(player.normalizationState(), int(PlayerService::NormNoTrack));
  }
};
QTEST_MAIN(NormalizationRuntimeTest)
#include "tst_normalization_runtime.moc"
