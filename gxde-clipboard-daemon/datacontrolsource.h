// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd. & GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef DATACONTROLSOURCE_H
#define DATACONTROLSOURCE_H

#include <QObject>
#include <QString>

struct zwlr_data_control_source_v1;

namespace KWayland
{
namespace Client
{

class DataControlSourceV1 : public QObject
{
    Q_OBJECT
public:
    explicit DataControlSourceV1(zwlr_data_control_source_v1 *source, QObject *parent = nullptr);
    ~DataControlSourceV1() override;

    void offer(const QString &mimeType);
    void destroy();
    zwlr_data_control_source_v1 *raw() const { return m_source; }

Q_SIGNALS:
    void sendDataRequested(const QString &mimeType, qint32 fd);
    void cancelled();

private:
    static void listener_send(void *data, zwlr_data_control_source_v1 *source, const char *mimeType, int32_t fd);
    static void listener_cancelled(void *data, zwlr_data_control_source_v1 *source);

    zwlr_data_control_source_v1 *m_source = nullptr;
};

} // namespace Client
} // namespace KWayland

#endif // DATACONTROLSOURCE_H
