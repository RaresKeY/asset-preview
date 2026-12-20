#pragma once

#include <QString>

namespace preview {
// File identity shared by the explorer, watch list and thumbnail scheduler.
// Selection, playback state and viewed flags live on the current entry.
struct LibrarySource {
    QString id, label, project, path, kind;
    bool operator==(const LibrarySource&) const = default;
};
}
