// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd. & GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "datacontrolsource.h"
#include "data-control-client-protocol.h"

namespace KWayland
{
namespace Client
{

DataControlSourceV1::DataControlSourceV1(zwlr_data_control_source_v1 *source, QObject *parent)
    : QObject(parent)
    , m_source(source)
{
    static const zwlr_data_control_source_v1_listener s_listener = {
        .send = DataControlSourceV1::listener_send,
        .cancelled = DataControlSourceV1::listener_cancelled
    };
    if (m_source) {
        zwlr_data_control_source_v1_add_listener(m_source, &s_listener, this);
    }
}

DataControlSourceV1::~DataControlSourceV1()
{
    destroy();
}

void DataControlSourceV1::offer(const QString &mimeType)
{
    if (m_source && !mimeType.isEmpty()) {
        zwlr_data_control_source_v1_offer(m_source, mimeType.toUtf8().constData());
    }
}

void DataControlSourceV1::destroy()
{
    if (m_source) {
        zwlr_data_control_source_v1_destroy(m_source);
        m_source = nullptr;
    }
}

void DataControlSourceV1::listener_send(void *data, zwlr_data_control_source_v1 *source, const char *mimeType, int32_t fd)
{
    Q_UNUSED(source)
    auto *self = static_cast<DataControlSourceV1 *>(data);
    if (!self) {
        return;
    }
    Q_EMIT self->sendDataRequested(mimeType ? QString::fromUtf8(mimeType) : QString(), fd);
}

void DataControlSourceV1::listener_cancelled(void *data, zwlr_data_control_source_v1 *source)
{
    Q_UNUSED(source)
    auto *self = static_cast<DataControlSourceV1 *>(data);
    if (!self) {
        return;
    }
    self->destroy();
    Q_EMIT self->cancelled();
}

} // namespace Client
} // namespace KWayland
