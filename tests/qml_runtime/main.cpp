#include <QtQuickTest/quicktest.h>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <QQmlEngine>
#include <QQmlContext>
#include <QUrl>
#include "../../src/Core/LocalMusic.h"

class LocalBrowserFixture : public QObject {
    Q_OBJECT
    QTemporaryDir directory;
public:
    Q_INVOKABLE QUrl normalize(const QUrl &url) const { return LocalMusic::normalizedFolder(url); }
public slots:
    void qmlEngineAvailable(QQmlEngine *engine) {
        if (!directory.isValid()) qFatal("Cannot create local browser fixture");
        QDir dir(directory.path());
        if (!dir.mkpath("first") || !dir.mkpath("second")) qFatal("Cannot create fixture directories");
        for (int i = 0; i < 80; ++i) {
            QFile f(dir.filePath(QStringLiteral("first/%1.flac").arg(i, 2, 10, QLatin1Char('0'))));
            if (!f.open(QIODevice::WriteOnly)) qFatal("Cannot create fixture file");
        }
        engine->rootContext()->setContextProperty("localBrowserFixture", this);
        engine->rootContext()->setContextProperty("localBrowserRoot", QUrl::fromLocalFile(directory.path()));
        engine->rootContext()->setContextProperty("localBrowserFirst", QUrl::fromLocalFile(dir.filePath("first")));
        engine->rootContext()->setContextProperty("localBrowserSecond", QUrl::fromLocalFile(dir.filePath("second")));
        engine->rootContext()->setContextProperty("localBrowserLastFile", dir.filePath("first/79.flac"));
        engine->rootContext()->setContextProperty("localBrowserFirstFile", dir.filePath("first/00.flac"));
    }
};
QUICK_TEST_MAIN_WITH_SETUP(modern_button_runtime, LocalBrowserFixture)
#include "main.moc"
