#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace preview {
#ifdef ASSET_PREVIEW_CORE_ONLY
inline constexpr bool richBackends=false;
#else
inline constexpr bool richBackends=true;
#endif
inline bool supportsKind(const QString& kind) {
    return richBackends || (kind!="model" && kind!="material" && kind!="audio" && kind!="video");
}
inline QJsonObject buildFeatures() {
    QJsonArray kinds{"image","file","selection","graph"};
    if constexpr (richBackends)
        for (const auto* kind:{"model","material","audio","video"}) kinds.append(kind);
    return {{"profile",richBackends?"desktop":"core"},{"kinds",kinds},
            {"inspection",bool(ASSET_PREVIEW_HAS_INSPECTION)},{"terminal",bool(ASSET_PREVIEW_HAS_TERMINAL)},
            {"version",ASSET_PREVIEW_VERSION},{"qt",qVersion()}};
}
}
