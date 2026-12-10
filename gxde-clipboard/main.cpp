// SPDX-FileCopyrightText: 2018 - 2026 UnionTech Software Technology Co., Ltd. & GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "clipboard_adaptor.h"
#include "clipboardcontroller.h"
#include "clipboardimageprovider.h"
#include "constants.h"
#include "gxde_clipboard_adaptor.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusInterface>
#include <QDir>
#include <QGuiApplication>
#include <QLocale>
#include <QLockFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTranslator>

#include <unistd.h>

namespace {

void loadTranslations(QGuiApplication &app, QTranslator &translator)
{
    QStringList locales;
    const QString envLang = qEnvironmentVariable("LANGUAGE");
    if (!envLang.isEmpty()) {
        for (QString part : envLang.split(QLatin1Char(':'), Qt::SkipEmptyParts)) {
            part.replace(QLatin1Char('-'), QLatin1Char('_'));
            locales.append(part);
        }
    }
    locales.append(QLocale::system().name());

    const QStringList searchDirs = {
        QStringLiteral("/usr/share/gxde-clipboard/translations"),
        QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                               QStringLiteral("gxde-clipboard/translations"),
                               QStandardPaths::LocateDirectory),
        QCoreApplication::applicationDirPath() + QStringLiteral("/translations"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../share/gxde-clipboard/translations"),
        QStringLiteral("/usr/share/dde-clipboard/translations"),
    };

    const QStringList prefixes = {
        QStringLiteral("gxde-clipboard"),
        QStringLiteral("dde-clipboard"),
    };

    for (const QString &dir : searchDirs) {
        if (dir.isEmpty() || !QDir(dir).exists()) {
            continue;
        }
        for (const QString &prefix : prefixes) {
            for (const QString &loc : locales) {
                if (translator.load(prefix + QLatin1Char('_') + loc, dir)) {
                    app.installTranslator(&translator);
                    return;
                }
            }
            if (translator.load(QLocale::system(), prefix, QStringLiteral("_"), dir)) {
                app.installTranslator(&translator);
                return;
            }
        }
    }
}

} // namespace

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("gxde"));
    app.setApplicationName(QStringLiteral("gxde-clipboard"));
    app.setApplicationDisplayName(QStringLiteral("GXDE Clipboard"));
    app.setApplicationVersion(QStringLiteral("7.0.0"));
    app.setQuitOnLastWindowClosed(false);

    QQuickStyle::setStyle(QStringLiteral("QtQuick.Controls.Gxde"));
    QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));

    QCommandLineOption alwaysShowOption(QStringLiteral("always-show"),
                                        QStringLiteral("Show the clipboard drawer and keep it visible"));
    QCommandLineOption themeOption(QStringLiteral("theme"),
                                   QStringLiteral("Drawer theme: dark (default), light, or auto (follow the system). "
                                                  "Overrides GXDE_CLIPBOARD_THEME and DDE_CLIPBOARD_THEME."),
                                   QStringLiteral("mode"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("GXDE Clipboard Manager (GXTK7)"));
    parser.addVersionOption();
    parser.addHelpOption();
    parser.addOption(alwaysShowOption);
    parser.addOption(themeOption);
    parser.process(app);

    QTranslator translator;
    loadTranslations(app, translator);

    const QString lockPath = QDir::tempPath()
        + QStringLiteral("/gxde-clipboard_%1.lock").arg(getuid());
    QLockFile lockFile(lockPath);
    lockFile.setStaleLockTime(0);
    if (!lockFile.tryLock(100)) {
        qWarning() << "gxde-clipboard is already running";
        return 0;
    }

    auto *imageProvider = new ClipboardImageProvider();
    ClipboardController controller(imageProvider, true);

    const bool alwaysShow = parser.isSet(alwaysShowOption);
    controller.setAlwaysShow(alwaysShow);

    if (parser.isSet(themeOption)) {
        controller.setThemeOverride(parser.value(themeOption));
    } else if (qEnvironmentVariableIsSet("GXDE_CLIPBOARD_THEME")) {
        controller.setThemeOverride(qEnvironmentVariable("GXDE_CLIPBOARD_THEME"));
    } else if (qEnvironmentVariableIsSet("DDE_CLIPBOARD_THEME")) {
        controller.setThemeOverride(qEnvironmentVariable("DDE_CLIPBOARD_THEME"));
    }

    // Trigger DBus activation of ClipboardLoader1 if installed on the system
    QDBusInterface loaderProbe(QStringLiteral("org.deepin.dde.ClipboardLoader1"),
                               QStringLiteral("/org/deepin/dde/ClipboardLoader1"),
                               QStringLiteral("org.deepin.dde.ClipboardLoader1"),
                               QDBusConnection::sessionBus());
    Q_UNUSED(loaderProbe)

    QDBusConnection connection = QDBusConnection::sessionBus();
    ClipboardAdaptor legacyAdaptor(&controller);
    GxdeClipboardAdaptor gxdeAdaptor(&controller);
    Q_UNUSED(legacyAdaptor)
    Q_UNUSED(gxdeAdaptor)

    // Register both native GXDE and legacy DDE D-Bus service names for seamless compatibility
    const bool registeredGxde = connection.registerService(DBusGxdeClipBoardService);
    const bool registeredLegacy = connection.registerService(DBusClipBoardService);
    if (!registeredGxde && !registeredLegacy) {
        qWarning() << "Failed to register DBus services:" << connection.lastError().message();
        return -1;
    }
    connection.registerObject(DBusGxdeClipBoardPath, &controller);
    connection.registerObject(DBusClipBoardPath, &controller);

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("clipboard"), imageProvider);
    engine.rootContext()->setContextProperty(QStringLiteral("clipboardController"), &controller);
    engine.rootContext()->setContextProperty(QStringLiteral("clipboardModel"), controller.model());
    engine.rootContext()->setContextProperty(QStringLiteral("clipboardFilterModel"), controller.filterModel());

    const QUrl mainQmlUrl(QStringLiteral("qrc:/qt/qml/GxdeClipboard/qml/Main.qml"));
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreated, &app,
        [mainQmlUrl, &controller, alwaysShow](QObject *obj, const QUrl &objUrl) {
            if (!obj && objUrl == mainQmlUrl) {
                QCoreApplication::exit(-1);
                return;
            }
            if (auto *win = qobject_cast<QQuickWindow *>(obj)) {
                controller.attachWindow(win);
                if (alwaysShow) {
                    QTimer::singleShot(0, &controller, &ClipboardController::Show);
                }
            }
        },
        Qt::DirectConnection);

    engine.load(mainQmlUrl);
    if (engine.rootObjects().isEmpty()) {
        return -1;
    }

    return app.exec();
}
