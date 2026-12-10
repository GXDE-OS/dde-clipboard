// SPDX-FileCopyrightText: 2026 GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "clipboard_adaptor.h"
#include "clipboardcontroller.h"
#include "clipboardfiltermodel.h"
#include "clipboardimageprovider.h"
#include "clipboardmodel.h"
#include "constants.h"
#include "gxde_clipboard_adaptor.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QMimeData>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

class TestClipboard : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testTextAndHtmlIngestion();
    void testImageAndProvider();
    void testFilesAndDeletedDetection();
    void testDeduplicationAndPinning();
    void testDeleteAndClearModes();
    void testFilterAndSearch();
    void testDragReorderAndPinBoundary();
    void testExternalDragMimeDataAndPreview();
    void testDoubleClickReplacesSystemClipboard();
    void testLoaderBufferRoundtrip();
    void testControllerAndDbusInterface();
    void testDrawerUsableAreaCalculation();
    void testGxtk7QmlLoading();
};

void TestClipboard::testTextAndHtmlIngestion()
{
    ClipboardModel model(nullptr, false);

    const quint64 id1 = model.addTextItem(QStringLiteral("Hello GXDE"));
    QVERIFY(id1 > 0);
    QCOMPARE(model.count(), 1);
    QCOMPARE(model.data(model.index(0), ClipboardModel::TypeRole).toInt(), static_cast<int>(Text));
    QCOMPARE(model.data(model.index(0), ClipboardModel::TextRole).toString(), QStringLiteral("Hello GXDE"));
    QCOMPARE(model.data(model.index(0), ClipboardModel::IsHtmlRole).toBool(), false);
    QCOMPARE(model.data(model.index(0), ClipboardModel::IsLongTextRole).toBool(), false);

    const QString longText = QStringLiteral("Line 1\nLine 2\nLine 3\nLine 4\nLine 5\nLine 6");
    const QString html = QStringLiteral("<b>Rich</b> <i>GXDE</i> snippet");
    const quint64 id2 = model.addTextItem(longText, html);
    QVERIFY(id2 > id1);
    QCOMPARE(model.count(), 2);
    QCOMPARE(model.data(model.index(0), ClipboardModel::IsHtmlRole).toBool(), true);
    QCOMPARE(model.data(model.index(0), ClipboardModel::IsLongTextRole).toBool(), true);

    std::unique_ptr<QMimeData> mime(model.itemAt(0)->toMimeData());
    QVERIFY(mime->hasText());
    QVERIFY(mime->hasHtml());
    QCOMPARE(mime->html(), html);
}

void TestClipboard::testImageAndProvider()
{
    ClipboardImageProvider provider;
    ClipboardModel model(&provider, false);

    QImage img(400, 240, QImage::Format_ARGB32);
    img.fill(QColor(44, 167, 248));

    const quint64 id = model.addImageItem(img);
    QVERIFY(id > 0);
    QCOMPARE(model.count(), 1);
    QCOMPARE(model.data(model.index(0), ClipboardModel::TypeRole).toInt(), static_cast<int>(Image));
    QCOMPARE(model.data(model.index(0), ClipboardModel::ImageWidthRole).toInt(), 400);
    QCOMPARE(model.data(model.index(0), ClipboardModel::ImageHeightRole).toInt(), 240);
    QVERIFY(model.data(model.index(0), ClipboardModel::SubTitleRole).toString().contains(QStringLiteral("400")));

    QSize outSize;
    const QImage served = provider.requestImage(QString::number(id), &outSize, QSize(180, 100));
    QVERIFY(!served.isNull());
    QVERIFY(outSize.isValid());
    QVERIFY(served.width() <= 180 && served.height() <= 100);
}

void TestClipboard::testFilesAndDeletedDetection()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    const QString fileA = tmpDir.filePath(QStringLiteral("report.txt"));
    const QString fileB = tmpDir.filePath(QStringLiteral("notes.md"));
    {
        QFile f1(fileA);
        QVERIFY(f1.open(QIODevice::WriteOnly));
        f1.write("test report");
        QFile f2(fileB);
        QVERIFY(f2.open(QIODevice::WriteOnly));
        f2.write("# notes");
    }

    ClipboardImageProvider provider;
    ClipboardModel model(&provider, false);

    const quint64 idMulti = model.addFileItem({QUrl::fromLocalFile(fileA), QUrl::fromLocalFile(fileB)});
    QVERIFY(idMulti > 0);
    QCOMPARE(model.data(model.index(0), ClipboardModel::FileCountRole).toInt(), 2);
    QCOMPARE(model.data(model.index(0), ClipboardModel::FileNamesRole).toStringList(),
             QStringList({QStringLiteral("report.txt"), QStringLiteral("notes.md")}));

    QSize iconSize;
    const QImage fileIcon = provider.requestImage(QStringLiteral("%1/file/0").arg(idMulti), &iconSize, QSize(48, 48));
    QVERIFY(!fileIcon.isNull());

    const quint64 idSingle = model.addFileItem({QUrl::fromLocalFile(fileA)});
    QVERIFY(idSingle > 0);
    QVERIFY(QFile::remove(fileA));

    // Activating a deleted file entry marks it disabled and refuses copy
    const int row = model.indexOfId(idSingle);
    QVERIFY(row >= 0);
    QCOMPARE(model.activateAt(row), false);
    QCOMPARE(model.data(model.index(row), ClipboardModel::EnabledRole).toBool(), false);
    QVERIFY(model.data(model.index(row), ClipboardModel::SubTitleRole).toString().contains(QStringLiteral("deleted"), Qt::CaseInsensitive));
}

void TestClipboard::testDeduplicationAndPinning()
{
    ClipboardModel model(nullptr, false);

    const quint64 idA = model.addTextItem(QStringLiteral("Alpha"));
    const quint64 idB = model.addTextItem(QStringLiteral("Beta"));
    const quint64 idC = model.addTextItem(QStringLiteral("Gamma"));
    QCOMPARE(model.count(), 3);
    QCOMPARE(model.itemAt(0)->id(), idC);
    QCOMPARE(model.itemAt(2)->id(), idA);

    // Re-adding Alpha deduplicates and moves it to top
    model.addTextItem(QStringLiteral("Alpha"));
    QCOMPARE(model.count(), 3);
    QCOMPARE(model.itemAt(0)->id(), idA);

    // Pin Beta -> moves to row 0, pinnedCount becomes 1
    QVERIFY(model.setPinnedById(idB, true));
    QCOMPARE(model.pinnedCount(), 1);
    QCOMPARE(model.itemAt(0)->id(), idB);
    QCOMPARE(model.itemAt(0)->isPinned(), true);

    // Adding a new unpinned item inserts below pinned partition (row 1)
    const quint64 idD = model.addTextItem(QStringLiteral("Delta"));
    QCOMPARE(model.count(), 4);
    QCOMPARE(model.itemAt(0)->id(), idB);
    QCOMPARE(model.itemAt(1)->id(), idD);

    // Re-copying pinned Beta keeps it pinned at row 0 without duplicating
    model.addTextItem(QStringLiteral("Beta"));
    QCOMPARE(model.count(), 4);
    QCOMPARE(model.itemAt(0)->id(), idB);
    QCOMPARE(model.itemAt(0)->isPinned(), true);

    // Unpin Beta -> pinnedCount becomes 0
    QVERIFY(model.setPinnedById(idB, false));
    QCOMPARE(model.pinnedCount(), 0);
}

void TestClipboard::testDeleteAndClearModes()
{
    ClipboardModel model(nullptr, false);
    const quint64 id1 = model.addTextItem(QStringLiteral("One"));
    const quint64 id2 = model.addTextItem(QStringLiteral("Two"));
    const quint64 id3 = model.addTextItem(QStringLiteral("Three"));

    QVERIFY(model.setPinnedById(id1, true));
    QCOMPARE(model.count(), 3);
    QCOMPARE(model.pinnedCount(), 1);
    QCOMPARE(model.unpinnedCount(), 2);

    // Remove single item
    QVERIFY(model.removeById(id2));
    QCOMPARE(model.count(), 2);

    // clearAction clears unpinned first, preserving pinned
    model.clearAction();
    QCOMPARE(model.count(), 1);
    QCOMPARE(model.itemAt(0)->id(), id1);

    // Second clearAction clears remaining pinned items
    model.clearAction();
    QCOMPARE(model.count(), 0);
    Q_UNUSED(id3)
}

void TestClipboard::testFilterAndSearch()
{
    ClipboardModel model(nullptr, false);
    ClipboardFilterModel filter;
    filter.setClipboardModel(&model);

    model.addTextItem(QStringLiteral("QtQuick.Controls.Gxde rewrite"));
    model.addTextItem(QStringLiteral("Another clipboard note"));
    QImage img(64, 64, QImage::Format_ARGB32);
    img.fill(Qt::red);
    model.addImageItem(img);

    QCOMPARE(filter.count(), 3);

    filter.setTypeFilter(static_cast<int>(Image));
    QCOMPARE(filter.count(), 1);

    filter.setTypeFilter(0);
    filter.setSearchText(QStringLiteral("gxtk7"));
    QCOMPARE(filter.count(), 0);

    filter.setSearchText(QStringLiteral("gxde"));
    QCOMPARE(filter.count(), 1);

    QVERIFY(filter.togglePinRow(0));
    QCOMPARE(model.pinnedCount(), 1);

    QVERIFY(filter.removeRow(0));
    QCOMPARE(model.count(), 2);
}

void TestClipboard::testDragReorderAndPinBoundary()
{
    ClipboardModel model(nullptr, false);
    ClipboardFilterModel filter;
    filter.setClipboardModel(&model);

    const quint64 id1 = model.addTextItem(QStringLiteral("First"));
    const quint64 id2 = model.addTextItem(QStringLiteral("Second"));
    const quint64 id3 = model.addTextItem(QStringLiteral("Third"));
    // Order: [id3, id2, id1]
    QCOMPARE(model.itemAt(0)->id(), id3);
    QCOMPARE(model.itemAt(1)->id(), id2);
    QCOMPARE(model.itemAt(2)->id(), id1);

    // In-list drag reorder inside unpinned section: move row 2 -> row 0
    QVERIFY(filter.moveRow(2, 0));
    QCOMPARE(model.itemAt(0)->id(), id1);
    QCOMPARE(model.itemAt(1)->id(), id3);
    QCOMPARE(model.itemAt(2)->id(), id2);
    QCOMPARE(model.pinnedCount(), 0);

    // Pin id1 (row 0) -> [id1(P), id3(U), id2(U)], pinnedCount = 1
    QVERIFY(model.setPinnedById(id1, true));
    QCOMPARE(model.pinnedCount(), 1);

    // Drag unpinned id2 (row 2) into unpinned row 1 -> stays unpinned
    QVERIFY(model.moveItem(2, 1));
    QCOMPARE(model.itemAt(0)->id(), id1);
    QCOMPARE(model.itemAt(1)->id(), id2);
    QCOMPARE(model.itemAt(2)->id(), id3);
    QCOMPARE(model.pinnedCount(), 1);
    QCOMPARE(model.itemAt(1)->isPinned(), false);

    // Drag unpinned id3 (row 2) into pinned slot row 0 -> auto-pins id3
    QVERIFY(model.moveItem(2, 0));
    QCOMPARE(model.itemAt(0)->id(), id3);
    QCOMPARE(model.itemAt(1)->id(), id1);
    QCOMPARE(model.itemAt(2)->id(), id2);
    QCOMPARE(model.pinnedCount(), 2);
    QCOMPARE(model.itemAt(0)->isPinned(), true);
    QCOMPARE(model.itemAt(1)->isPinned(), true);

    // Reorder within pinned section: move row 1 (id1) -> row 0
    QVERIFY(model.moveItem(1, 0));
    QCOMPARE(model.itemAt(0)->id(), id1);
    QCOMPARE(model.itemAt(1)->id(), id3);
    QCOMPARE(model.pinnedCount(), 2);

    // Drag pinned id1 (row 0) below pinned section to row 2 -> auto-unpins id1
    QVERIFY(model.moveItem(0, 2));
    QCOMPARE(model.itemAt(0)->id(), id3);
    QCOMPARE(model.itemAt(1)->id(), id2);
    QCOMPARE(model.itemAt(2)->id(), id1);
    QCOMPARE(model.pinnedCount(), 1);
    QCOMPARE(model.itemAt(0)->isPinned(), true);
    QCOMPARE(model.itemAt(2)->isPinned(), false);
}

void TestClipboard::testExternalDragMimeDataAndPreview()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    const QString filePath = tmpDir.filePath(QStringLiteral("drag_sample.txt"));
    {
        QFile f(filePath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("drag payload");
    }

    ClipboardController controller(nullptr, false);
    const quint64 textId = controller.model()->addTextItem(
        QStringLiteral("Drag me out"), QStringLiteral("<b>Drag me out</b>"));

    QImage img(200, 120, QImage::Format_ARGB32);
    img.fill(QColor(44, 167, 248));
    const quint64 imgId = controller.model()->addImageItem(img);

    const quint64 fileId = controller.model()->addFileItem({QUrl::fromLocalFile(filePath)});

    // Verify full MIME payload for text + HTML
    std::unique_ptr<QMimeData> textMime(controller.createDragMimeData(textId));
    QVERIFY(textMime != nullptr);
    QVERIFY(textMime->hasText());
    QCOMPARE(textMime->text(), QStringLiteral("Drag me out"));
    QVERIFY(textMime->hasHtml());
    QCOMPARE(textMime->html(), QStringLiteral("<b>Drag me out</b>"));

    // Verify full MIME payload for image
    std::unique_ptr<QMimeData> imgMime(controller.createDragMimeData(imgId));
    QVERIFY(imgMime != nullptr);
    QVERIFY(imgMime->hasImage());
    const QImage draggedImg = qvariant_cast<QImage>(imgMime->imageData());
    QCOMPARE(draggedImg.size(), QSize(200, 120));

    // Verify full MIME payload for file URL
    std::unique_ptr<QMimeData> fileMime(controller.createDragMimeData(fileId));
    QVERIFY(fileMime != nullptr);
    QVERIFY(fileMime->hasUrls());
    QCOMPARE(fileMime->urls().size(), 1);
    QCOMPARE(fileMime->urls().first().toLocalFile(), filePath);

    // Verify drag preview pixmaps render cleanly for all types
    QVERIFY(!controller.renderDragPreview(controller.model()->itemById(textId)).isNull());
    QVERIFY(!controller.renderDragPreview(controller.model()->itemById(imgId)).isNull());
    QVERIFY(!controller.renderDragPreview(controller.model()->itemById(fileId)).isNull());

    // Deleted file must be rejected for drag-out
    QVERIFY(QFile::remove(filePath));
    std::unique_ptr<QMimeData> deletedMime(controller.createDragMimeData(fileId));
    QVERIFY(deletedMime == nullptr);
    QCOMPARE(controller.model()->itemById(fileId)->dataEnabled(), false);
}

void TestClipboard::testDoubleClickReplacesSystemClipboard()
{
    ClipboardModel model(nullptr, false);
    QSignalSpy rebornSpy(&model, &ClipboardModel::dataReborn);

    const quint64 idOld = model.addTextItem(QStringLiteral("Older clipboard text"));
    const quint64 idRich = model.addTextItem(QStringLiteral("Rich text entry"), QStringLiteral("<i>Rich</i>"));
    QCOMPARE(model.count(), 2);
    QCOMPARE(model.itemAt(0)->id(), idRich);
    QCOMPARE(model.itemAt(1)->id(), idOld);

    // Simulate double-clicking the older item at row 1 -> writes to system clipboard & moves to top
    QVERIFY(model.activateAt(1));
    QCOMPARE(rebornSpy.count(), 1);
    QCOMPARE(model.count(), 2);
    QCOMPARE(model.itemAt(0)->id(), idOld);
    if (QGuiApplication::clipboard()) {
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("Older clipboard text"));
    }

    // Even activating row 0 again replaces system clipboard cleanly (e.g. after external overwrite)
    if (QGuiApplication::clipboard()) {
        QGuiApplication::clipboard()->setText(QStringLiteral("External overwrite"));
        QVERIFY(model.activateAt(0));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("Older clipboard text"));
    }

    // Activating rich HTML item restores both plain text and HTML to system clipboard
    const int richRow = model.indexOfId(idRich);
    QVERIFY(richRow >= 0);
    QVERIFY(model.activateAt(richRow));
    if (QGuiApplication::clipboard() && QGuiApplication::clipboard()->mimeData()) {
        QCOMPARE(QGuiApplication::clipboard()->mimeData()->text(), QStringLiteral("Rich text entry"));
        QCOMPARE(QGuiApplication::clipboard()->mimeData()->html(), QStringLiteral("<i>Rich</i>"));
    }
}

void TestClipboard::testLoaderBufferRoundtrip()
{
    ClipboardModel sourceModel(nullptr, false);
    sourceModel.addTextItem(QStringLiteral("Wire protocol text"), QStringLiteral("<p>Wire</p>"));
    QImage img(120, 80, QImage::Format_ARGB32);
    img.fill(Qt::blue);
    sourceModel.addImageItem(img);

    const QByteArray imgBuf = sourceModel.itemAt(0)->toLoaderBuffer();
    const QByteArray txtBuf = sourceModel.itemAt(1)->toLoaderBuffer();

    ClipboardModel receiverModel(nullptr, false);
    QVERIFY(receiverModel.ingestBuffer(txtBuf));
    QVERIFY(receiverModel.ingestBuffer(imgBuf));

    QCOMPARE(receiverModel.count(), 2);
    QCOMPARE(receiverModel.itemAt(0)->type(), Image);
    QCOMPARE(receiverModel.itemAt(0)->pixSize(), QSize(120, 80));
    QCOMPARE(receiverModel.itemAt(1)->type(), Text);
    QCOMPARE(receiverModel.itemAt(1)->text(), QStringLiteral("Wire protocol text"));
    QCOMPARE(receiverModel.itemAt(1)->isHtml(), true);
}

void TestClipboard::testControllerAndDbusInterface()
{
    ClipboardController controller(nullptr, false);
    QSignalSpy visSpy(&controller, &ClipboardController::clipboardVisibleChanged);

    QCOMPARE(controller.IsShown(), false);
    QCOMPARE(controller.clipboardVisible(), false);

    controller.Show();
    QCOMPARE(controller.IsShown(), true);
    QCOMPARE(visSpy.count(), 1);
    QCOMPARE(visSpy.last().first().toBool(), true);

    QTest::qWait(150);
    controller.Toggle();
    QCOMPARE(controller.IsShown(), false);
    QCOMPARE(visSpy.count(), 2);
    QCOMPARE(visSpy.last().first().toBool(), false);

    QTest::qWait(150);
    controller.Toggle();
    QCOMPARE(controller.IsShown(), true);

    // alwaysShow prevents Hide()
    controller.setAlwaysShow(true);
    QTest::qWait(150);
    controller.Hide();
    QCOMPARE(controller.IsShown(), true);

    // Verify both native GXDE and legacy DDE DBus adaptors when session bus is reachable
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        ClipboardAdaptor legacyAdaptor(&controller);
        GxdeClipboardAdaptor gxdeAdaptor(&controller);
        Q_UNUSED(legacyAdaptor)
        Q_UNUSED(gxdeAdaptor)

        const QString legacyTestPath = QStringLiteral("/org/deepin/dde/Clipboard1Test");
        const QString gxdeTestPath = QStringLiteral("/org/gxde/Clipboard1Test");
        QVERIFY(bus.registerObject(legacyTestPath, &controller));
        QVERIFY(bus.registerObject(gxdeTestPath, &controller));

        QDBusInterface legacyIface(bus.baseService(), legacyTestPath, QStringLiteral("org.deepin.dde.Clipboard1"), bus);
        QVERIFY(legacyIface.isValid());
        QDBusReply<bool> legacyReply = legacyIface.call(QStringLiteral("IsShown"));
        QVERIFY(legacyReply.isValid());
        QCOMPARE(legacyReply.value(), true);

        QDBusInterface gxdeIface(bus.baseService(), gxdeTestPath, QStringLiteral("org.gxde.Clipboard1"), bus);
        QVERIFY(gxdeIface.isValid());
        QDBusReply<bool> gxdeReply = gxdeIface.call(QStringLiteral("IsShown"));
        QVERIFY(gxdeReply.isValid());
        QCOMPARE(gxdeReply.value(), true);

        bus.unregisterObject(legacyTestPath);
        bus.unregisterObject(gxdeTestPath);
    }
}

void TestClipboard::testDrawerUsableAreaCalculation()
{
    const QRect fullScreen(0, 0, 1920, 1080);

    // Case 1: availableGeometry already excludes gxde-top-panel (30px) and gxde-dock (48px)
    const QRect trimmedAvailable(0, 30, 1920, 1080 - 30 - 48);
    ClipboardController::DockState bottomDock;
    bottomDock.geometry = QRect(0, 1032, 1920, 48);
    bottomDock.position = 2; // Bottom
    bottomDock.displayMode = 1;

    const QRect r1 = ClipboardController::computeDrawerRect(fullScreen, trimmedAvailable, bottomDock, 1.0);
    QCOMPARE(r1.x(), WindowMargin);
    QCOMPARE(r1.y(), 30 + WindowMargin);
    QCOMPARE(r1.width(), WindowWidth);
    QCOMPARE(r1.height(), (1080 - 30 - 48) - 2 * WindowMargin);

    // Case 2: platform did not trim availableGeometry (available == full), fallback subtracts D-Bus dock
    const QRect r2 = ClipboardController::computeDrawerRect(fullScreen, fullScreen, bottomDock, 1.0);
    QCOMPARE(r2.x(), WindowMargin);
    QCOMPARE(r2.y(), WindowMargin);
    QCOMPARE(r2.height(), (1080 - 48) - 2 * WindowMargin);

    // Case 3: left-mounted dock shifts drawer right without overlapping dock
    ClipboardController::DockState leftDock;
    leftDock.geometry = QRect(0, 0, 56, 1080);
    leftDock.position = 3; // Left
    leftDock.displayMode = 1;
    const QRect r3 = ClipboardController::computeDrawerRect(fullScreen, fullScreen, leftDock, 1.0);
    QCOMPARE(r3.x(), 56 + WindowMargin);
    QCOMPARE(r3.height(), 1080 - 2 * WindowMargin);
}

void TestClipboard::testGxtk7QmlLoading()
{
    QQuickStyle::setStyle(QStringLiteral("QtQuick.Controls.Gxde"));
    QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));

    auto *provider = new ClipboardImageProvider();
    ClipboardController controller(provider, false);
    controller.model()->addTextItem(QStringLiteral("Sample GXTK7 Clipboard Entry"));

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("clipboard"), provider);
    engine.rootContext()->setContextProperty(QStringLiteral("clipboardController"), &controller);
    engine.rootContext()->setContextProperty(QStringLiteral("clipboardModel"), controller.model());
    engine.rootContext()->setContextProperty(QStringLiteral("clipboardFilterModel"), controller.filterModel());

    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/GxdeClipboard/qml/Main.qml")));
    QVERIFY2(!engine.rootObjects().isEmpty(),
             "Main.qml failed to load — verify QML_IMPORT_PATH points to QtQuick.Controls.Gxde (GXTK7)");

    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);
    controller.attachWindow(win);
    QCOMPARE(controller.window(), win);

    const auto drawerIsDark = [win] {
        return win->property("drawerFill").value<QColor>().lightnessF() < 0.5;
    };
    auto *theme = engine.singletonInstance<QObject *>("QtQuick.Controls.Gxde", "GxdeTheme");
    QVERIFY(theme);
    QVERIFY(drawerIsDark());
    QVERIFY(!theme->property("followSystem").toBool());

    controller.setThemeOverride(QStringLiteral("light"));
    QVERIFY(!drawerIsDark());

    controller.setThemeOverride(QStringLiteral("auto"));
    QVERIFY(theme->property("followSystem").toBool());
    QCOMPARE(drawerIsDark(), theme->property("systemDark").toBool());
}

QTEST_MAIN(TestClipboard)
#include "tst_clipboard.moc"
