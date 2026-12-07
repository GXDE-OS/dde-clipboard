// SPDX-FileCopyrightText: 2026 GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "waylandcopyclient.h"

#include <QBuffer>
#include <QImage>
#include <QMimeData>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wayland-server-protocol.h>

extern "C" {
extern const struct wl_interface zwlr_data_control_manager_v1_interface;
extern const struct wl_interface zwlr_data_control_device_v1_interface;
extern const struct wl_interface zwlr_data_control_source_v1_interface;
extern const struct wl_interface zwlr_data_control_offer_v1_interface;
}

namespace {

// Wire opcodes for wlr-data-control-unstable-v1
enum {
    // manager requests: 0=create_data_source, 1=get_data_device, 2=destroy
    // source requests: 0=offer, 1=destroy
    // source events:
    SRC_EVT_SEND = 0,
    SRC_EVT_CANCELLED = 1,
    SRC_ERR_INVALID_OFFER = 1,
    // device requests: 0=set_selection, 1=destroy, 2=set_primary_selection
    // device events:
    DEV_EVT_DATA_OFFER = 0,
    DEV_EVT_SELECTION = 1,
    DEV_EVT_FINISHED = 2,
    DEV_EVT_PRIMARY_SELECTION = 3,
    // offer requests: 0=receive, 1=destroy
    // offer events:
    OFFER_EVT_OFFER = 0,
};

struct MockSource {
    wl_resource *resource = nullptr;
    QStringList offeredMimes;
    bool finalized = false;
};

struct MockOffer {
    wl_resource *resource = nullptr;
    QMap<QString, QByteArray> payloads;
    bool chunked = false;
};

struct MockCompositor {
    wl_display *display = nullptr;
    wl_global *seatGlobal = nullptr;
    wl_global *mgrGlobal = nullptr;
    std::thread thread;
    std::atomic<bool> stop{false};

    std::mutex mu;
    wl_resource *deviceRes = nullptr;
    MockSource *currentSource = nullptr;
    QStringList lastAcceptedMimes;
    bool invalidOfferErrorTriggered = false;
    int selectionSetCount = 0;

    QString socketName;

    bool start()
    {
        display = wl_display_create();
        if (!display) {
            return false;
        }
        const char *sock = wl_display_add_socket_auto(display);
        if (!sock) {
            wl_display_destroy(display);
            display = nullptr;
            return false;
        }
        socketName = QString::fromUtf8(sock);

        seatGlobal = wl_global_create(display, &wl_seat_interface, 5, this, bindSeat);
        mgrGlobal = wl_global_create(display, &zwlr_data_control_manager_v1_interface, 2, this, bindManager);

        thread = std::thread([this]() {
            wl_event_loop *loop = wl_display_get_event_loop(display);
            while (!stop.load()) {
                wl_display_flush_clients(display);
                wl_event_loop_dispatch(loop, 10);
            }
            wl_display_flush_clients(display);
        });
        return true;
    }

    void shutdown()
    {
        stop.store(true);
        if (thread.joinable()) {
            thread.join();
        }
        if (seatGlobal) wl_global_destroy(seatGlobal);
        if (mgrGlobal) wl_global_destroy(mgrGlobal);
        if (display) wl_display_destroy(display);
        seatGlobal = nullptr;
        mgrGlobal = nullptr;
        display = nullptr;
    }

    QByteArray requestFromCurrentSource(const QString &mimeType)
    {
        int pipeFds[2] = {-1, -1};
        if (pipe2(pipeFds, O_CLOEXEC) != 0) {
            return {};
        }

        {
            std::lock_guard<std::mutex> lk(mu);
            if (!currentSource || !currentSource->resource) {
                ::close(pipeFds[0]);
                ::close(pipeFds[1]);
                return {};
            }
            const QByteArray mimeUtf8 = mimeType.toUtf8();
            wl_resource_post_event(currentSource->resource, SRC_EVT_SEND, mimeUtf8.constData(), pipeFds[1]);
            wl_display_flush_clients(display);
        }
        ::close(pipeFds[1]);

        QByteArray out;
        char buf[4096];
        struct pollfd pfd{};
        pfd.fd = pipeFds[0];
        pfd.events = POLLIN;

        const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + 3000;
        while (QDateTime::currentMSecsSinceEpoch() < deadline) {
            const int r = poll(&pfd, 1, 20);
            if (r > 0 && (pfd.revents & (POLLIN | POLLHUP))) {
                const ssize_t n = ::read(pipeFds[0], buf, sizeof(buf));
                if (n > 0) {
                    out.append(buf, static_cast<qsizetype>(n));
                } else if (n == 0) {
                    break;
                }
            }
            QCoreApplication::processEvents();
        }
        ::close(pipeFds[0]);
        return out;
    }

    void cancelCurrentSource()
    {
        std::lock_guard<std::mutex> lk(mu);
        if (currentSource && currentSource->resource) {
            wl_resource_post_event(currentSource->resource, SRC_EVT_CANCELLED);
            wl_display_flush_clients(display);
            currentSource = nullptr;
        }
    }

    void publishInterleavedOffers(const QMap<QString, QByteArray> &primaryPayloads,
                                  const QMap<QString, QByteArray> &clipboardPayloads,
                                  bool chunked)
    {
        std::lock_guard<std::mutex> lk(mu);
        if (!deviceRes) {
            return;
        }
        wl_client *client = wl_resource_get_client(deviceRes);
        const uint32_t ver = wl_resource_get_version(deviceRes);

        auto createOffer = [&](const QMap<QString, QByteArray> &payloads) -> wl_resource * {
            auto *mo = new MockOffer();
            mo->payloads = payloads;
            mo->chunked = chunked;
            wl_resource *res = wl_resource_create(client, &zwlr_data_control_offer_v1_interface, ver, 0);
            mo->resource = res;
            static const struct {
                void (*receive)(wl_client *, wl_resource *, const char *, int32_t);
                void (*destroy)(wl_client *, wl_resource *);
            } offerImpl = { offerReceive, offerDestroy };
            wl_resource_set_implementation(res, &offerImpl, mo, [](wl_resource *r) {
                delete static_cast<MockOffer *>(wl_resource_get_user_data(r));
            });
            wl_resource_post_event(deviceRes, DEV_EVT_DATA_OFFER, res);
            for (auto it = payloads.cbegin(); it != payloads.cend(); ++it) {
                const QByteArray m = it.key().toUtf8();
                wl_resource_post_event(res, OFFER_EVT_OFFER, m.constData());
            }
            return res;
        };

        // Interleave primary_selection offer creation with clipboard offer creation (like wlroots/flake-wm!)
        wl_resource *clipOffer = createOffer(clipboardPayloads);
        wl_resource *primOffer = createOffer(primaryPayloads);
        wl_resource_post_event(deviceRes, DEV_EVT_PRIMARY_SELECTION, primOffer);
        wl_resource_post_event(deviceRes, DEV_EVT_SELECTION, clipOffer);
        wl_display_flush_clients(display);
    }

    static void bindSeat(wl_client *client, void *data, uint32_t version, uint32_t id)
    {
        wl_resource *res = wl_resource_create(client, &wl_seat_interface, qMin(version, 5u), id);
        static const struct wl_seat_interface seatImpl = {
            nullptr, nullptr, nullptr,
            [](wl_client *, wl_resource *r) { wl_resource_destroy(r); }
        };
        wl_resource_set_implementation(res, &seatImpl, data, nullptr);
    }

    static void bindManager(wl_client *client, void *data, uint32_t version, uint32_t id)
    {
        wl_resource *res = wl_resource_create(client, &zwlr_data_control_manager_v1_interface, qMin(version, 2u), id);
        static const struct {
            void (*create_data_source)(wl_client *, wl_resource *, uint32_t);
            void (*get_data_device)(wl_client *, wl_resource *, uint32_t, wl_resource *);
            void (*destroy)(wl_client *, wl_resource *);
        } mgrImpl = { mgrCreateSource, mgrGetDevice, [](wl_client *, wl_resource *r) { wl_resource_destroy(r); } };
        wl_resource_set_implementation(res, &mgrImpl, data, nullptr);
    }

    static void mgrCreateSource(wl_client *client, wl_resource *res, uint32_t id)
    {
        auto *comp = static_cast<MockCompositor *>(wl_resource_get_user_data(res));
        auto *src = new MockSource();
        wl_resource *srcRes = wl_resource_create(client, &zwlr_data_control_source_v1_interface, wl_resource_get_version(res), id);
        src->resource = srcRes;

        struct SrcCtx { MockCompositor *comp; MockSource *src; };
        auto *ctx = new SrcCtx{comp, src};
        static const struct {
            void (*offer)(wl_client *, wl_resource *, const char *);
            void (*destroy)(wl_client *, wl_resource *);
        } srcImpl = {
            [](wl_client *, wl_resource *r, const char *mime) {
                auto *c = static_cast<SrcCtx *>(wl_resource_get_user_data(r));
                std::lock_guard<std::mutex> lk(c->comp->mu);
                // Enforce wlroots strict rule: NO offer() after set_selection()!
                if (c->src->finalized) {
                    c->comp->invalidOfferErrorTriggered = true;
                    wl_resource_post_error(r, SRC_ERR_INVALID_OFFER, "cannot mutate offer after set_selection");
                    return;
                }
                if (mime) {
                    c->src->offeredMimes.append(QString::fromUtf8(mime));
                }
            },
            [](wl_client *, wl_resource *r) { wl_resource_destroy(r); }
        };
        wl_resource_set_implementation(srcRes, &srcImpl, ctx, [](wl_resource *r) {
            auto *c = static_cast<SrcCtx *>(wl_resource_get_user_data(r));
            {
                std::lock_guard<std::mutex> lk(c->comp->mu);
                if (c->comp->currentSource == c->src) {
                    c->comp->currentSource = nullptr;
                }
            }
            delete c->src;
            delete c;
        });
    }

    static void mgrGetDevice(wl_client *client, wl_resource *res, uint32_t id, wl_resource *seat)
    {
        Q_UNUSED(seat)
        auto *comp = static_cast<MockCompositor *>(wl_resource_get_user_data(res));
        wl_resource *devRes = wl_resource_create(client, &zwlr_data_control_device_v1_interface, wl_resource_get_version(res), id);
        {
            std::lock_guard<std::mutex> lk(comp->mu);
            comp->deviceRes = devRes;
        }
        static const struct {
            void (*set_selection)(wl_client *, wl_resource *, wl_resource *);
            void (*destroy)(wl_client *, wl_resource *);
            void (*set_primary_selection)(wl_client *, wl_resource *, wl_resource *);
        } devImpl = {
            [](wl_client *, wl_resource *r, wl_resource *srcRes) {
                auto *c = static_cast<MockCompositor *>(wl_resource_get_user_data(r));
                std::lock_guard<std::mutex> lk(c->mu);
                if (!srcRes) {
                    c->currentSource = nullptr;
                    return;
                }
                struct SrcCtx { MockCompositor *comp; MockSource *src; };
                auto *sctx = static_cast<SrcCtx *>(wl_resource_get_user_data(srcRes));
                // Finalize immediately, matching wlroots wlr_data_control_v1.c
                sctx->src->finalized = true;
                c->currentSource = sctx->src;
                c->lastAcceptedMimes = sctx->src->offeredMimes;
                c->selectionSetCount++;
            },
            [](wl_client *, wl_resource *r) { wl_resource_destroy(r); },
            [](wl_client *, wl_resource *, wl_resource *) {}
        };
        wl_resource_set_implementation(devRes, &devImpl, comp, [](wl_resource *r) {
            auto *c = static_cast<MockCompositor *>(wl_resource_get_user_data(r));
            std::lock_guard<std::mutex> lk(c->mu);
            if (c->deviceRes == r) {
                c->deviceRes = nullptr;
            }
        });
    }

    static void offerReceive(wl_client *, wl_resource *res, const char *mime, int32_t fd)
    {
        auto *mo = static_cast<MockOffer *>(wl_resource_get_user_data(res));
        const QByteArray payload = mo->payloads.value(QString::fromUtf8(mime));
        const bool chunked = mo->chunked;
        // Write asynchronously so chunked delivery exercises multi-read non-blocking loop
        std::thread([fd, payload, chunked]() {
            if (chunked && payload.size() > 16) {
                qsizetype pos = 0;
                while (pos < payload.size()) {
                    const qsizetype step = qMin<qsizetype>(17, payload.size() - pos);
                    const ssize_t w = ::write(fd, payload.constData() + pos, static_cast<size_t>(step));
                    if (w <= 0) {
                        break;
                    }
                    pos += w;
                    usleep(2000);
                }
            } else {
                const ssize_t w = ::write(fd, payload.constData(), static_cast<size_t>(payload.size()));
                Q_UNUSED(w)
            }
            ::close(fd);
        }).detach();
    }

    static void offerDestroy(wl_client *, wl_resource *res)
    {
        wl_resource_destroy(res);
    }
};

} // namespace

class TestWaylandClipboard : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanupTestCase();
    void testPublishTextHtmlImageFilesToWlroots();
    void testReceiveInterleavedPrimaryAndClipboardOffers();
    void testSourceCancelledNoCrash();

private:
    QTemporaryDir m_runtimeDir;
    MockCompositor m_compositor;
};

void TestWaylandClipboard::initTestCase()
{
    QVERIFY(m_runtimeDir.isValid());
    qputenv("XDG_RUNTIME_DIR", m_runtimeDir.path().toUtf8());
    QVERIFY(m_compositor.start());
}

void TestWaylandClipboard::cleanupTestCase()
{
    m_compositor.shutdown();
}

void TestWaylandClipboard::testPublishTextHtmlImageFilesToWlroots()
{
    WaylandCopyClient client;
    QVERIFY(client.init(m_compositor.socketName));
    QVERIFY(client.isConnected());

    // 1. Publish Text + HTML
    {
        auto *mime = new QMimeData();
        mime->setText(QStringLiteral("GXDE flake-wm Wayland 文本粘贴测试"));
        mime->setHtml(QStringLiteral("<b>GXDE</b> flake-wm"));
        client.setMimeData(mime);
        QTRY_COMPARE_WITH_TIMEOUT(m_compositor.selectionSetCount, 1, 1500);
        QCOMPARE(m_compositor.invalidOfferErrorTriggered, false);
        QVERIFY(m_compositor.lastAcceptedMimes.contains(QStringLiteral("text/plain;charset=utf-8")));
        QVERIFY(m_compositor.lastAcceptedMimes.contains(QStringLiteral("text/plain")));
        QVERIFY(m_compositor.lastAcceptedMimes.contains(QStringLiteral("text/html")));

        const QByteArray gotText = m_compositor.requestFromCurrentSource(QStringLiteral("text/plain;charset=utf-8"));
        QCOMPARE(QString::fromUtf8(gotText), QStringLiteral("GXDE flake-wm Wayland 文本粘贴测试"));
        const QByteArray gotHtml = m_compositor.requestFromCurrentSource(QStringLiteral("text/html"));
        QCOMPARE(QString::fromUtf8(gotHtml), QStringLiteral("<b>GXDE</b> flake-wm"));
    }

    // 2. Publish Image
    {
        QImage img(320, 200, QImage::Format_ARGB32);
        img.fill(QColor(44, 167, 248));
        auto *mime = new QMimeData();
        mime->setImageData(img);
        client.setMimeData(mime);
        QTRY_COMPARE_WITH_TIMEOUT(m_compositor.selectionSetCount, 2, 1500);
        QCOMPARE(m_compositor.invalidOfferErrorTriggered, false);
        QVERIFY(m_compositor.lastAcceptedMimes.contains(QStringLiteral("image/png")));

        const QByteArray pngBytes = m_compositor.requestFromCurrentSource(QStringLiteral("image/png"));
        QVERIFY(!pngBytes.isEmpty());
        const QImage decoded = QImage::fromData(pngBytes, "PNG");
        QVERIFY(!decoded.isNull());
        QCOMPARE(decoded.size(), QSize(320, 200));

        // Also verify QPixmap-backed imageData (as produced by ClipboardLoader::setImageData)
        auto *pixMime = new QMimeData();
        pixMime->setImageData(QPixmap::fromImage(img));
        client.setMimeData(pixMime);
        QTRY_COMPARE_WITH_TIMEOUT(m_compositor.selectionSetCount, 3, 1500);
        const QByteArray pngFromPix = m_compositor.requestFromCurrentSource(QStringLiteral("image/png"));
        QCOMPARE(QImage::fromData(pngFromPix, "PNG").size(), QSize(320, 200));
    }

    // 3. Publish Files
    {
        auto *mime = new QMimeData();
        mime->setUrls({
            QUrl::fromLocalFile(QStringLiteral("/tmp/gxde-a.txt")),
            QUrl::fromLocalFile(QStringLiteral("/tmp/gxde-b.png"))
        });
        client.setMimeData(mime);
        QTRY_COMPARE_WITH_TIMEOUT(m_compositor.selectionSetCount, 4, 1500);
        QCOMPARE(m_compositor.invalidOfferErrorTriggered, false);
        QVERIFY(m_compositor.lastAcceptedMimes.contains(QStringLiteral("text/uri-list")));
        QVERIFY(m_compositor.lastAcceptedMimes.contains(QStringLiteral("x-special/gnome-copied-files")));

        const QByteArray uriList = m_compositor.requestFromCurrentSource(QStringLiteral("text/uri-list"));
        QVERIFY(uriList.contains("file:///tmp/gxde-a.txt"));
        QVERIFY(uriList.contains("file:///tmp/gxde-b.png"));
    }
}

void TestWaylandClipboard::testReceiveInterleavedPrimaryAndClipboardOffers()
{
    WaylandCopyClient client;
    QVERIFY(client.init(m_compositor.socketName));

    QSignalSpy changedSpy(&client, &WaylandCopyClient::dataChanged);

    // Send a chunked text/plain;charset=utf-8-only clipboard offer interleaved with a primary_selection offer
    const QString expectedText = QStringLiteral("Chunked Wayland text across multiple small pipe reads — 中文与Emoji测试🚀");
    QMap<QString, QByteArray> primaryPayloads = {
        {QStringLiteral("text/plain;charset=utf-8"), QByteArray("PRIMARY_SHOULD_BE_IGNORED")}
    };
    QMap<QString, QByteArray> clipboardPayloads = {
        {QStringLiteral("text/plain;charset=utf-8"), expectedText.toUtf8()}
    };

    m_compositor.publishInterleavedOffers(primaryPayloads, clipboardPayloads, true);

    QTRY_COMPARE_WITH_TIMEOUT(changedSpy.count(), 1, 2000);
    QVERIFY(client.mimeData() != nullptr);
    QVERIFY(client.mimeData()->hasText());
    QCOMPARE(client.mimeData()->text(), expectedText);
}

void TestWaylandClipboard::testSourceCancelledNoCrash()
{
    WaylandCopyClient client;
    QVERIFY(client.init(m_compositor.socketName));

    auto *mime = new QMimeData();
    mime->setText(QStringLiteral("Before cancel"));
    client.setMimeData(mime);
    const int beforeCount = m_compositor.selectionSetCount;
    QTRY_VERIFY_WITH_TIMEOUT(m_compositor.selectionSetCount >= beforeCount, 1500);
    QTest::qWait(50);

    // Trigger compositor-side cancelled event (previously crashed on null callback!)
    m_compositor.cancelCurrentSource();
    QTest::qWait(80);

    // Publishing again after cancellation succeeds cleanly
    auto *mime2 = new QMimeData();
    mime2->setText(QStringLiteral("After cancel"));
    client.setMimeData(mime2);
    QTRY_VERIFY_WITH_TIMEOUT(m_compositor.currentSource != nullptr, 1500);
    QCOMPARE(m_compositor.invalidOfferErrorTriggered, false);
    const QByteArray got = m_compositor.requestFromCurrentSource(QStringLiteral("text/plain;charset=utf-8"));
    QCOMPARE(QString::fromUtf8(got), QStringLiteral("After cancel"));
}

QTEST_MAIN(TestWaylandClipboard)
#include "tst_wayland_clipboard.moc"
