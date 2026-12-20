#pragma once
#include <QImage>
#include <QUrl>

namespace touch {
struct Document {
    QImage image;
    QString text, detail, error;
};
Document read(const QUrl&);
bool supportedLocation(const QUrl&);
}
