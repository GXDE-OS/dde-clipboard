// SPDX-FileCopyrightText: 2018 - 2026 UnionTech Software Technology Co., Ltd. & GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "clipboardcontroller.h"

#include "constants.h"

#include <bernese/window_effects.h>
#include <bernese/window_geometry.h>

#ifdef HAVE_LAYERSHELLQT
#include <LayerShellQt/Window>
#endif

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDrag>
#include <QFont>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QMargins>
#include <QPainter>
#include <QPainterPath>
#include <QVariantMap>

#include <type_traits>

namespace {
constexpr int DockTop = 0;
constexpr int DockRight = 1;
constexpr int DockBottom = 2;
constexpr int DockLeft = 3;

// GXDE native daemon + legacy DDE15/20 + DDE23/V25 D-Bus names
const QString GxdeDaemonDockService = QStringLiteral("top.gxde.daemon.dock");
const QString GxdeDaemonDockPath = QStringLiteral("/top/gxde/daemon/dock");
const QString LegacyDockService = QStringLiteral("com.deepin.dde.Dock");
const QString LegacyDockPath = QStringLiteral("/com/deepin/dde/Dock");
const QString LegacyDaemonDockService = QStringLiteral("com.deepin.dde.daemon.Dock");
const QString LegacyDaemonDockPath = QStringLiteral("/com/deepin/dde/daemon/Dock");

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

QRect parseDBusRectVariant(const QVariant &val)
{
    if (!val.isValid()) {
        return {};
    }
    if (val.canConvert<QRect>()) {
        return val.toRect();
    }
    if (val.canConvert<QDBusArgument>()) {
        const auto arg = val.value<QDBusArgument>();
        if (arg.currentType() == QDBusArgument::StructureType) {
            qint32 x = 0;
            qint32 y = 0;
            quint32 w = 0;
            quint32 h = 0;
            arg.beginStructure();
            arg >> x >> y >> w >> h;
            arg.endStructure();
            if (w > 0 && h > 0) {
                return QRect(x, y, static_cast<int>(w), static_cast<int>(h));
            }
        }
    }
    return {};
}

#ifdef HAVE_LAYERSHELLQT
template <typename T, typename = void>
struct HasSetDesiredSize : std::false_type {};
template <typename T>
struct HasSetDesiredSize<T, std::void_t<decltype(std::declval<T *>()->setDesiredSize(QSize()))>> : std::true_type {};

template <typename T>
void applyDesiredSize(T *layer, const QSize &size)
{
    if constexpr (HasSetDesiredSize<T>::value) {
        layer->setDesiredSize(size);
    } else {
        Q_UNUSED(layer)
        Q_UNUSED(size)
    }
}

template <typename T, typename = void>
struct HasSetWantsToBeOnActiveScreen : std::false_type {};
template <typename T>
struct HasSetWantsToBeOnActiveScreen<T, std::void_t<decltype(std::declval<T *>()->setWantsToBeOnActiveScreen(true))>> : std::true_type {};

template <typename T>
void applyActiveScreenConfig(T *layer)
{
    if constexpr (HasSetWantsToBeOnActiveScreen<T>::value) {
        layer->setWantsToBeOnActiveScreen(true);
    } else {
        layer->setScreenConfiguration(T::ScreenFromCompositor);
    }
}

template <typename T, typename = void>
struct HasSetActivateOnShow : std::false_type {};
template <typename T>
struct HasSetActivateOnShow<T, std::void_t<decltype(std::declval<T *>()->setActivateOnShow(true))>> : std::true_type {};

template <typename T>
void applyActivateOnShow(T *layer, bool activate)
{
    if constexpr (HasSetActivateOnShow<T>::value) {
        layer->setActivateOnShow(activate);
    } else {
        Q_UNUSED(layer)
        Q_UNUSED(activate)
    }
}
#endif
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

    if (Globals::isWayland()) {
        m_usingLayerShell = configureWaylandLayerShell();
    }

    connect(m_window, &QWindow::visibleChanged, this, &ClipboardController::onWindowVisibleChanged);
    connect(m_window, &QWindow::activeChanged, this, &ClipboardController::onWindowActiveChanged);
    connect(m_window, &QWindow::widthChanged, this, &ClipboardController::refreshWindowEffects);
    connect(m_window, &QWindow::heightChanged, this, &ClipboardController::refreshWindowEffects);

    refreshWindowEffects();
    updateGeometry();
}

bool ClipboardController::configureWaylandLayerShell()
{
#ifdef HAVE_LAYERSHELLQT
    if (!m_window || !Globals::isWayland()) {
        return false;
    }

    // Avoid Qt::Tool on Wayland layer-shell windows so QtWayland always creates
    // a top-level zwlr_layer_surface_v1 instead of a transient/popup surface.
    const Qt::WindowFlags desiredFlags = Qt::Window | Qt::FramelessWindowHint;
    if (m_window->flags() != desiredFlags) {
        m_window->setFlags(desiredFlags);
    }

    LayerShellQt::Window *layer = LayerShellQt::Window::get(m_window);
    if (!layer) {
        return false;
    }

    // Use wlr-layer-shell (exclusiveZone = 0, anchored Top+Bottom+Left) so Wayland
    // compositors like flake-wm automatically fit the drawer inside the usable area
    // between gxde-top-panel and gxde-dock without ever being overlapped by either.
    layer->setScope(QStringLiteral("gxde-clipboard"));
    layer->setLayer(LayerShellQt::Window::LayerTop);
    layer->setAnchors(LayerShellQt::Window::Anchors(
        LayerShellQt::Window::AnchorLeft
        | LayerShellQt::Window::AnchorTop
        | LayerShellQt::Window::AnchorBottom));
    layer->setExclusiveZone(0);
    layer->setMargins(QMargins(WindowMargin, WindowMargin, 0, WindowMargin));
    layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityOnDemand);
    layer->setCloseOnDismissed(false);

    applyDesiredSize(layer, QSize(WindowWidth, 0));
    applyActivateOnShow(layer, true);
    applyActiveScreenConfig(layer);

    m_window->setMinimumWidth(WindowWidth);
    m_window->setMaximumWidth(WindowWidth);
    m_window->setMinimumHeight(240);
    m_window->setMaximumHeight(16777215);

    // Provide a sensible initial height before first map in case the Wayland
    // compositor lacks wlr-layer-shell and Qt falls back to xdg-shell.
    if (!m_window->isVisible()) {
        const QRect fallbackRect = computeDrawerGeometry();
        if (fallbackRect.isValid() && !fallbackRect.isEmpty()) {
            m_window->resize(WindowWidth, fallbackRect.height());
        }
    }
    return true;
#else
    return false;
#endif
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

QMimeData *ClipboardController::createDragMimeData(quint64 id) const
{
    ItemData *item = m_model ? m_model->itemById(id) : nullptr;
    if (!item || !item->dataEnabled()) {
        return nullptr;
    }
    if (item->type() == File && !item->recheckFileAvailability()) {
        const int row = m_model->indexOfId(id);
        if (row >= 0) {
            const QModelIndex idx = m_model->index(row);
            Q_EMIT m_model->dataChanged(idx, idx, {ClipboardModel::EnabledRole, ClipboardModel::SubTitleRole});
        }
        return nullptr;
    }
    return item->toMimeData();
}

QPixmap ClipboardController::renderDragPreview(const ItemData *item) const
{
    if (!item) {
        return {};
    }

    const qreal dpr = m_window ? qMax<qreal>(1.0, m_window->devicePixelRatio()) : 1.0;
    const QSize logicalSize(240, item->type() == Image ? 92 : 68);
    QPixmap pix(logicalSize * dpr);
    pix.setDevicePixelRatio(dpr);
    pix.fill(Qt::transparent);

    const bool dark = (m_themeOverride == QLatin1String("dark"));
    const QColor bg = dark ? QColor(42, 44, 50, 238) : QColor(255, 255, 255, 242);
    const QColor border = QColor(44, 167, 248, 210);
    const QColor titleColor = dark ? QColor(255, 255, 255) : QColor(28, 30, 34);
    const QColor subColor = dark ? QColor(185, 190, 200) : QColor(102, 108, 118);

    QPainter p(&pix);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform | QPainter::TextAntialiasing);

    const QRectF cardRect(2.0, 2.0, logicalSize.width() - 4.0, logicalSize.height() - 4.0);
    QPainterPath path;
    path.addRoundedRect(cardRect, 8.0, 8.0);
    p.fillPath(path, bg);
    p.setPen(QPen(border, 1.5));
    p.drawPath(path);

    if (item->type() == Image && !item->previewImage().isNull()) {
        const QImage thumb = item->previewImage();
        const QRectF imgBox(10.0, 10.0, 96.0, logicalSize.height() - 20.0);
        const QSizeF scaled = QSizeF(thumb.size()).scaled(imgBox.size(), Qt::KeepAspectRatio);
        const QRectF drawRect(imgBox.left() + (imgBox.width() - scaled.width()) / 2.0,
                              imgBox.top() + (imgBox.height() - scaled.height()) / 2.0,
                              scaled.width(), scaled.height());
        QPainterPath clipPath;
        clipPath.addRoundedRect(drawRect, 5.0, 5.0);
        p.save();
        p.setClipPath(clipPath);
        p.drawImage(drawRect, thumb);
        p.restore();

        QFont titleFont;
        titleFont.setPixelSize(12);
        titleFont.setWeight(QFont::DemiBold);
        p.setFont(titleFont);
        p.setPen(titleColor);
        p.drawText(QRectF(116.0, 18.0, logicalSize.width() - 128.0, 22.0),
                   Qt::AlignLeft | Qt::AlignVCenter, item->title());

        QFont subFont;
        subFont.setPixelSize(11);
        p.setFont(subFont);
        p.setPen(subColor);
        p.drawText(QRectF(116.0, 42.0, logicalSize.width() - 128.0, 22.0),
                   Qt::AlignLeft | Qt::AlignVCenter, item->subTitle());
    } else {
        QFont titleFont;
        titleFont.setPixelSize(12);
        titleFont.setWeight(QFont::DemiBold);
        p.setFont(titleFont);
        p.setPen(QColor(44, 167, 248));
        p.drawText(QRectF(12.0, 10.0, logicalSize.width() - 24.0, 18.0),
                   Qt::AlignLeft | Qt::AlignVCenter, item->title());

        QFont bodyFont;
        bodyFont.setPixelSize(12);
        p.setFont(bodyFont);
        p.setPen(titleColor);
        QString snippet = (item->type() == File)
            ? item->subTitle()
            : item->text().simplified();
        const QFontMetrics fm(bodyFont);
        snippet = fm.elidedText(snippet, Qt::ElideRight, logicalSize.width() - 24);
        p.drawText(QRectF(12.0, 32.0, logicalSize.width() - 24.0, 24.0),
                   Qt::AlignLeft | Qt::AlignVCenter, snippet);
    }

    p.end();
    return pix;
}

bool ClipboardController::startExternalDragById(quint64 id)
{
    if (m_draggingExternal || !m_window) {
        return false;
    }

    ItemData *item = m_model ? m_model->itemById(id) : nullptr;
    QMimeData *mime = createDragMimeData(id);
    if (!item || !mime) {
        delete mime;
        return false;
    }

    m_draggingExternal = true;
    Q_EMIT draggingExternalChanged();

    auto *drag = new QDrag(m_window);
    drag->setMimeData(mime);
    const QPixmap preview = renderDragPreview(item);
    if (!preview.isNull()) {
        drag->setPixmap(preview);
        drag->setHotSpot(QPoint(20, 20));
    }

    const Qt::DropAction result = drag->exec(Qt::CopyAction);

    m_draggingExternal = false;
    Q_EMIT draggingExternalChanged();

    const bool accepted = (result != Qt::IgnoreAction);
    Q_EMIT externalDropCompleted(id, accepted);

    if (accepted && !m_alwaysShow && m_window && m_window->isVisible()) {
        m_window->hide();
    }
    return accepted;
}

bool ClipboardController::startExternalDragAt(int proxyRow)
{
    if (!m_filterModel || proxyRow < 0 || proxyRow >= m_filterModel->rowCount()) {
        return false;
    }
    const quint64 id = m_filterModel->data(m_filterModel->index(proxyRow, 0),
                                           ClipboardModel::ItemIdRole).toULongLong();
    return (id > 0) && startExternalDragById(id);
}

void ClipboardController::updateGeometry()
{
    if (!m_window) {
        return;
    }

    if (m_usingLayerShell) {
        // Compositor (e.g. flake-wm) sizes height dynamically to the usable area
        // between top panel and dock via wlr-layer-shell Top+Bottom anchors.
        configureWaylandLayerShell();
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
    if (!m_usingLayerShell) {
        bernese::window_effects::SetNoTitleBar(m_window, true);
    }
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
    if (!m_window || m_alwaysShow || m_draggingExternal) {
        return;
    }
    if (!m_window->isActive() && m_window->isVisible()) {
        // Delay slightly so transient clicks on menus/popups within the window don't dismiss it
        QTimer::singleShot(60, this, [this]() {
            if (m_window && !m_window->isActive() && m_window->isVisible()
                && !m_alwaysShow && !m_draggingExternal) {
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
    if (m_alwaysShow || m_draggingExternal || !m_window || !m_window->isVisible()) {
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
    auto bus = QDBusConnection::sessionBus();

    // 1. Query dock geometry from frontend (com.deepin.dde.Dock or org.deepin.dde.Dock1)
    for (const auto &pair : {
             std::pair{LegacyDockService, LegacyDockPath},
             std::pair{DockService, DockPath},
         }) {
        QDBusInterface dockInter(pair.first, pair.second, pair.first, bus);
        if (dockInter.isValid()) {
            const QRect geom = parseDBusRectVariant(dockInter.property("geometry"));
            if (geom.isValid() && !geom.isEmpty()) {
                state.geometry = geom;
                break;
            }
        }
    }

    // 2. Query dock position, display mode, and FrontendWindowRect fallback from daemon
    //    (GXDE native top.gxde.daemon.dock -> DDE15/20 com.deepin.dde.daemon.Dock -> DDE23 org.deepin.dde.daemon.Dock1)
    for (const auto &pair : {
             std::pair{GxdeDaemonDockService, GxdeDaemonDockPath},
             std::pair{LegacyDaemonDockService, LegacyDaemonDockPath},
             std::pair{DaemonDockService, DaemonDockPath},
         }) {
        QDBusInterface daemonDock(pair.first, pair.second, pair.first, bus);
        if (!daemonDock.isValid()) {
            continue;
        }
        const QVariant pos = daemonDock.property("Position");
        if (pos.isValid()) {
            state.position = pos.toInt();
        }
        const QVariant mode = daemonDock.property("DisplayMode");
        if (mode.isValid()) {
            state.displayMode = mode.toInt();
        }
        if (state.geometry.isEmpty()) {
            const QRect rect = parseDBusRectVariant(daemonDock.property("FrontendWindowRect"));
            if (rect.isValid() && !rect.isEmpty()) {
                state.geometry = rect;
            }
        }
        break;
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

QRect ClipboardController::computeDrawerRect(const QRect &screenGeom,
                                             const QRect &availableGeom,
                                             const DockState &dock,
                                             qreal dpr)
{
    const qreal scale = qMax<qreal>(1.0, dpr);
    QRect dockRect = dock.geometry;
    if (dockRect.isValid() && !dockRect.isEmpty()) {
        dockRect = QRect(qRound(dockRect.x() / scale),
                         qRound(dockRect.y() / scale),
                         qRound(dockRect.width() / scale),
                         qRound(dockRect.height() / scale));
    }

    // Prefer availableGeometry() so top panels (e.g. gxde-top-panel) and dock struts are respected.
    QRect rect = (availableGeom.isValid() && !availableGeom.isEmpty()) ? availableGeom : screenGeom;
    const bool availableAlreadyTrimmed = (rect != screenGeom);

    rect.setWidth(WindowWidth);

    // If the platform did not trim availableGeometry (e.g. non-layer-shell Wayland or WM without struts),
    // subtract the D-Bus dock geometry explicitly.
    if (!availableAlreadyTrimmed && dockRect.isValid() && !dockRect.isEmpty()) {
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

    // Extra breathing room for Fashion Mode dock when visible and not already padded
    if (!availableAlreadyTrimmed && dock.displayMode == 0 && dockRect.width() * dockRect.height() > 0) {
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

    rect.setHeight(qMax(240, rect.height()));
    return rect;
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

    return computeDrawerRect(screen->geometry(),
                             screen->availableGeometry(),
                             dock,
                             screen->devicePixelRatio());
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

    for (const auto &pair : {
             std::pair{GxdeDaemonDockService, GxdeDaemonDockPath},
             std::pair{LegacyDockService, LegacyDockPath},
             std::pair{LegacyDaemonDockService, LegacyDaemonDockPath},
             std::pair{DockService, DockPath},
             std::pair{DaemonDockService, DaemonDockPath},
         }) {
        bus.connect(pair.first, pair.second,
                    QStringLiteral("org.freedesktop.DBus.Properties"),
                    QStringLiteral("PropertiesChanged"),
                    this, SLOT(onDockPropertiesChanged(QDBusMessage)));
    }

    bus.connect(DisplayService, DisplayPath, DisplayService,
                QStringLiteral("PrimaryRectChanged"),
                this, SLOT(updateGeometry()));

    bus.connect(AppearanceService, AppearancePath,
                QStringLiteral("org.freedesktop.DBus.Properties"),
                QStringLiteral("PropertiesChanged"),
                this, SLOT(onAppearancePropertiesChanged(QDBusMessage)));

    if (QGuiApplication::instance()) {
        auto watchScreen = [this](QScreen *s) {
            if (!s) {
                return;
            }
            connect(s, &QScreen::geometryChanged, this, &ClipboardController::updateGeometry, Qt::UniqueConnection);
            connect(s, &QScreen::availableGeometryChanged, this, &ClipboardController::updateGeometry, Qt::UniqueConnection);
        };
        for (QScreen *s : QGuiApplication::screens()) {
            watchScreen(s);
        }
        connect(qGuiApp, &QGuiApplication::screenAdded, this, [this, watchScreen](QScreen *s) {
            watchScreen(s);
            updateGeometry();
        });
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
