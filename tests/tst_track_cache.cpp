#include "../src/Player/TrackCache.h"
#include "../src/Yandex/Catalog/StreamQuality.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

// Кэш стримов: имена файлов, вытеснение по давности и служебные файлы
// рядом с аудио.
class TrackCacheTest : public QObject {
  Q_OBJECT

private slots:
  void writeAndReadBack();
  void separatesQualities();
  void strictLosslessCache();
  void selectsQuality();
  void parsesRawResponse();
  void mp3FallbackPolicy();
  void buildsFileInfoRequest();
  void ignoresTemporaryFiles();
  void evictsOldestFirst();
  void keepsPlayingTrack();
  void removeDeletesFileAndMeta();
  void rejectsChangedBytes();
  void rejectsMalformedChecksum();
  void rejectsMissingNewChecksum();
  void uniquePartialFiles();
  void protectsBothVoices();
  void preservesExistingOnInvalidReplacement();
  void rejectsNegativeBitrateBeforeReplacement();
  void protectsIdentityAcrossSuffixes();
  void rejectsOversizeManifest();
  void ignoresForeignFiles();
  void interruptedPublication();
  void rejectsMissingOrMismatchedManifest();
  void isolatesConcurrentCaches();
  void workerLookupRequiresProtectionAndFreshManifest();
  void preparedWriteRequiresFreshPartialAndUnprotectedIdentity();
  void backgroundWarmupDoesNotGrantPlaybackProtection();
  void stagedReplacementIsPrivateAndCleansUp();
  void metadataObstructionPreservesAudio();
  void lockedAudioRollsBackMetadata();
  void lockedManifestRollsBackDigest();
  void cancelledWorkKeepsPreviousCache();
  void sameSizeAndMtimeReplacementRejected();
  void changedPreparedPartialRejected();
  void touchDoesNotChangeAudioMetadata();

private:
  static QString makeFile(TrackCache &cache, const QString &trackId, const QString &codec,
                          const QByteArray &content, int bitrate = 0);

  static void ageFile(const QString &path, int minutesAgo);
};

QString TrackCacheTest::makeFile(TrackCache &cache, const QString &trackId, const QString &codec,
                                 const QByteArray &content, int bitrate) {
  const QString identity = TrackCache::identityFor(trackId);
  const QString writePath = cache.writePath(identity, codec);

  QFile file(writePath);

  if (!file.open(QIODevice::WriteOnly)) return {};

  // Transaction-unit fixture: simulate successful external decoding.
  // Actual audio validity is covered by decode_validation_integration.py.
  QByteArray audio = content;
  if (codec == "mp3" && audio.size() >= 4) audio.replace(0, 4, QByteArray::fromHex("fffb9064"));
  file.write(audio);
  file.close();

  QString error;

  if (!cache.finishValidatedWrite(writePath, identity, codec, bitrate, &error)) return {};

  return cache.pathFor(identity);
}

void TrackCacheTest::ageFile(const QString &path, int minutesAgo) {
  QFile file(path);

  if (!file.open(QIODevice::ReadWrite)) return;

  file.setFileTime(QDateTime::currentDateTime().addSecs(-60 * minutesAgo),
                   QFileDevice::FileModificationTime);
  file.close();
}

void TrackCacheTest::writeAndReadBack() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  TrackCache cache;
  cache.setDirectory(dir.path() + QStringLiteral("/streams"));

  QVERIFY(!cache.contains(QStringLiteral("100")));

  const QString path = makeFile(cache, QStringLiteral("100"), QStringLiteral("mp3"),
                                QByteArray(2048, 'a'), 320);

  QVERIFY(!path.isEmpty());
  QVERIFY(path.endsWith(QStringLiteral("100.mp3")));
  QVERIFY(cache.contains(QStringLiteral("100")));
  QCOMPARE(cache.totalBytes(), 2048LL);


  QString codec;
  int bitrate = 0;
  cache.loadMeta(QStringLiteral("100"), &codec, &bitrate);

  QCOMPARE(codec, QStringLiteral("mp3"));
  QCOMPARE(bitrate, 320);
}

void TrackCacheTest::ignoresTemporaryFiles() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  TrackCache cache;
  cache.setDirectory(dir.path() + QStringLiteral("/streams"));

  makeFile(cache, QStringLiteral("200"), QStringLiteral("mp3"), QByteArray(1024, 'b'));

  // Недописанная докачка лежит рядом, но кэшем не считается.
  QFile part(cache.writePath(QStringLiteral("201"), QStringLiteral("mp3")));

  if (!part.open(QIODevice::WriteOnly)) QFAIL("не удалось создать .part");

  part.write(QByteArray(4096, 'c'));
  part.close();

  QCOMPARE(cache.totalBytes(), 1024LL);
  QVERIFY(!cache.contains(QStringLiteral("201")));

  QString codec;
  int bitrate = 0;
  cache.loadMeta(QStringLiteral("201"), &codec, &bitrate);

  QVERIFY(codec.isEmpty());
  QCOMPARE(bitrate, 0);
}

void TrackCacheTest::evictsOldestFirst() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  TrackCache cache;
  cache.setDirectory(dir.path() + QStringLiteral("/streams"));
  cache.setLimitBytes(2048);

  const QString oldest = makeFile(cache, QStringLiteral("301"), QStringLiteral("mp3"),
                                  QByteArray(1024, 'd'));
  const QString middle = makeFile(cache, QStringLiteral("302"), QStringLiteral("mp3"),
                                  QByteArray(1024, 'e'));
  const QString newest = makeFile(cache, QStringLiteral("303"), QStringLiteral("mp3"),
                                  QByteArray(1024, 'f'));

  QVERIFY(!oldest.isEmpty() && !middle.isEmpty() && !newest.isEmpty());
  QCOMPARE(cache.totalBytes(), 3072LL);

  ageFile(oldest, 30);
  ageFile(middle, 20);
  ageFile(newest, 10);

  cache.evictIfNeeded();

  QVERIFY(cache.totalBytes() <= 2048);
  QVERIFY(!cache.contains(QStringLiteral("301")));
  QVERIFY(cache.contains(QStringLiteral("303")));
}

void TrackCacheTest::keepsPlayingTrack() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  TrackCache cache;
  cache.setDirectory(dir.path() + QStringLiteral("/streams"));
  cache.setLimitBytes(1024);

  const QString playing = makeFile(cache, QStringLiteral("401"), QStringLiteral("mp3"),
                                   QByteArray(1024, 'g'));
  const QString other = makeFile(cache, QStringLiteral("402"), QStringLiteral("mp3"),
                                 QByteArray(1024, 'h'));

  QVERIFY(!playing.isEmpty() && !other.isEmpty());

  ageFile(playing, 60);
  ageFile(other, 30);

  cache.evictIfNeeded(QStringLiteral("401"));

  // Самый старый файл играет прямо сейчас — его вытеснять нельзя.
  QVERIFY(cache.contains(QStringLiteral("401")));
  QVERIFY(!cache.contains(QStringLiteral("402")));
}

void TrackCacheTest::removeDeletesFileAndMeta() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  TrackCache cache;
  cache.setDirectory(dir.path() + QStringLiteral("/streams"));

  const QString path = makeFile(cache, QStringLiteral("500"), QStringLiteral("mp3"),
                                QByteArray(512, 'i'), 128);

  QVERIFY(!path.isEmpty());

  cache.remove(QStringLiteral("500"));

  QVERIFY(!cache.contains(QStringLiteral("500")));
  QCOMPARE(cache.totalBytes(), 0LL);

  QString codec;
  int bitrate = 0;
  cache.loadMeta(QStringLiteral("500"), &codec, &bitrate);

  QVERIFY(codec.isEmpty());
  QCOMPARE(bitrate, 0);
}

void TrackCacheTest::separatesQualities() {
  QTemporaryDir dir;
  TrackCache cache;
  cache.setDirectory(dir.path());
  const auto high = TrackCache::identityFor("100:20", "high");
  const auto lossless = TrackCache::identityFor("100:20", "lossless");
  QVERIFY(high != lossless);
  QVERIFY(!high.contains(':'));
  QVERIFY(high != TrackCache::identityFor("100:20"));
  QVERIFY(!makeFile(cache, high, "mp3", QByteArray(512, 'a')).isEmpty());
  QVERIFY(!cache.contains(lossless));
}

void TrackCacheTest::strictLosslessCache() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  TrackCache cache;
  cache.setDirectory(dir.path());
  const auto id = TrackCache::identityFor("100", "lossless");
  for (const auto &codec : {QStringLiteral("mp3"), QStringLiteral("flac")}) {
    QFile bad(dir.filePath(id + "." + codec));
    QVERIFY(bad.open(QIODevice::WriteOnly));
    bad.write("ID3fake"); bad.close();
    QVERIFY(cache.pathFor(id).isEmpty());
  }
  QFile good(dir.filePath(id + ".flac"));
  QVERIFY(good.open(QIODevice::WriteOnly | QIODevice::Truncate));
  good.write(QByteArray::fromHex("664c614380000022000000000000000000000ac442f00000006400000000000000000000000000000000fff800000000")); good.close();
  QVERIFY(cache.pathFor(id).isEmpty()); // unvalidated legacy entry
}

void TrackCacheTest::selectsQuality() {
  struct Variant { QString codec, downloadInfoUrl; bool preview, direct; int bitrateInKbps; };
  const QList<Variant> variants = {
    {"mp3", "low", false, false, 64}, {"mp3", "normal", false, false, 192},
    {"mp3", "high", false, true, 320}, {"flac", "flac", false, false, 1000},
    {"flac", "preview", true, true, 2000}
  };
  QCOMPARE(StreamQuality::select(variants, "lossless").downloadInfoUrl, QString("flac"));
  QCOMPARE(StreamQuality::select(variants, "low").downloadInfoUrl, QString("low"));
  QCOMPARE(StreamQuality::select(variants, "normal").downloadInfoUrl, QString("normal"));
  QCOMPARE(StreamQuality::select(variants, "high").downloadInfoUrl, QString("high"));
  QCOMPARE(StreamQuality::select(variants, "lossless", "mp3").downloadInfoUrl, QString("high"));
  const QList<Variant> mp3Only = {variants[1], variants[2]};
  QVERIFY(StreamQuality::select(mp3Only, "lossless").downloadInfoUrl.isEmpty());
  QCOMPARE(StreamQuality::select(mp3Only, "low").bitrateInKbps, 192);
}

void TrackCacheTest::parsesRawResponse() {
  QJsonObject info{{"codec", "flac"}, {"transport", "raw"}, {"bitrate", 950},
                   {"urls", QJsonArray{"https://example.com/audio"}}};
  const auto wrap = [](const QJsonObject &obj) { return QJsonObject{{"result", QJsonObject{{"downloadInfo", obj}}}}; };
  auto result = StreamQuality::parseRaw(wrap(info), "lossless");
  QCOMPARE(result.codec, QString("flac"));
  QCOMPARE(result.bitrate, 950);
  QVERIFY(StreamQuality::parseRaw(wrap(info), "normal").url.isEmpty());
  info["codec"] = "flac-mp4"; info["bitrate"] = 0;
  QCOMPARE(StreamQuality::parseRaw(wrap(info), "lossless").codec, QString("flac-mp4"));
  QVERIFY(StreamQuality::parseRaw(wrap(info), "high").url.isEmpty());
  info["transport"] = "encraw";
  QVERIFY(StreamQuality::parseRaw(wrap(info), "lossless").url.isEmpty());
  info["transport"] = "raw"; info["codec"] = "mp3";
  QVERIFY(StreamQuality::parseRaw(wrap(info), "lossless").url.isEmpty());
  QCOMPARE(StreamQuality::parseRaw(wrap(info), "high").codec, QString("mp3"));
  info["codec"] = "flac";
  QCOMPARE(StreamQuality::parseRaw(QJsonObject{{"downloadInfo", info}}, "lossless").codec, QString("flac"));
  info["key"] = "not-empty";
  QVERIFY(StreamQuality::parseRaw(wrap(info), "lossless").url.isEmpty());
  info.remove("key");
  info["urls"] = QJsonArray{"http://example.com/audio"};
  QVERIFY(StreamQuality::parseRaw(wrap(info), "lossless").url.isEmpty());
}

void TrackCacheTest::mp3FallbackPolicy() {
  QJsonObject info{{"codec", "mp3"}, {"transport", "raw"}, {"bitrate", 320},
                   {"urls", QJsonArray{"https://example.com/audio"}}};
  const auto candidate = [&](bool enabled, int http = 200, int net = 0, bool json = true) {
    return StreamQuality::mp3FallbackCandidate(QJsonObject{{"downloadInfo", info}}, enabled, http, net, json);
  };
  QVERIFY(candidate(false).url.isEmpty());
  QCOMPARE(candidate(true).codec, QString("mp3"));
  QCOMPARE(candidate(true).bitrate, 320);
  QVERIFY(candidate(true, 403).url.isEmpty());
  QVERIFY(candidate(true, 200, 1).url.isEmpty());
  QVERIFY(candidate(true, 200, 0, false).url.isEmpty());
  info["transport"] = "encraw";
  QVERIFY(candidate(true).url.isEmpty());
  info["transport"] = "raw"; info["codec"] = "aac";
  QVERIFY(candidate(true).url.isEmpty());
  info["codec"] = "flac-mp4";
  QVERIFY(candidate(true).url.isEmpty());
  info["codec"] = "mp3"; info["urls"] = QJsonArray{"http://example.com/audio"};
  QVERIFY(candidate(true).url.isEmpty());
}

void TrackCacheTest::buildsFileInfoRequest() {
  const auto url = StreamQuality::fileInfoUrl("123:456", "lossless", 1700000000, "test-key");
  const QUrlQuery q(url);
  QCOMPARE(q.queryItemValue("trackId"), QString("123"));
  QCOMPARE(q.queryItemValue("quality"), QString("lossless"));
  QCOMPARE(q.queryItemValue("codecs", QUrl::FullyDecoded), QString("flac,flac-mp4"));
  QCOMPARE(q.queryItemValue("transports"), QString("raw"));
  QCOMPARE(q.queryItemValue("sign", QUrl::FullyDecoded), QString("b7kupZ63sbvkr1lZ13cb2MZVQvRsiIBwSrmhKqcROo0"));
  const auto compatible = StreamQuality::fileInfoUrl("123:456", "lossless", 1700000000, "test-key", true);
  QVERIFY(!url.toEncoded().contains("%252B"));
  QVERIFY(!compatible.toEncoded().contains("%252B"));
  QUrlQuery qc(compatible);
  QCOMPARE(qc.queryItemValue("codecs", QUrl::FullyDecoded), QString("flac,flac-mp4,aac,he-aac,mp3"));
  QCOMPARE(qc.queryItemValue("sign", QUrl::FullyDecoded), QString("5l5yL0/kbfjBGWXoa2AY0h0uQBdt+yx6DpJaToQuw6k"));
  QCOMPARE(StreamQuality::apiQuality("low"), QString("lq"));
  QCOMPARE(StreamQuality::apiQuality("normal"), QString("nq"));
  QCOMPARE(StreamQuality::apiQuality("high"), QString("hq"));
}

void TrackCacheTest::rejectsChangedBytes() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto path = makeFile(cache, "700", "mp3", QByteArray(1024, 'a'));
  QVERIFY(!path.isEmpty());
  QVERIFY(QFileInfo::exists(path + ".sha256"));
  QVERIFY(cache.pathFor("700", true) == path);
  QFile changed(path); QVERIFY(changed.open(QIODevice::ReadWrite));
  QVERIFY(changed.seek(512)); QCOMPARE(changed.write("X", 1), 1LL); changed.close();
  // Container signature is unchanged; the checksum must detect this damage.
  QVERIFY(TrackCache::validAudioFile(path, "mp3"));
  QVERIFY(cache.pathFor("700", true).isEmpty());
  TrackCache reopened; reopened.setDirectory(dir.path());
  QVERIFY(reopened.pathFor("700").isEmpty());
}

void TrackCacheTest::rejectsMalformedChecksum() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto path = makeFile(cache, "701", "mp3", QByteArray(1024, 'a'));
  QVERIFY(!path.isEmpty());
  QFile digest(path + ".sha256"); QVERIFY(digest.open(QIODevice::WriteOnly | QIODevice::Truncate));
  QCOMPARE(digest.write(QByteArray(64, 'z')), 64LL); digest.close();
  QVERIFY(cache.pathFor("701", true).isEmpty());
}

void TrackCacheTest::rejectsMissingNewChecksum() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto path = makeFile(cache, "704", "mp3", QByteArray(1024, 'a'));
  QVERIFY(!path.isEmpty());
  QVERIFY(QFile::remove(path + ".sha256"));
  QVERIFY(cache.pathFor("704", true).isEmpty());
  TrackCache reopened; reopened.setDirectory(dir.path());
  QVERIFY(reopened.pathFor("704", true).isEmpty());
}

void TrackCacheTest::uniquePartialFiles() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache first, second; first.setDirectory(dir.path()); second.setDirectory(dir.path());
  const auto one = first.writePath("702", "mp3");
  QFile a(one); QVERIFY(a.open(QIODevice::WriteOnly)); QCOMPARE(a.write("first"), 5LL); a.close();
  const auto two = second.writePath("702", "mp3");
  QVERIFY(!one.isEmpty() && !two.isEmpty() && one != two);
  QVERIFY(QFileInfo::exists(one));
  QVERIFY(first.writePath("../escape", "mp3").isEmpty());
}

void TrackCacheTest::protectsBothVoices() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto a = makeFile(cache, "710", "mp3", QByteArray(1024, 'a'));
  const auto b = makeFile(cache, "711", "mp3", QByteArray(1024, 'b'));
  const auto c = makeFile(cache, "712", "mp3", QByteArray(1024, 'c'));
  QVERIFY(!a.isEmpty() && !b.isEmpty() && !c.isEmpty());
  cache.setProtectedIdentities(QSet<QString>{"710", "711"});
  cache.setLimitBytes(1024); cache.evictIfNeeded();
  QVERIFY(cache.contains("710") && cache.contains("711"));
  QVERIFY(!cache.contains("712"));
  cache.clear();
  QVERIFY(cache.contains("710") && cache.contains("711"));
  cache.setProtectedIdentities({}); cache.clear();
  QCOMPARE(cache.totalBytes(), 0LL);
  QVERIFY(!QFileInfo::exists(a + ".sha256"));
  QVERIFY(!QFileInfo::exists(b + ".sha256"));
}

void TrackCacheTest::preservesExistingOnInvalidReplacement() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto old = makeFile(cache, "720", "mp3", QByteArray(1024, 'a'));
  QVERIFY(!old.isEmpty());
  const auto temporary = cache.writePath("720", "mp3");
  QFile bad(temporary); QVERIFY(bad.open(QIODevice::WriteOnly)); bad.write("broken"); bad.close();
  QString error;
  QVERIFY(!cache.finishValidatedWrite(temporary, "720", "mp3", 0, &error));
  QVERIFY(!error.isEmpty()); QVERIFY(cache.pathFor("720", true) == old);
}

void TrackCacheTest::rejectsNegativeBitrateBeforeReplacement() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto original = makeFile(cache, "730", "mp3", QByteArray(1024, 'x'), 320);
  QVERIFY(!original.isEmpty());
  QVERIFY(makeFile(cache, "730", "mp3", QByteArray(1024, 'y'), -1).isEmpty());
  QCOMPARE(cache.pathFor("730", true), original);
  QFile f(original); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.readAll().mid(4), QByteArray(1020, 'x'));
  int bitrate = 0; cache.loadMeta("730", nullptr, &bitrate); QCOMPARE(bitrate, 320);
}
void TrackCacheTest::protectsIdentityAcrossSuffixes() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto original = makeFile(cache, "731", "mp3", QByteArray(1024, 'x'), 320);
  QVERIFY(!original.isEmpty()); cache.setProtectedIdentities({QStringLiteral("731")});
  const auto part = cache.writePath("731", "opus");
  QFile f(part); QVERIFY(f.open(QIODevice::WriteOnly));
  const auto audio = QByteArray("OggSOpusHead") + QByteArray(64, 'x');
  QCOMPARE(f.write(audio), qint64(audio.size())); f.close();
  QString error; QVERIFY(!cache.finishValidatedWrite(part, "731", "opus", 128, &error));
  QCOMPARE(cache.pathFor("731", true), original);
  QVERIFY(!QFileInfo::exists(dir.filePath("731.opus")));
}
void TrackCacheTest::rejectsOversizeManifest() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  QVERIFY(!makeFile(cache, "732", "mp3", QByteArray(1024, 'x'), 320).isEmpty());
  QFile meta(dir.filePath("732.meta")); QVERIFY(meta.open(QIODevice::WriteOnly | QIODevice::Append));
  QCOMPARE(meta.write(QByteArray(2048, 'x')), qint64(2048)); meta.close();
  QVERIFY(cache.pathFor("732", true).isEmpty());
  QString codec; int bitrate = -1; cache.loadMeta("732", &codec, &bitrate);
  QVERIFY(codec.isEmpty()); QCOMPARE(bitrate, 0);
}

void TrackCacheTest::ignoresForeignFiles() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  QFile foreign(dir.filePath("notes.txt")); QVERIFY(foreign.open(QIODevice::WriteOnly));
  foreign.write("keep"); foreign.close();
  QCOMPARE(cache.totalBytes(), 0LL); cache.clear();
  QVERIFY(QFileInfo::exists(foreign.fileName()));
}

void TrackCacheTest::interruptedPublication() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto path=makeFile(cache,"800","mp3",QByteArray(1024,'x'));
  QVERIFY(!path.isEmpty());
  QFile marker(path+".pending"); QVERIFY(marker.open(QIODevice::WriteOnly)); marker.write("v1\n"); marker.close();
  QVERIFY(cache.pathFor("800",true).isEmpty());
  TrackCache reopened; reopened.setDirectory(dir.path()); QVERIFY(reopened.pathFor("800").isEmpty());
  QVERIFY(!makeFile(cache,"800","mp3",QByteArray(1024,'y')).isEmpty());
  QVERIFY(!QFileInfo::exists(path+".pending"));
}
void TrackCacheTest::rejectsMissingOrMismatchedManifest() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto path = makeFile(cache, "850", "mp3", QByteArray(1024,'x'));
  QVERIFY(!path.isEmpty());
  const auto manifest=dir.filePath("850.meta");
  QVERIFY(QFile::remove(manifest));
  QVERIFY(cache.pathFor("850").isEmpty());
  QFile meta(manifest); QVERIFY(meta.open(QIODevice::WriteOnly));
  meta.write("mp3\n128\ndecoded-v2\n" + QByteArray(64,'0')); meta.close();
  QVERIFY(cache.pathFor("850").isEmpty());
}
void TrackCacheTest::isolatesConcurrentCaches() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache first,second; first.setDirectory(dir.path()); second.setDirectory(dir.path());
  QVERIFY(first.isolateForConcurrentUse()); QVERIFY(second.isolateForConcurrentUse());
  QCOMPARE(first.directory(),dir.path()); QVERIFY(first.directory()!=second.directory());
  QVERIFY(!makeFile(first,"900","mp3",QByteArray(1024,'x')).isEmpty());
  QVERIFY(!second.contains("900")); second.clear(); QVERIFY(first.contains("900"));
}
void TrackCacheTest::workerLookupRequiresProtectionAndFreshManifest() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto path = makeFile(cache, "950", "mp3", QByteArray(1024, 'x'));
  QVERIFY(!path.isEmpty());
  TrackCache::Lookup lookup;
  const auto directory = dir.path();
  QThreadPool worker;
  worker.start([&lookup, directory]() { lookup = TrackCache::verifyLookup(directory, "950"); });
  worker.waitForDone();
  QCOMPARE(lookup.path, path);
  QVERIFY(cache.acceptLookup(lookup).isEmpty());
  cache.setProtectedIdentities({QStringLiteral("950")});
  QCOMPARE(cache.acceptLookup(lookup), path);
  cache.clear(); QVERIFY(QFileInfo::exists(path));
  QFile marker(path + ".pending"); QVERIFY(marker.open(QIODevice::WriteOnly)); marker.write("v1\n"); marker.close();
  QVERIFY(cache.acceptLookup(lookup).isEmpty());
  QVERIFY(marker.remove());
  QFile changed(path); QVERIFY(changed.open(QIODevice::Append)); QCOMPARE(changed.write("x"), 1LL); changed.close();
  QVERIFY(cache.acceptLookup(lookup).isEmpty());
  QVERIFY(TrackCache::verifyLookup(dir.path(), "950").path.isEmpty());
}
void TrackCacheTest::preparedWriteRequiresFreshPartialAndUnprotectedIdentity() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto original = makeFile(cache, "951", "mp3", QByteArray(1024, 'x'));
  QVERIFY(!original.isEmpty());
  auto prepare = [&](const QString &identity) {
    const auto path = cache.writePath(identity, "mp3");
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return TrackCache::PreparedWrite{};
    auto audio = QByteArray(2048, 'y'); audio.replace(0, 4, QByteArray::fromHex("fffb9064"));
    if (f.write(audio) != audio.size() || !f.flush()) return TrackCache::PreparedWrite{};
    f.close();
    TrackCache::PreparedWrite result;
    QThreadPool pool;
    pool.start([&]() { result = TrackCache::prepareValidatedWrite(dir.path(), path, identity, "mp3"); });
    pool.waitForDone();
    return result;
  };
  QString error;
  auto job = prepare("951"); QVERIFY(!job.digest.isEmpty());
  cache.setProtectedIdentities({QStringLiteral("951")});
  QVERIFY(!cache.finishPreparedWrite(job, 320, &error));
  QCOMPARE(cache.pathFor("951", true), original);
  QCOMPARE(QFileInfo(original).size(), 1024LL);
  QVERIFY(!QFileInfo::exists(job.path));
  cache.setProtectedIdentities({});
  job = prepare("951"); QVERIFY(!job.digest.isEmpty());
  QFile changed(job.path); QVERIFY(changed.open(QIODevice::Append));
  QCOMPARE(changed.write("x"), 1LL); changed.close();
  QVERIFY(!cache.finishPreparedWrite(job, 320, &error));
  QCOMPARE(QFileInfo(original).size(), 1024LL);
  job = prepare("951"); QVERIFY(!job.digest.isEmpty());
  QVERIFY(cache.finishPreparedWrite(job, 320, &error));
  QCOMPARE(cache.pathFor("951", true), original);
  QCOMPARE(QFileInfo(original).size(), 2048LL);
  job = prepare("952"); QVERIFY(!job.digest.isEmpty());
  QVERIFY(cache.finishPreparedWrite(job, 128, &error));
  QVERIFY(!cache.pathFor("952", true).isEmpty());
}
void TrackCacheTest::backgroundWarmupDoesNotGrantPlaybackProtection() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache writer; writer.setDirectory(dir.path());
  const auto path = makeFile(writer, "960", "mp3", QByteArray(1024, 'x'));
  QVERIFY(!path.isEmpty());
  TrackCache reader; reader.setDirectory(dir.path());
  QVERIFY(reader.verifiedPath("960").isEmpty());
  const auto result = TrackCache::verifyLookup(dir.path(), "960");
  QVERIFY(reader.rememberLookup(result));
  QCOMPARE(reader.verifiedPath("960"), path);
  QVERIFY(reader.acceptLookup(result).isEmpty());
  QFile marker(path + ".pending"); QVERIFY(marker.open(QIODevice::WriteOnly));
  QCOMPARE(marker.write("v1\n"), 3LL); marker.close();
  QVERIFY(reader.verifiedPath("960").isEmpty());
  QVERIFY(!reader.rememberLookup(result));
  QVERIFY(QFile::remove(marker.fileName()));
  QVERIFY(reader.verifiedPath("960").isEmpty());
}
void TrackCacheTest::stagedReplacementIsPrivateAndCleansUp() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto old = makeFile(cache, "961", "mp3", QByteArray(1024, 'x'));
  QVERIFY(!old.isEmpty());
  const auto part = cache.writePath("961", "mp3");
  QFile f(part); QVERIFY(f.open(QIODevice::WriteOnly));
  auto audio = QByteArray(2048, 'y'); audio.replace(0, 4, QByteArray::fromHex("fffb9064"));
  QCOMPARE(f.write(audio), qint64(audio.size())); f.close();
  QString stagePath;
  {
    auto job = TrackCache::prepareValidatedWrite(dir.path(), part, "961", "mp3");
    QVERIFY(job.replacement);
    const auto files = QDir(dir.path()).entryList({"*.replace-*.part"}, QDir::Files);
    QCOMPARE(files.size(), 1);
    stagePath = QDir(dir.path()).filePath(files.front());
    QCOMPARE(cache.totalBytes(), 1024LL);
    QCOMPARE(cache.pathFor("961", true), old);
    cache.setProtectedIdentities({QStringLiteral("961")});
    QString error; QVERIFY(!cache.finishPreparedWrite(job, 320, &error));
    QCOMPARE(QFileInfo(old).size(), 1024LL);
  }
  QVERIFY(!QFileInfo::exists(stagePath));
  QVERIFY(!QFileInfo::exists(part));
}
void TrackCacheTest::metadataObstructionPreservesAudio() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto old = makeFile(cache, "962", "mp3", QByteArray(1024, 'x'), 128);
  QVERIFY(!old.isEmpty());
  // Block the marker without touching the old valid audio or sidecars.
  QVERIFY(QDir().mkdir(old + ".pending"));
  QVERIFY(makeFile(cache, "962", "mp3", QByteArray(2048, 'y'), 320).isEmpty());
  QVERIFY(QDir().rmdir(old + ".pending"));
  QCOMPARE(cache.pathFor("962", true), old);
  QCOMPARE(QFileInfo(old).size(), 1024LL);
  int bitrate = 0; cache.loadMeta("962", nullptr, &bitrate); QCOMPARE(bitrate, 128);
}
void TrackCacheTest::lockedAudioRollsBackMetadata() {
#ifdef Q_OS_WIN
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto old = makeFile(cache, "963", "mp3", QByteArray(1024, 'x'), 128);
  QVERIFY(!old.isEmpty());
  const auto name = QDir::toNativeSeparators(old);
  // Share reads/writes, but deny deletion/rename of the target. No Qt mock.
  HANDLE handle = CreateFileW(reinterpret_cast<LPCWSTR>(name.utf16()), GENERIC_READ,
      FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  QVERIFY(handle != INVALID_HANDLE_VALUE);
  const auto result = makeFile(cache, "963", "mp3", QByteArray(2048, 'y'), 320);
  CloseHandle(handle);
  QVERIFY(result.isEmpty());
  QCOMPARE(cache.pathFor("963", true), old);
  QCOMPARE(QFileInfo(old).size(), 1024LL);
  QVERIFY(!QFileInfo::exists(old + ".pending"));
  int bitrate = 0; cache.loadMeta("963", nullptr, &bitrate); QCOMPARE(bitrate, 128);
#else
  QSKIP("Windows sharing semantics required");
#endif
}

void TrackCacheTest::lockedManifestRollsBackDigest() {
#ifdef Q_OS_WIN
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto old = makeFile(cache, "964", "mp3", QByteArray(1024, 'x'), 128);
  QVERIFY(!old.isEmpty());
  const auto name = QDir::toNativeSeparators(dir.filePath("964.meta"));
  HANDLE handle = CreateFileW(reinterpret_cast<LPCWSTR>(name.utf16()), GENERIC_READ,
      FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  QVERIFY(handle != INVALID_HANDLE_VALUE);
  const auto result = makeFile(cache, "964", "mp3", QByteArray(2048, 'y'), 320);
  CloseHandle(handle);
  QVERIFY(result.isEmpty());
  QCOMPARE(cache.pathFor("964", true), old);
  QCOMPARE(QFileInfo(old).size(), 1024LL);
  QVERIFY(!QFileInfo::exists(old + ".pending"));
  int bitrate = 0; cache.loadMeta("964", nullptr, &bitrate); QCOMPARE(bitrate, 128);
#else
  QSKIP("Windows sharing semantics required");
#endif
}

void TrackCacheTest::cancelledWorkKeepsPreviousCache() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto id = TrackCache::identityFor("965");
  const auto old = makeFile(cache, "965", "mp3", QByteArray(1024, 'x'), 128);
  QVERIFY(!old.isEmpty());
  const auto part = cache.writePath(id, "mp3");
  QFile f(part); QVERIFY(f.open(QIODevice::WriteOnly));
  auto bytes = QByteArray(2048, 'y'); bytes.replace(0, 4, QByteArray::fromHex("fffb9064"));
  QCOMPARE(f.write(bytes), qint64(bytes.size())); f.close();
  std::atomic<bool> cancel{true};
  QVERIFY(TrackCache::verifyLookup(dir.path(), id, &cancel).path.isEmpty());
  QVERIFY(TrackCache::prepareValidatedWrite(dir.path(), part, id, "mp3", &cancel).digest.isEmpty());
  QVERIFY(QFileInfo::exists(part));
  cancel.store(false);
  QCOMPARE(TrackCache::verifyLookup(dir.path(), id, &cancel).path, old);
  { const auto prepared = TrackCache::prepareValidatedWrite(dir.path(), part, id, "mp3", &cancel);
    QVERIFY(!prepared.digest.isEmpty()); }
  QCOMPARE(cache.pathFor(id, true), old);
  QCOMPARE(QFileInfo(old).size(), 1024LL);
  QVERIFY(QFile::remove(part));
}

// Keep the old mtime and size deliberately: the native identity/change stamp
// must reject the old worker result, not just the usual size/mtime checks.
void TrackCacheTest::sameSizeAndMtimeReplacementRejected() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto path = makeFile(cache, "966", "mp3", QByteArray(1024, 'x'));
  QVERIFY(!path.isEmpty());
  const auto lookup = TrackCache::verifyLookup(dir.path(), "966");
  QCOMPARE(lookup.path, path); QVERIFY(!lookup.stamp.isEmpty());
  cache.setProtectedIdentities({QStringLiteral("966")});
  QCOMPARE(cache.acceptLookup(lookup), path);
  QTest::qWait(30);
  QFile changed(path); QVERIFY(changed.open(QIODevice::ReadWrite));
  QVERIFY(changed.seek(10)); QCOMPARE(changed.write("y", 1), 1LL); QVERIFY(changed.flush());
  QVERIFY(changed.setFileTime(lookup.modified, QFileDevice::FileModificationTime)); changed.close();
  QCOMPARE(QFileInfo(path).size(), lookup.size);
  QCOMPARE(QFileInfo(path).lastModified(), lookup.modified);
  QVERIFY(cache.acceptLookup(lookup).isEmpty());
  QVERIFY(cache.verifiedPath("966").isEmpty());
  QVERIFY(TrackCache::verifyLookup(dir.path(), "966").path.isEmpty());
}
void TrackCacheTest::changedPreparedPartialRejected() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto old = makeFile(cache, "967", "mp3", QByteArray(1024, 'x'));
  QVERIFY(!old.isEmpty());
  const auto part = cache.writePath("967", "mp3");
  QFile f(part); QVERIFY(f.open(QIODevice::WriteOnly));
  auto bytes = QByteArray(2048, 'y'); bytes.replace(0, 4, QByteArray::fromHex("fffb9064"));
  QCOMPARE(f.write(bytes), qint64(bytes.size())); f.close();
  const auto prepared = TrackCache::prepareValidatedWrite(dir.path(), part, "967", "mp3");
  QVERIFY(!prepared.stamp.isEmpty()); QVERIFY(prepared.replacement);
  QTest::qWait(30);
  QVERIFY(f.open(QIODevice::ReadWrite)); QVERIFY(f.seek(10)); QCOMPARE(f.write("z", 1), 1LL); QVERIFY(f.flush());
  QVERIFY(f.setFileTime(prepared.modified, QFileDevice::FileModificationTime)); f.close();
  QCOMPARE(QFileInfo(part).size(), prepared.size); QCOMPARE(QFileInfo(part).lastModified(), prepared.modified);
  QString error; QVERIFY(!cache.finishPreparedWrite(prepared, 128, &error));
  QCOMPARE(cache.pathFor("967", true), old); QCOMPARE(QFileInfo(old).size(), 1024LL);
}
void TrackCacheTest::touchDoesNotChangeAudioMetadata() {
  QTemporaryDir dir; QVERIFY(dir.isValid());
  TrackCache cache; cache.setDirectory(dir.path());
  const auto a = makeFile(cache, "968", "mp3", QByteArray(1024, 'x'));
  const auto b = makeFile(cache, "969", "mp3", QByteArray(1024, 'y'));
  QVERIFY(!a.isEmpty() && !b.isEmpty()); ageFile(a, 60); ageFile(b, 30);
  const auto before = TrackCache::verifyLookup(dir.path(), "968");
  QVERIFY(cache.rememberLookup(before)); cache.touch("968");
  QCOMPARE(QFileInfo(a).lastModified(), before.modified);
  QCOMPARE(TrackCache::verifyLookup(dir.path(), "968").stamp, before.stamp);
  cache.setLimitBytes(1024); cache.evictIfNeeded();
  QVERIFY(QFileInfo::exists(a)); QVERIFY(!QFileInfo::exists(b));
}

QTEST_GUILESS_MAIN(TrackCacheTest)

#include "tst_track_cache.moc"
