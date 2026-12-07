// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd. & GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "datacontroldevice.h"
#include "datacontroloffer.h"
#include "datacontrolsource.h"
#include "data-control-client-protocol.h"

namespace KWayland
{
namespace Client
{

DataControlDeviceV1::DataControlDeviceV1(zwlr_data_control_device_v1 *device, QObject *parent)
    : QObject(parent)
    , m_device(device)
{
    static const zwlr_data_control_device_v1_listener s_listener = {
        .data_offer = DataControlDeviceV1::listener_data_offer,
        .selection = DataControlDeviceV1::listener_selection,
        .finished = DataControlDeviceV1::listener_finished,
        .primary_selection = DataControlDeviceV1::listener_primary_selection
    };
    if (m_device) {
        zwlr_data_control_device_v1_add_listener(m_device, &s_listener, this);
    }
}

DataControlDeviceV1::~DataControlDeviceV1()
{
    qDeleteAll(m_pendingOffers);
    m_pendingOffers.clear();
    destroy();
}

void DataControlDeviceV1::setSelection(quint32 serial, DataControlSourceV1 *source)
{
    Q_UNUSED(serial)
    if (m_device) {
        zwlr_data_control_device_v1_set_selection(m_device, source ? source->raw() : nullptr);
    }
}

void DataControlDeviceV1::destroy()
{
    if (m_device) {
        zwlr_data_control_device_v1_destroy(m_device);
        m_device = nullptr;
    }
}

void DataControlDeviceV1::listener_data_offer(void *data, zwlr_data_control_device_v1 *device, zwlr_data_control_offer_v1 *id)
{
    Q_UNUSED(device)
    auto *self = static_cast<DataControlDeviceV1 *>(data);
    if (!self || !id) {
        return;
    }
    if (auto *old = self->m_pendingOffers.take(id)) {
        delete old;
    }
    self->m_pendingOffers.insert(id, new DataControlOfferV1(id, nullptr));
}

void DataControlDeviceV1::listener_selection(void *data, zwlr_data_control_device_v1 *device, zwlr_data_control_offer_v1 *id)
{
    Q_UNUSED(device)
    auto *self = static_cast<DataControlDeviceV1 *>(data);
    if (!self) {
        return;
    }
    if (!id) {
        Q_EMIT self->selectionCleared();
        return;
    }
    DataControlOfferV1 *offer = self->m_pendingOffers.take(id);
    if (offer) {
        Q_EMIT self->dataOffered(offer);
    } else {
        // Fallback: compositor sent selection for an untracked offer proxy
        zwlr_data_control_offer_v1_destroy(id);
    }
}

void DataControlDeviceV1::listener_finished(void *data, zwlr_data_control_device_v1 *device)
{
    Q_UNUSED(device)
    auto *self = static_cast<DataControlDeviceV1 *>(data);
    if (!self) {
        return;
    }
    qDeleteAll(self->m_pendingOffers);
    self->m_pendingOffers.clear();
    self->destroy();
    Q_EMIT self->finished();
}

void DataControlDeviceV1::listener_primary_selection(void *data, zwlr_data_control_device_v1 *device, zwlr_data_control_offer_v1 *id)
{
    Q_UNUSED(device)
    auto *self = static_cast<DataControlDeviceV1 *>(data);
    if (!self || !id) {
        return;
    }
    // Dispose primary-selection offers cleanly without disturbing clipboard offers
    if (DataControlOfferV1 *primaryOffer = self->m_pendingOffers.take(id)) {
        delete primaryOffer;
    } else {
        zwlr_data_control_offer_v1_destroy(id);
    }
}

} // namespace Client
} // namespace KWayland
