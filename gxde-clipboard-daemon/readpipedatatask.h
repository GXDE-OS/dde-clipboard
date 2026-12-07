// SPDX-FileCopyrightText: 2011 - 2026 UnionTech Software Technology Co., Ltd. & GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef READPIPEDATATASK_H
#define READPIPEDATATASK_H

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QSocketNotifier>
#include <QString>
#include <QTimer>

struct wl_display;

namespace KWayland {
namespace Client {
class DataControlOfferV1;
}
}

class ReadPipeDataTask : public QObject
{
    Q_OBJECT
public:
    explicit ReadPipeDataTask(wl_display *display,
                              KWayland::Client::DataControlOfferV1 *offerV1,
                              qint64 offerToken,
                              const QString &mimeType,
                              QObject *parent = nullptr);
    ~ReadPipeDataTask() override;

    void start();

Q_SIGNALS:
    void dataReady(qint64 offerToken, const QString &mimeType, const QByteArray &data);

public Q_SLOTS:
    void cancel();

private Q_SLOTS:
    void onReadable();
    void onTimeout();

private:
    void finish(bool emitResult);
    void closeFd();

    wl_display *m_display = nullptr;
    QPointer<KWayland::Client::DataControlOfferV1> m_offer;
    qint64 m_offerToken = 0;
    QString m_mimeType;
    int m_readFd = -1;
    bool m_finished = false;
    QByteArray m_buffer;
    QSocketNotifier *m_notifier = nullptr;
    QTimer *m_timeoutTimer = nullptr;
};

#endif // READPIPEDATATASK_H
