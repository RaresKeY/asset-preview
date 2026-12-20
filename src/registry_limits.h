#pragma once

#include <QtGlobal>

namespace preview {
inline constexpr qsizetype MaxMessage = 10 * 1024 * 1024;
inline constexpr qsizetype MaxPreviewRegistrations = 5120;
inline constexpr qsizetype MaxProjects = 512;
inline constexpr qint64 MaxRegistryBytes = 80 * 1024 * 1024;
}
