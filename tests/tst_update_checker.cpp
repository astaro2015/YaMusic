#include "../src/Update/UpdateChecker.h"
#include "../src/Yandex/BoundedReply.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QTest>
#include <cstring>

class ReleaseReply : public QNetworkReply {
  QByteArray data;
  qint64 offset = 0;
public:
  explicit ReleaseReply(QByteArray body, int http = 200) : data(std::move(body)) {
    setAttribute(QNetworkRequest::HttpStatusCodeAttribute, http);
    open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    setFinished(true);
  }
  void abort() override {}
  qint64 bytesAvailable() const override { return data.size() - offset + QNetworkReply::bytesAvailable(); }
protected:
  qint64 readData(char *dest, qint64 size) override {
    const auto count = qMin(size, data.size() - offset);
    if (count <= 0) return -1;
    std::memcpy(dest, data.constData() + offset, size_t(count));
    offset += count;
    return count;
  }
};

namespace Update {
class UpdateCheckerTest : public QObject {
  Q_OBJECT
  QJsonObject release(const QString &version) {
    return {{"tag_name", "v" + version}, {"name", "YaMusic " + version},
            {"html_url", "https://github.com/astaro2015/YaMusic/releases/tag/v" + version}};
  }
  void deliver(UpdateChecker &checker, const QByteArray &body, int http = 200) {
    auto *reply = boundedReply(new ReleaseReply(body, http), 2 * 1024 * 1024);
    checker.m_reply = reply;
    checker.m_checking = true;
    checker.handleReply(reply);
  }
private slots:
  void selectsNewerOwnStableRelease() {
    UpdateChecker checker;
    checker.setCurrentVersion("1.0.31");
    QCOMPARE(checker.m_repository, QString("astaro2015/YaMusic"));
    auto draft = release("9.0.0"); draft.insert("draft", true);
    auto preview = release("8.0.0"); preview.insert("prerelease", true);
    auto other = release("7.0.0"); other.insert("html_url", "https://github.com/andfriden/YaMusic/releases/tag/v7.0.0");
    int available = 0;
    connect(&checker, &UpdateChecker::updateAvailable, this, [&](const ReleaseInfo &) { ++available; });
    deliver(checker, QJsonDocument(QJsonArray{release("1.0.27"), draft, preview, other, release("1.0.32")}).toJson());
    QCOMPARE(available, 1);
    QCOMPARE(checker.availableRelease().version, QString("1.0.32"));
    QVERIFY(!checker.isChecking());
  }
  void olderAndEqualVersionsDoNotNotify() {
    UpdateChecker checker; checker.setCurrentVersion("1.0.31");
    int latest = 0, available = 0;
    connect(&checker, &UpdateChecker::upToDate, this, [&](const QString &) { ++latest; });
    connect(&checker, &UpdateChecker::updateAvailable, this, [&](const ReleaseInfo &) { ++available; });
    deliver(checker, QJsonDocument(QJsonArray{release("1.0.30"), release("1.0.31")}).toJson());
    QCOMPARE(latest, 1); QCOMPARE(available, 0);
  }
  void reportsFailedAndMalformedResponses() {
    UpdateChecker checker; checker.setCurrentVersion("1.0.31");
    int failures = 0;
    connect(&checker, &UpdateChecker::checkFailed, this, [&](const QString &) { ++failures; });
    deliver(checker, "{}", 403);
    deliver(checker, "not json");
    QCOMPARE(failures, 2);
    QVERIFY(!checker.isChecking());
  }
};
}
QTEST_GUILESS_MAIN(Update::UpdateCheckerTest)
#include "tst_update_checker.moc"
