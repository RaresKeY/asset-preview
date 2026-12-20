#include "read.h"
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QStringDecoder>

namespace touch {
bool supportedLocation(const QUrl& url) {
    if (!url.isValid() || !url.host().isEmpty()) {
#ifdef Q_OS_ANDROID
        // Android's document picker grants access to a specific provider URI.
        return url.isValid() && url.scheme()=="content" && !url.host().isEmpty();
#else
        return false;
#endif
    }
    const auto path=url.toLocalFile();
    return url.isLocalFile() && QFileInfo(path).isAbsolute() && !path.startsWith("//");
}

Document read(const QUrl& url) {
    constexpr qint64 maxSource=64*1024*1024, maxText=256*1024;
    constexpr int maxEdge=2048;
    auto fail=[](const QString& message) { return Document{{},{},{},message}; };
    if (!supportedLocation(url)) return fail("Choose a local image or text file.");
    const auto path=url.isLocalFile()?url.toLocalFile():url.toString(QUrl::FullyEncoded);
    if (url.isLocalFile() && !QFileInfo(path).isFile()) return fail("This file is no longer available.");
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return fail("Cannot read this file. Try opening it again.");
    if (file.isSequential() && file.size()<=0)
        return fail("Save a local copy to preview this stream.");
    if (file.size()>maxSource) return fail("Choose a file smaller than 64 MiB.");
    QImageReader reader(&file);
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    const auto format=reader.format().toLower();
    if (!format.isEmpty()) {
        if (format!="png" && format!="jpg" && format!="jpeg" && format!="webp" &&
            format!="gif" && format!="bmp") return fail("Choose a PNG, JPEG, WebP, GIF or BMP image.");
        const auto size=reader.size();
        if (!size.isValid() || size.isEmpty() || size.width()>65536 || size.height()>65536 ||
            qint64(size.width())*size.height()>100000000) return fail("This image exceeds the preview limits.");
        if (size.width()>maxEdge || size.height()>maxEdge) {
            const auto scaled=size.scaled(maxEdge,maxEdge,Qt::KeepAspectRatio);
            reader.setScaledSize(scaled.expandedTo({1,1}));
        }
        auto image=reader.read();
        if (image.isNull()) return fail("Unable to decode the image within the memory limit.");
        if (image.width()>maxEdge || image.height()>maxEdge)
            image=image.scaled(maxEdge,maxEdge,Qt::KeepAspectRatio,Qt::SmoothTransformation);
        const auto detail=QString("%1 × %2   ·   %3").arg(size.width()).arg(size.height()).arg(QString::fromLatin1(format.toUpper()));
        return {std::move(image),{},detail,{}};
    }
    if (file.pos()!=0 && !file.seek(0)) return fail("This document cannot be read from the beginning.");
    const auto bytes=file.read(maxText+1);
    if (file.error()!=QFileDevice::NoError) return fail("This document could not be read.");
    if (bytes.size()>maxText) return fail("Choose an image or a UTF-8 document up to 256 KiB.");
    QStringDecoder decode(QStringDecoder::Utf8,QStringConverter::Flag::Stateless);
    QString text=decode(bytes);
    if (bytes.contains('\0') || decode.hasError()) return fail("This format is not supported. Choose an image or UTF-8 text.");
    return {{},std::move(text),QString("Text   ·   %1 bytes").arg(bytes.size()),{}};
}
}
