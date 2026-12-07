// SPDX-FileCopyrightText: 2026 GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "clipboard_adaptor.h"
#include "clipboardcontroller.h"
#include "clipboardfiltermodel.h"
#include "clipboardimageprovider.h"
#include "clipboardmodel.h"
#include "constants.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QFile>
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
    void testLoaderBufferRoundtrip();
    void testControllerAndDbusInterface();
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

    // Verify DBus adaptor registration when session bus is reachable
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        ClipboardAdaptor adaptor(&controller);
        Q_UNUSED(adaptor)
        const QString testPath = QStringLiteral("/org/deepin/dde/Clipboard1Test");
        QVERIFY(bus.registerObject(testPath, &controller));

        QDBusInterface iface(bus.baseService(), testPath, QStringLiteral("org.deepin.dde.Clipboard1"), bus);
        QVERIFY(iface.isValid());
        QDBusReply<bool> shownReply = iface.call(QStringLiteral("IsShown"));
        QVERIFY(shownReply.isValid());
        QCOMPARE(shownReply.value(), true);

        bus.unregisterObject(testPath);
    }
}

void TestClipboard::testGxtk7QmlLoading()
{
    QQuickStyle::setStyle(QStringLiteral("QtQuick.Controls.Gxde"));
    QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));

    auto *provider = new ClipboardImageProvider();
    ClipboardController controller(provider, false);
    controller.model()->addTextItem(QStringLiteral("Sample GXTK7 Clipboard Entry"));
    controller.setThemeOverride(QStringLiteral("dark"));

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
}

QTEST_MAIN(TestClipboard)
#include "tst_clipboard.moc"
