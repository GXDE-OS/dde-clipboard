// SPDX-FileCopyrightText: 2018 - 2026 UnionTech Software Technology Co., Ltd. & GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef CLIPBOARDCONTROLLER_H
#define CLIPBOARDCONTROLLER_H

#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QObject>
#include <QQuickWindow>
#include <QRect>
#include <QScreen>
#include <QTimer>

#include "clipboardfiltermodel.h"
#include "clipboardmodel.h"

class ClipboardImageProvider;

class ClipboardController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool clipboardVisible READ clipboardVisible NOTIFY clipboardVisibleChanged)
    Q_PROPERTY(bool alwaysShow READ alwaysShow WRITE setAlwaysShow NOTIFY alwaysShowChanged)
    Q_PROPERTY(bool compositing READ compositing NOTIFY windowEffectsChanged)
    Q_PROPERTY(bool blurSupported READ blurSupported NOTIFY windowEffectsChanged)
    Q_PROPERTY(double panelOpacity READ panelOpacity NOTIFY panelOpacityChanged)
    Q_PROPERTY(int cornerRadius READ cornerRadius NOTIFY windowEffectsChanged)
    Q_PROPERTY(QString themeOverride READ themeOverride WRITE setThemeOverride NOTIFY themeOverrideChanged)

public:
    explicit ClipboardController(ClipboardImageProvider *imageProvider = nullptr,
                                 bool monitorSystem = true,
                                 QObject *parent = nullptr);
    ~ClipboardController() override;

    ClipboardModel *model() const { return m_model; }
    ClipboardFilterModel *filterModel() const { return m_filterModel; }

    void attachWindow(QQuickWindow *window);
    QQuickWindow *window() const { return m_window; }

    bool clipboardVisible() const;
    bool alwaysShow() const { return m_alwaysShow; }
    void setAlwaysShow(bool alwaysShow);

    bool compositing() const { return m_compositing; }
    bool blurSupported() const { return m_blurSupported; }
    double panelOpacity() const { return m_panelOpacity; }
    int cornerRadius() const;

    QString themeOverride() const { return m_themeOverride; }
    void setThemeOverride(const QString &mode);

public Q_SLOTS:
    void Toggle();
    void Show();
    void Hide();
    bool IsShown() const;

    void updateGeometry();
    void refreshWindowEffects();

Q_SIGNALS:
    void clipboardVisibleChanged(bool visible);
    void alwaysShowChanged();
    void windowEffectsChanged();
    void panelOpacityChanged();
    void themeOverrideChanged();

private Q_SLOTS:
    void onWindowVisibleChanged(bool visible);
    void onWindowActiveChanged();
    void onDockPropertiesChanged(const QDBusMessage &msg);
    void onAppearancePropertiesChanged(const QDBusMessage &msg);
    void onXEventButtonRelease(int button, int x, int y, const QString &key);
    void registerXEventMonitor();
    void unregisterXEventMonitor();

private:
    struct DockState {
        QRect geometry;
        int position = 2;    // 0: Top, 1: Right, 2: Bottom, 3: Left
        int displayMode = 1; // 0: Fashion, 1: Efficient
    };

    DockState queryDockState() const;
    QScreen *targetScreenForDock(const QRect &dockGeom) const;
    QRect computeDrawerGeometry(QScreen **outScreen = nullptr) const;
    double queryAppearanceOpacity() const;
    void connectDesktopServices();

    ClipboardModel *m_model = nullptr;
    ClipboardFilterModel *m_filterModel = nullptr;
    QQuickWindow *m_window = nullptr;
    QTimer *m_toggleDebounce = nullptr;
    QDBusServiceWatcher *m_xEventWatcher = nullptr;
    QString m_xEventMonitorKey;

    bool m_visible = false;
    bool m_alwaysShow = false;
    bool m_compositing = false;
    bool m_blurSupported = false;
    double m_panelOpacity = 0.88;
    QString m_themeOverride = QStringLiteral("auto");
};

#endif // CLIPBOARDCONTROLLER_H
