#include <QGuiApplication>
#include <QIcon>
#include <QQuickItem>
#include <QStringList>
#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <QVariant>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlComponent>
#include <QMediaPlayer>
#include <QAudioOutput>
#include <QFile>
#include <QDir>
#include <QEventLoop>
#include <QTimer>
#include "src/Core/PortablePaths.h"

#include "src/Core/AppController.h"
#include "src/Core/AuthController.h"

#include "src/Crash/CrashHandler.h"
#include "src/Yandex/Account/AccountService.h"
#include "src/Yandex/Auth/YandexAuth.h"
#include "src/Yandex/Catalog/CoverImageProvider.h"

// Версию подставляет CMake из project(); значение по умолчанию нужно,
// если файл собирают в обход CMake.
#ifndef YAMUSIC_VERSION
#define YAMUSIC_VERSION "0.0.0"
#endif

// Repeater delegates are visual children; QObject ownership need not mirror that tree.
static QQuickItem *findVisualItem(QQuickItem *root, const QString &name) {
    if (!root) return nullptr;
    if (root->objectName() == name) return root;
    for (auto *child : root->childItems())
        if (auto *found = findVisualItem(child, name)) return found;
    return nullptr;
}

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);

    QCoreApplication::setOrganizationName("YaMusic");
    QCoreApplication::setOrganizationDomain("yandex.ru");
    QCoreApplication::setApplicationName("YaMusic");
    QCoreApplication::setApplicationVersion(QStringLiteral(YAMUSIC_VERSION));

    const QIcon appIcon(QStringLiteral(":/yamusic/branding/YaMusic.png"));
    app.setWindowIcon(appIcon);

    // Offline deployment smoke test: no account, token or server request.
    if (app.arguments().contains(QStringLiteral("--deployment-check"))) {
        QFile log(QDir(PortablePaths::root()).filePath(QStringLiteral("deployment-check.log")));
        if (!log.open(QIODevice::WriteOnly | QIODevice::Truncate)) return 10;
        QQmlApplicationEngine probeEngine;
        QQmlComponent component(&probeEngine);
        component.setData(R"qml(import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Window
import QtMultimedia
Item { }
)qml", QUrl());
        if (component.isLoading()) {
            QEventLoop wait;
            QTimer deadline;
            deadline.setSingleShot(true);
            QObject::connect(&deadline, &QTimer::timeout, &wait, &QEventLoop::quit);
            QObject::connect(&component, &QQmlComponent::statusChanged, &wait, &QEventLoop::quit);
            deadline.start(10000);
            if (component.isLoading()) wait.exec();
        }
        if (!component.isReady()) { log.write(component.errorString().toUtf8()); return 11; }
        QObject *probe = component.create();
        if (!probe) { log.write(component.errorString().toUtf8()); return 11; }
        delete probe;
        if (appIcon.isNull() || appIcon.pixmap(32, 32).isNull()) {
            log.write("Application icon resource unavailable\n"); return 13;
        }
#ifdef Q_OS_WIN
        if (!FindResourceW(nullptr, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(14))) {
            log.write("Windows executable icon resource missing\n"); return 13;
        }
#endif
        QQmlComponent sidebar(&probeEngine, QUrl(QStringLiteral("qrc:/qt/qml/YaMusic/Components/Sidebar.qml")));
        QObject *sidebarObject = sidebar.create();
        if (!sidebarObject) { log.write(sidebar.errorString().toUtf8()); return 14; }
        const QStringList sections = {"home", "search", "wave", "releases", "genres", "stations", "podcasts", "playlists", "sport", "liked", "stats", "localMusic", "settings"};
        for (const auto &section : sections) {
            auto *icon = findVisualItem(qobject_cast<QQuickItem *>(sidebarObject), QStringLiteral("navIcon_") + section);
            if (!icon || icon->property("pathData").toString().isEmpty() || icon->property("size").toReal() != 22) {
                log.write((QStringLiteral("Invalid sidebar icon: ") + section + QStringLiteral("\n")).toUtf8());
                delete sidebarObject; return 14;
            }
        }
        delete sidebarObject;
        QAudioOutput output;
        QMediaPlayer player;
        player.setAudioOutput(&output);
        if (!player.isAvailable()) { log.write("Qt multimedia unavailable\n"); return 12; }
        log.write("PASS: QML imports, application icon, sidebar icons and Qt multimedia initialization\n");
        return 0;
    }

    // Перехват падений ставится до первого окна: тогда в отчёт попадут и
    // сообщения журнала от запуска, а сам отчёт доживёт до следующего старта.
    Crash::install(QStringLiteral(YAMUSIC_VERSION));

    YandexAuth auth;

    AccountService accountService(
        &auth
    );

    AuthController authController(
        &auth,
        &accountService
    );

    AppController appController(
        &auth,
        &accountService
    );

    QQmlApplicationEngine engine;

    engine.addImageProvider(
        "yandex",
        new CoverImageProvider()
    );

    engine.rootContext()->setContextProperty(
        "authController",
        &authController
    );

    engine.rootContext()->setContextProperty(
        "appController",
        &appController
    );

    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &app,
        []() {
            QCoreApplication::exit(-1);
        },
        Qt::QueuedConnection
    );

    engine.loadFromModule(
        "YaMusic",
        "Main"
    );

    authController.retryAccount();
    return QGuiApplication::exec();
}