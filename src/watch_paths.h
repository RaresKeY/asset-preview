#pragma once

#include <QFileInfo>
#include <QSet>
#include <QString>

namespace preview {
// QFileSystemWatcher drops paths when a file or directory is removed. Its
// current subscriptions are reusable only for this reconciliation pass.
class WatchPaths {
    const QSet<QString> knownFiles;
    const QSet<QString> knownDirectories;
    QSet<QString> missing;
public:
    QSet<QString> files, directories;

    WatchPaths(const QSet<QString>& currentFiles, const QSet<QString>& currentDirectories)
        : knownFiles(currentFiles),knownDirectories(currentDirectories) {
        files.reserve(currentFiles.size());
    }

    void add(const QString& path) {
        if (path.isEmpty() || files.contains(path) || missing.contains(path)) return;
        const QFileInfo info(path);
        if (knownFiles.contains(path) || info.isFile()) files.insert(path);
        else missing.insert(path);
        auto parent=info.absolutePath();
        while (!parent.isEmpty() && !directories.contains(parent)) {
            const QFileInfo folder(parent);
            if (knownDirectories.contains(parent) || folder.isDir()) {
                directories.insert(parent);
                break;
            }
            // A disconnected drive or network share can have no existing root.
            const auto next=folder.absolutePath();
            if (next==parent || folder.isRoot()) break;
            parent=next;
        }
    }
};
}
