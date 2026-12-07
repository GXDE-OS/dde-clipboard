// SPDX-FileCopyrightText: 2018 - 2026 UnionTech Software Technology Co., Ltd. & GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "clipboardcontroller.h"

#include "constants.h"

#include <bernese/window_effects.h>
#include <bernese/window_geometry.h>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QGuiApplication>
#include <QVariantMap>

namespace {
constexpr int DockTop = 0;
constexpr int DockRight = 1;
constexpr int DockBottom = 2;
constexpr int DockLeft = 3;

const QString DockService = QStringLiteral("org.deepin.dde.Dock1");
const QString DockPath = QStringLiteral("/org/deepin/dde/Dock1");
const QString DaemonDockService = QStringLiteral("org.deepin.dde.daemon.Dock1");
const QString DaemonDockPath = QStringLiteral("/org/deepin/dde/daemon/Dock1");
const QString DisplayService = QStringLiteral("org.deepin.dde.Display1");
const QString DisplayPath = QStringLiteral("/org/deepin/dde/Display1");
const QString AppearanceService = QStringLiteral("org.deepin.dde.Appearance1");
const QString AppearancePath = QStringLiteral("/org/deepin/dde/Appearance1");
const QString XEventMonitorService = QStringLiteral("org.deepin.dde.XEventMonitor1");
const QString XEventMonitorPath = QStringLiteral("/org/deepin/dde/XEventMonitor1");
} // namespace

ClipboardController::ClipboardController(ClipboardImageProvider *imageProvider,
                                         bool monitorSystem,
                                         QObject *parent)
    : QObject(parent)
    , m_model(new ClipboardModel(imageProvider, monitorSystem, this))
    , m_filterModel(new ClipboardFilterModel(this))
    , m_toggleDebounce(new QTimer(this))
{
    m_filterModel->setClipboardModel(m_model);

    m_toggleDebounce->setInterval(120);
    m_toggleDebounce->setSingleShot(true);

    connect(m_model, &ClipboardModel::dataReborn, this, [this]() {
        if (!m_alwaysShow) {
            Hide();
        }
    });

    if (monitorSystem) {
        m_panelOpacity = queryAppearanceOpacity();
        connectDesktopServices();
    }
}

ClipboardController::~ClipboardController()
{
    unregisterXEventMonitor();
}

void ClipboardController::attachWindow(QQuickWindow *window)
{
    if (m_window == window) {
        return;
    }
    m_window = window;
    if (!m_window) {
        return;
    }

    connect(m_window, &QWindow::visibleChanged, this, &ClipboardController::onWindowVisibleChanged);
    connect(m_window, &QWindow::activeChanged, this, &ClipboardController::onWindowActiveChanged);
    connect(m_window, &QWindow::widthChanged, this, &ClipboardController::refreshWindowEffects);
    connect(m_window, &QWindow::heightChanged, this, &ClipboardController::refreshWindowEffects);

    refreshWindowEffects();
    updateGeometry();
}

bool ClipboardController::clipboardVisible() const
{
    return m_window ? m_window->isVisible() : m_visible;
}

void ClipboardController::setAlwaysShow(bool alwaysShow)
{
    if (m_alwaysShow == alwaysShow) {
        return;
    }
    m_alwaysShow = alwaysShow;
    Q_EMIT alwaysShowChanged();
}

int ClipboardController::cornerRadius() const
{
    return m_compositing ? WindowCornerRadius : 0;
}

void ClipboardController::setThemeOverride(const QString &mode)
{
    const QString normalized = mode.trimmed().toLower();
    if (m_themeOverride == normalized) {
        return;
    }
    m_themeOverride = normalized;
    Q_EMIT themeOverrideChanged();
}

void ClipboardController::Toggle()
{
    if (m_toggleDebounce->isActive()) {
        return;
    }
    if (clipboardVisible()) {
        Hide();
    } else {
        Show();
    }
}

void ClipboardController::Show()
{
    if (m_toggleDebounce->isActive()) {
        return;
    }
    m_toggleDebounce->start();

    if (!m_window) {
        if (!m_visible) {
            m_visible = true;
            Q_EMIT clipboardVisibleChanged(true);
        }
        return;
    }

    m_model->refreshTimestamps();
    updateGeometry();
    m_window->show();
    m_window->raise();
    m_window->requestActivate();

    QTimer::singleShot(0, this, [this]() {
        if (!m_window || !m_window->isVisible()) {
            return;
        }
        updateGeometry();
        refreshWindowEffects();
    });
}

void ClipboardController::Hide()
{
    if (m_alwaysShow) {
        return;
    }
    if (m_toggleDebounce->isActive()) {
        return;
    }
    m_toggleDebounce->start();

    if (!m_window) {
        if (m_visible) {
            m_visible = false;
            Q_EMIT clipboardVisibleChanged(false);
        }
        return;
    }

    if (m_window->isVisible()) {
        m_window->hide();
    }
}

bool ClipboardController::IsShown() const
{
    return clipboardVisible();
}

void ClipboardController::updateGeometry()
{
    if (!m_window) {
        return;
    }

    QScreen *screen = nullptr;
    const QRect rect = computeDrawerGeometry(&screen);
    if (!rect.isValid() || rect.isEmpty()) {
        return;
    }

    m_window->setMinimumSize(rect.size());
    m_window->setMaximumSize(rect.size());
    bernese::window_utils::SetTopLevelWindowGeometry(m_window, screen, rect);

    if (Globals::isWayland() && m_window->isVisible()) {
        bernese::window_effects::SetWindowPosition(m_window, rect.topLeft());
    }
}

void ClipboardController::refreshWindowEffects()
{
    const bool newCompositing = Globals::isWayland() || bernese::window_effects::HasCompositingManager();
    const bool newBlur = bernese::window_effects::IsBlurBehindSupported();
    if (newCompositing != m_compositing || newBlur != m_blurSupported) {
        m_compositing = newCompositing;
        m_blurSupported = newBlur;
        Q_EMIT windowEffectsChanged();
    }

    if (!m_window || !m_window->isVisible()) {
        return;
    }

    const int radius = cornerRadius();
    bernese::window_effects::SetNoTitleBar(m_window, true);
    if (radius > 0) {
        bernese::window_effects::SetWindowRadius(m_window, radius);
    }

    if (m_blurSupported) {
        const QRect area(0, 0, m_window->width(), m_window->height());
        bernese::window_effects::SetBlurBehind(m_window, {area}, radius);
    } else {
        bernese::window_effects::ClearBlurBehind(m_window);
    }
}

void ClipboardController::onWindowVisibleChanged(bool visible)
{
    m_visible = visible;
    Q_EMIT clipboardVisibleChanged(visible);
    if (visible) {
        QTimer::singleShot(0, this, &ClipboardController::refreshWindowEffects);
    }
}

void ClipboardController::onWindowActiveChanged()
{
    if (!m_window || m_alwaysShow) {
        return;
    }
    if (!m_window->isActive() && m_window->isVisible()) {
        // Delay slightly so transient clicks on menus/popups within the window don't dismiss it
        QTimer::singleShot(60, this, [this]() {
            if (m_window && !m_window->isActive() && m_window->isVisible() && !m_alwaysShow) {
                m_window->hide();
            }
        });
    }
}

void ClipboardController::onDockPropertiesChanged(const QDBusMessage &msg)
{
    Q_UNUSED(msg)
    updateGeometry();
}

void ClipboardController::onAppearancePropertiesChanged(const QDBusMessage &msg)
{
    if (msg.arguments().size() < 2) {
        return;
    }
    const QVariantMap changed = qdbus_cast<QVariantMap>(msg.arguments().at(1).value<QDBusArgument>());
    if (changed.contains(QStringLiteral("Opacity"))) {
        const double val = changed.value(QStringLiteral("Opacity")).toDouble();
        if (val > 0.1 && val <= 1.0 && !qFuzzyCompare(val, m_panelOpacity)) {
            m_panelOpacity = val;
            Q_EMIT panelOpacityChanged();
        }
    }
}

void ClipboardController::onXEventButtonRelease(int button, int x, int y, const QString &key)
{
    Q_UNUSED(button)
    if (m_alwaysShow || !m_window || !m_window->isVisible()) {
        return;
    }
    if (!m_xEventMonitorKey.isEmpty() && key != m_xEventMonitorKey) {
        return;
    }

    const qreal dpr = m_window->devicePixelRatio();
    const QPoint logicalPos(qRound(x / dpr), qRound(y / dpr));
    if (!m_window->geometry().contains(logicalPos)) {
        Hide();
    }
}

void ClipboardController::registerXEventMonitor()
{
    if (Globals::isWayland()) {
        return;
    }
    unregisterXEventMonitor();

    QDBusInterface monitor(XEventMonitorService, XEventMonitorPath, XEventMonitorService,
                           QDBusConnection::sessionBus());
    if (!monitor.isValid()) {
        return;
    }

    QDBusReply<QString> reply = monitor.call(QStringLiteral("RegisterFullScreen"));
    if (!reply.isValid()) {
        return;
    }
    m_xEventMonitorKey = reply.value();
    QDBusConnection::sessionBus().connect(
        XEventMonitorService, XEventMonitorPath, XEventMonitorService,
        QStringLiteral("ButtonRelease"),
        this, SLOT(onXEventButtonRelease(int, int, int, QString)));
}

void ClipboardController::unregisterXEventMonitor()
{
    if (m_xEventMonitorKey.isEmpty()) {
        return;
    }
    QDBusInterface monitor(XEventMonitorService, XEventMonitorPath, XEventMonitorService,
                           QDBusConnection::sessionBus());
    if (monitor.isValid()) {
        monitor.asyncCall(QStringLiteral("UnregisterArea"), m_xEventMonitorKey);
    }
    m_xEventMonitorKey.clear();
}

ClipboardController::DockState ClipboardController::queryDockState() const
{
    DockState state;

    QDBusInterface dockInter(DockService, DockPath, DockService, QDBusConnection::sessionBus());
    if (dockInter.isValid()) {
        const QVariant geom = dockInter.property("geometry");
        if (geom.canConvert<QRect>()) {
            state.geometry = geom.toRect();
        }
    }

    QDBusInterface daemonDock(DaemonDockService, DaemonDockPath, DaemonDockService,
                              QDBusConnection::sessionBus());
    if (daemonDock.isValid()) {
        const QVariant pos = daemonDock.property("Position");
        if (pos.isValid()) {
            state.position = pos.toInt();
        }
        const QVariant mode = daemonDock.property("DisplayMode");
        if (mode.isValid()) {
            state.displayMode = mode.toInt();
        }
    }

    return state;
}

QScreen *ClipboardController::targetScreenForDock(const QRect &dockGeom) const
{
    if (dockGeom.isValid() && !dockGeom.isEmpty()) {
        const qreal dpr = QGuiApplication::primaryScreen()
            ? QGuiApplication::primaryScreen()->devicePixelRatio()
            : 1.0;
        const QPoint center = dockGeom.center() / dpr;
        for (QScreen *screen : QGuiApplication::screens()) {
            if (screen && screen->geometry().contains(center)) {
                return screen;
            }
        }
    }
    return QGuiApplication::primaryScreen();
}

QRect ClipboardController::computeDrawerGeometry(QScreen **outScreen) const
{
    const DockState dock = queryDockState();
    QScreen *screen = targetScreenForDock(dock.geometry);
    if (outScreen) {
        *outScreen = screen;
    }
    if (!screen) {
        return QRect(WindowMargin, WindowMargin, WindowWidth, 680);
    }

    QRect rect = screen->geometry();
    const qreal dpr = qMax<qreal>(1.0, screen->devicePixelRatio());
    QRect dockRect = dock.geometry;
    if (dockRect.isValid() && !dockRect.isEmpty()) {
        dockRect = QRect(qRound(dockRect.x() / dpr),
                         qRound(dockRect.y() / dpr),
                         qRound(dockRect.width() / dpr),
                         qRound(dockRect.height() / dpr));
    } else {
        // Fallback to Qt's availableGeometry when DDE dock DBus is not running
        rect = screen->availableGeometry();
    }

    rect.setWidth(WindowWidth);

    if (dockRect.isValid() && !dockRect.isEmpty()) {
        switch (dock.position) {
        case DockTop:
            rect.moveTop(rect.top() + dockRect.height());
            rect.setHeight(rect.height() - dockRect.height());
            break;
        case DockBottom:
            rect.setHeight(rect.height() - dockRect.height());
            break;
        case DockLeft:
            rect.moveLeft(rect.left() + dockRect.width());
            break;
        case DockRight:
        default:
            break;
        }
    }

    // Reserve top/bottom and left edge margins matching GXDE side drawer geometry
    rect -= QMargins(0, WindowMargin, 0, WindowMargin);
    rect.moveLeft(rect.left() + WindowMargin);

    // Extra margin for Fashion Mode dock when visible
    if (dock.displayMode == 0 && dockRect.width() * dockRect.height() > 0) {
        switch (dock.position) {
        case DockTop:
            rect -= QMargins(0, WindowMargin, 0, 0);
            break;
        case DockBottom:
            rect -= QMargins(0, 0, 0, WindowMargin);
            break;
        case DockLeft:
            rect.moveLeft(rect.left() + WindowMargin);
            break;
        default:
            break;
        }
    }

    rect.setHeight(qMax(360, rect.height()));
    return rect;
}

double ClipboardController::queryAppearanceOpacity() const
{
    QDBusInterface appearance(AppearanceService, AppearancePath, AppearanceService,
                              QDBusConnection::sessionBus());
    if (appearance.isValid()) {
        const QVariant val = appearance.property("Opacity");
        if (val.isValid()) {
            const double opacity = val.toDouble();
            if (opacity > 0.1 && opacity <= 1.0) {
                return opacity;
            }
        }
    }
    return 0.88;
}

void ClipboardController::connectDesktopServices()
{
    auto bus = QDBusConnection::sessionBus();

    bus.connect(DockService, DockPath,
                QStringLiteral("org.freedesktop.DBus.Properties"),
                QStringLiteral("PropertiesChanged"),
                this, SLOT(onDockPropertiesChanged(QDBusMessage)));

    bus.connect(DaemonDockService, DaemonDockPath,
                QStringLiteral("org.freedesktop.DBus.Properties"),
                QStringLiteral("PropertiesChanged"),
                this, SLOT(onDockPropertiesChanged(QDBusMessage)));

    bus.connect(DisplayService, DisplayPath, DisplayService,
                QStringLiteral("PrimaryRectChanged"),
                this, SLOT(updateGeometry()));

    bus.connect(AppearanceService, AppearancePath,
                QStringLiteral("org.freedesktop.DBus.Properties"),
                QStringLiteral("PropertiesChanged"),
                this, SLOT(onAppearancePropertiesChanged(QDBusMessage)));

    if (QGuiApplication::instance()) {
        connect(qGuiApp, &QGuiApplication::screenAdded, this, &ClipboardController::updateGeometry);
        connect(qGuiApp, &QGuiApplication::screenRemoved, this, &ClipboardController::updateGeometry);
        connect(qGuiApp, &QGuiApplication::primaryScreenChanged, this, &ClipboardController::updateGeometry);
    }

    if (!Globals::isWayland()) {
        registerXEventMonitor();
        m_xEventWatcher = new QDBusServiceWatcher(
            XEventMonitorService, bus,
            QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration,
            this);
        connect(m_xEventWatcher, &QDBusServiceWatcher::serviceRegistered,
                this, &ClipboardController::registerXEventMonitor);
        connect(m_xEventWatcher, &QDBusServiceWatcher::serviceUnregistered,
                this, &ClipboardController::unregisterXEventMonitor);
    }
}
