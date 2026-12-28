#include "../src/Core/CoverDiskCache.h"
#include <QDateTime>
#include <QFile>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTest>

namespace {
bool createEntry(const QString &path, qint64 size, int ageSeconds) {
  QFile file(path);
  return file.open(QIODevice::ReadWrite) && file.resize(size) &&
         file.setFileTime(QDateTime::currentDateTimeUtc().addSecs(-ageSeconds),
                          QFileDevice::FileModificationTime);
}
}

class CoverDiskCacheTest : public QObject {
  Q_OBJECT
private slots:
  void prunesOldestAcrossFormatsAndKeepsCurrent() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    CoverDiskCache cache(directory.path());
    constexpr auto mib = CoverDiskCache::bytesPerMiB;
    const QString coverUri = QStringLiteral("avatars.yandex.net/current/%25%25");
    const auto currentPng = cache.artworkPath(QStringLiteral("https://avatars.yandex.net/current/200x200"));
    const auto currentJpg = cache.mediaPath(QStringLiteral("123"), coverUri);
    const auto oldest = cache.artworkPath(QStringLiteral("other.png"));
    const auto latest = cache.mediaPath(QStringLiteral("456"), QStringLiteral("other.jpg"));
    const auto legacy = directory.filePath(QStringLiteral("123456789.jpg"));
    const auto unrelated = directory.filePath(QStringLiteral("user.png"));

    cache.protectCurrent(QStringLiteral("123"), coverUri);
    QVERIFY(createEntry(currentPng, 25 * mib, 900));
    QVERIFY(createEntry(currentJpg, 26 * mib, 800));
    QVERIFY(createEntry(oldest, 55 * mib, 700));
    QVERIFY(createEntry(latest, 40 * mib, 600));
    QVERIFY(createEntry(legacy, 4 * mib, 1000));
    QVERIFY(createEntry(unrelated, 15 * mib, 1000));
    QCOMPARE(cache.maintain(false).bytes, 150 * mib);
    QVERIFY(QFile::exists(oldest));

    QVERIFY(createEntry(latest, 50 * mib, 600));
    QCOMPARE(cache.maintain(false).bytes, 101 * mib);
    QVERIFY(!QFile::exists(legacy));
    QVERIFY(!QFile::exists(oldest));
    QVERIFY(QFile::exists(latest));
    QVERIFY(QFile::exists(currentPng));
    QVERIFY(QFile::exists(currentJpg));
    QVERIFY(QFile::exists(unrelated));

    const auto remaining = cache.maintain(true);
    QCOMPARE(remaining.bytes, 51 * mib);
    QVERIFY(!remaining.removalFailed);
    QVERIFY(!QFile::exists(latest));
    QVERIFY(QFile::exists(currentPng));
    QVERIFY(QFile::exists(currentJpg));
    QVERIFY(QFile::exists(unrelated));
  }

  void accessRefreshesRecencyAndCommitTriggersMaintenance() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    CoverDiskCache cache(directory.path());
    constexpr auto mib = CoverDiskCache::bytesPerMiB;
    const auto reused = cache.artworkPath(QStringLiteral("reused"));
    const auto stale = cache.mediaPath(QStringLiteral("321"), QStringLiteral("stale"));
    QVERIFY(createEntry(reused, 75 * mib, 3600));
    QVERIFY(createEntry(stale, 75 * mib, 1800));
    QVERIFY(cache.markUsed(reused));

    const auto fresh = cache.artworkPath(QStringLiteral("fresh"));
    QSaveFile file(fresh);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write("x"), 1);
    const auto revision = cache.writeRevision();
    QVERIFY(cache.commit(file));
    QCOMPARE(cache.writeRevision(), revision + 1);
    QCOMPARE(cache.maintain(false).bytes, 75 * mib + 1);
    QVERIFY(QFile::exists(reused));
    QVERIFY(!QFile::exists(stale));
    QVERIFY(QFile::exists(fresh));
  }
};

QTEST_GUILESS_MAIN(CoverDiskCacheTest)
#include "tst_cover_disk_cache.moc"
