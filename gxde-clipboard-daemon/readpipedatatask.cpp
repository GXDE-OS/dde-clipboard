// SPDX-FileCopyrightText: 2011 - 2026 UnionTech Software Technology Co., Ltd. & GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "readpipedatatask.h"
#include "datacontroloffer.h"

#include <QDebug>

#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <wayland-client.h>

namespace {
constexpr qsizetype MaxPipePayloadBytes = 24 * 1024 * 1024;
constexpr int PipeReadTimeoutMs = 3000;
} // namespace

ReadPipeDataTask::ReadPipeDataTask(wl_display *display,
                                   KWayland::Client::DataControlOfferV1 *offerV1,
                                   qint64 offerToken,
                                   const QString &mimeType,
                                   QObject *parent)
    : QObject(parent)
    , m_display(display)
    , m_offer(offerV1)
    , m_offerToken(offerToken)
    , m_mimeType(mimeType)
{
}

ReadPipeDataTask::~ReadPipeDataTask()
{
    closeFd();
}

void ReadPipeDataTask::start()
{
    if (!m_display || !m_offer || !m_offer->isValid() || m_mimeType.isEmpty()) {
        finish(true);
        return;
    }

    int pipeFds[2] = {-1, -1};
    if (pipe2(pipeFds, O_CLOEXEC) != 0) {
        qWarning() << "ReadPipeDataTask: pipe2 failed:" << errno;
        finish(true);
        return;
    }

    const int flags = fcntl(pipeFds[0], F_GETFL, 0);
    if (flags >= 0) {
        fcntl(pipeFds[0], F_SETFL, flags | O_NONBLOCK);
    }

    m_readFd = pipeFds[0];
    m_offer->receive(m_mimeType, pipeFds[1]);
    wl_display_flush(m_display);
    ::close(pipeFds[1]);

    m_notifier = new QSocketNotifier(m_readFd, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &ReadPipeDataTask::onReadable);

    m_timeoutTimer = new QTimer(this);
    m_timeoutTimer->setSingleShot(true);
    m_timeoutTimer->setInterval(PipeReadTimeoutMs);
    connect(m_timeoutTimer, &QTimer::timeout, this, &ReadPipeDataTask::onTimeout);
    m_timeoutTimer->start();
}

void ReadPipeDataTask::cancel()
{
    finish(false);
}

void ReadPipeDataTask::onReadable()
{
    if (m_finished || m_readFd < 0) {
        return;
    }

    char chunk[16384];
    for (;;) {
        const ssize_t n = ::read(m_readFd, chunk, sizeof(chunk));
        if (n > 0) {
            if (m_buffer.size() + n > MaxPipePayloadBytes) {
                qWarning() << "ReadPipeDataTask: payload exceeded cap for" << m_mimeType;
                m_buffer.clear();
                finish(true);
                return;
            }
            m_buffer.append(chunk, static_cast<qsizetype>(n));
            if (m_timeoutTimer) {
                m_timeoutTimer->start();
            }
        } else if (n == 0) {
            // EOF: complete payload received
            finish(true);
            return;
        } else {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return;
            }
            qWarning() << "ReadPipeDataTask: read error on" << m_mimeType << "errno:" << errno;
            finish(true);
            return;
        }
    }
}

void ReadPipeDataTask::onTimeout()
{
    qDebug() << "ReadPipeDataTask: timeout waiting for" << m_mimeType;
    finish(true);
}

void ReadPipeDataTask::finish(bool emitResult)
{
    if (m_finished) {
        return;
    }
    m_finished = true;

    if (m_timeoutTimer) {
        m_timeoutTimer->stop();
    }
    closeFd();

    if (emitResult) {
        Q_EMIT dataReady(m_offerToken, m_mimeType, m_buffer);
    }
    deleteLater();
}

void ReadPipeDataTask::closeFd()
{
    if (m_notifier) {
        m_notifier->setEnabled(false);
        delete m_notifier;
        m_notifier = nullptr;
    }
    if (m_readFd >= 0) {
        ::close(m_readFd);
        m_readFd = -1;
    }
}
