// SPDX-FileCopyrightText: 2011 - 2026 UnionTech Software Technology Co., Ltd. & GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef COPYCLIENT_H
#define COPYCLIENT_H

#include <QMimeData>
#include <QObject>
#include <QPointer>
#include <QSocketNotifier>
#include <QStringList>

struct wl_display;
struct wl_registry;
struct wl_seat;
struct zwlr_data_control_manager_v1;

namespace KWayland
{
namespace Client
{
class DataControlDeviceV1;
class DataControlDeviceManager;
class DataControlSourceV1;
class DataControlOfferV1;
} // namespace Client
} // namespace KWayland

class ReadPipeDataTask;

using namespace KWayland::Client;

class DMimeData : public QMimeData
{
    Q_OBJECT
public:
    DMimeData();
    ~DMimeData() override;
    QVariant retrieveData(const QString &mimeType,
                          QMetaType preferredType) const override;
};

class WaylandCopyClient : public QObject
{
    Q_OBJECT

public:
    explicit WaylandCopyClient(QObject *parent = nullptr);
    ~WaylandCopyClient() override;

    bool init(const QString &socketName = QString());
    bool isConnected() const { return m_display != nullptr && m_dataControlDevice != nullptr; }
    const QMimeData *mimeData() const;
    void setMimeData(QMimeData *mimeData);

    static QStringList selectMimeTypesToRead(const QStringList &offered);
    static QStringList buildOfferedMimeTypes(const QMimeData *mimeData);

Q_SIGNALS:
    void dataChanged();
    void dataOfferedNew();
    void selectionPublished();

private Q_SLOTS:
    void dispatchWaylandEvents();
    void flushWaylandEvents();
    void onSendDataRequest(const QString &mimeType, qint32 fd);
    void onSourceCancelled();
    void onDataOffered(DataControlOfferV1 *offer);
    void taskDataReady(qint64 offerToken, const QString &mimeType, const QByteArray &data);

private:
    void sendOffer();
    void connectDevice(DataControlDeviceV1 *device);
    void cleanupDisplay();
    void startReadTasks(const QStringList &mimeTypes, DataControlOfferV1 *offer);

    wl_display *m_display = nullptr;
    wl_registry *m_registry = nullptr;
    wl_seat *m_seat = nullptr;
    QSocketNotifier *m_socketNotifier = nullptr;
    DataControlDeviceManager *m_dataControlDeviceManager = nullptr;
    DataControlDeviceV1 *m_dataControlDevice = nullptr;
    DataControlSourceV1 *m_copyControlSource = nullptr;
    QPointer<QMimeData> m_mimeData;
    QPointer<QMimeData> m_pendingMimeData;
    QPointer<DataControlOfferV1> m_currentOffer;
    qint64 m_nextOfferToken = 1;
    qint64 m_curOfferToken = 0;
    QStringList m_curMimeTypes;
};

#endif // COPYCLIENT_H
