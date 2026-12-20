#pragma once

#include <QJsonObject>
#include <QStringList>

namespace preview {
struct DesktopPaths {
    QString state, runtime, endpoint;
};
DesktopPaths desktopPaths();
QJsonObject desktopRequest(const QStringList& files);
bool forwardDesktopRequest(const QString& endpoint, const QJsonObject& request, QString& error);
}
