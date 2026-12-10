#!/usr/bin/env bash
set -euo pipefail
# Fixtures drive the viewer as a user. Agent-specific cases mark their own sender.
unset ANTIGRAVITY_CONVERSATION_ID CODEX_THREAD_ID CODEX_SESSION_ID CLAUDECODE ASSET_PREVIEW_AGENT
preview_project_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
preview_test_mode="${1:-functional}"
if (( $# )); then shift; fi
case "$preview_test_mode" in
    project-grid|project-grid-gpu)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-project-grid.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        read -r -a preview_qt_flags <<< "$(pkg-config --cflags --libs Qt6Widgets)"
        c++ -std=c++20 -O2 -fPIC -Wall -Wextra -Werror -I"$preview_project_root/src" \
            "$preview_project_root/tests/project_grid.cpp" "$preview_project_root/src/project_grid.cpp" \
            -o "$preview_test_directory/project-grid-check" "${preview_qt_flags[@]}"
        if [[ "$preview_test_mode" == project-grid-gpu ]]; then
            "$preview_project_root/tools/offscreen.sh" "$preview_test_directory/project-grid-check"
        else
            QT_QPA_PLATFORM=offscreen "$preview_test_directory/project-grid-check"
        fi
        ;;
    selection|selection-gpu)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-selection.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        read -r -a preview_qt_flags <<< "$(pkg-config --cflags --libs Qt6Widgets Qt6Test Qt6OpenGL)"
        c++ -std=c++20 -O2 -fPIC -Wall -Wextra -Werror -I"$preview_project_root/src" \
            "$preview_project_root/tests/selection_preview.cpp" "$preview_project_root/src/selection_document.cpp" \
            "$preview_project_root/src/selection_view.cpp" "$preview_project_root/src/file_document.cpp" \
            -o "$preview_test_directory/selection-check" "${preview_qt_flags[@]}"
        if [[ "$preview_test_mode" == selection-gpu ]]; then
            "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 "$preview_test_directory/selection-check"
            "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_SELECTION_GPU=1 python "$preview_project_root/tests/selection_integration.py" "$@"
        else
            QT_QPA_PLATFORM=offscreen "$preview_test_directory/selection-check"
            QT_QPA_PLATFORM=offscreen python "$preview_project_root/tests/selection_integration.py" "$@"
        fi
        ;;
    notifications-gpu)
        exec "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_FILES_NATIVE=1 python "$preview_project_root/tests/agent_notifications.py" "$@"
        ;;
    files|files-gpu)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-files.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        read -r -a preview_qt_flags <<< "$(pkg-config --cflags --libs Qt6Widgets Qt6Test Qt6OpenGL md4c)"
        c++ -std=c++20 -O2 -fPIC -Wall -Wextra -Werror -I"$preview_project_root/src" \
            "$preview_project_root/tests/file_preview.cpp" "$preview_project_root/src/file_document.cpp" \
            "$preview_project_root/src/file_view.cpp" "$preview_project_root/src/markdown_compat.cpp" -o "$preview_test_directory/file-check" "${preview_qt_flags[@]}"
        if [[ "$preview_test_mode" == files-gpu ]]; then
            "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 "$preview_test_directory/file-check"
            "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_FILES_NATIVE=1 ASSET_PREVIEW_CLIPBOARD_PROBE="$preview_test_directory/file-check" python "$preview_project_root/tests/files_integration.py" "$@"
        else
            QT_QPA_PLATFORM=offscreen "$preview_test_directory/file-check"
            QT_QPA_PLATFORM=offscreen python "$preview_project_root/tests/files_integration.py" "$@"
        fi
        ;;
    thumbnail-queue)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-thumbnails.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        read -r -a preview_qt_flags <<< "$(pkg-config --cflags --libs Qt6Widgets)"
        c++ -std=c++20 -O2 -fPIC -Wall -Wextra -Werror -I"$preview_project_root/src" \
            "$preview_project_root/tests/thumbnail_queue.cpp" "$preview_project_root/src/thumbnail_queue.cpp" \
            "$preview_project_root/src/preview_cache.cpp" "$preview_project_root/src/cache_diagnostics.cpp" \
            -o "$preview_test_directory/thumbnail-check" "${preview_qt_flags[@]}"
        QT_QPA_PLATFORM=offscreen "$preview_test_directory/thumbnail-check"
        ;;
    wayland-gpu) exec env ASSET_PREVIEW_TEST_PLATFORM=wayland "$preview_project_root/tools/offscreen.sh" python "$preview_project_root/tools/wayland-session.py" python "$preview_project_root/tests/wayland_integration.py" "$@" ;;
    overview-paint|overview-paint-wayland)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-paint.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        read -r -a preview_qt_flags <<< "$(pkg-config --cflags --libs Qt6Widgets Qt6OpenGL)"
        c++ -std=c++20 -O2 -fPIC -Wall -Wextra -Werror -I"$preview_project_root/src" \
            "$preview_project_root/tests/overview_paint.cpp" "$preview_project_root/src/overview_grid.cpp" \
            "$preview_project_root/src/thumbnail_queue.cpp" "$preview_project_root/src/preview_cache.cpp" \
            "$preview_project_root/src/cache_diagnostics.cpp" -o "$preview_test_directory/paint-check" "${preview_qt_flags[@]}"
        if [[ "$preview_test_mode" == overview-paint-wayland ]]; then
            env ASSET_PREVIEW_TEST_WIDTH="${ASSET_PREVIEW_TEST_WIDTH:-2600}" ASSET_PREVIEW_TEST_HEIGHT="${ASSET_PREVIEW_TEST_HEIGHT:-1800}" \
                "$preview_project_root/tools/offscreen.sh" python "$preview_project_root/tools/wayland-session.py" \
                env -u DISPLAY -u XAUTHORITY QT_QPA_PLATFORM=wayland python "$preview_project_root/tests/overview_paint.py" \
                "$preview_test_directory/paint-check" --compositor "$@"
        else
            "$preview_project_root/tools/offscreen.sh" python "$preview_project_root/tests/overview_paint.py" "$preview_test_directory/paint-check" "$@"
        fi
        ;;
    overview-dispatch)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-dispatch.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        read -r -a preview_qt_flags <<< "$(pkg-config --cflags --libs Qt6Widgets)"
        c++ -std=c++20 -O2 -fPIC -Wall -Wextra -Werror -I"$preview_project_root/src" \
            "$preview_project_root/tests/overview_dispatch.cpp" "$preview_project_root/src/overview_grid.cpp" \
            "$preview_project_root/src/thumbnail_queue.cpp" \
            "$preview_project_root/src/preview_cache.cpp" "$preview_project_root/src/cache_diagnostics.cpp" \
            -o "$preview_test_directory/dispatch-check" "${preview_qt_flags[@]}"
        QT_QPA_PLATFORM=offscreen "$preview_test_directory/dispatch-check"
        ;;
    async-loading|async-loading-gpu|model-snapshot-gpu|model-interaction-gpu)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-async.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        read -r -a preview_qt_flags <<< "$(pkg-config --cflags --libs Qt6Widgets Qt6OpenGL Qt6OpenGLWidgets)"
        preview_compile_flags=(-std=c++20 -O2 -fPIC -Wall -Wextra -Werror
            -I"$preview_project_root/src" -I"$preview_project_root/build/generated")
        if [[ "$preview_test_mode" == async-loading* ]]; then
            c++ "${preview_compile_flags[@]}" -shared "$preview_project_root/tests/model_worker_fixture.cpp" \
                -o "$preview_test_directory/asset-preview-f3d.so" "${preview_qt_flags[@]}"
            c++ "${preview_compile_flags[@]}" -DASSET_PREVIEW_HAS_INSPECTION=0 \
                "$preview_project_root/tests/async_loading.cpp" "$preview_project_root/src/model_surface.cpp" "$preview_project_root/src/viewer.cpp" \
                -o "$preview_test_directory/async-check" "${preview_qt_flags[@]}"
            if [[ "$preview_test_mode" == async-loading-gpu ]]; then
                "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 "$preview_test_directory/async-check"
            else
                QT_QPA_PLATFORM=offscreen "$preview_test_directory/async-check"
            fi
        else
            preview_tls_flags=()
            if [[ -e /usr/lib/libjemalloc.so ]]; then
                preview_tls_flags=(-Wl,--no-as-needed -lstdc++ -lc -ljemalloc -Wl,--as-needed)
            fi
            if [[ "$preview_test_mode" == model-interaction-gpu ]]; then
                c++ "${preview_compile_flags[@]}" -DASSET_PREVIEW_HAS_INSPECTION=0 \
                    "$preview_project_root/tools/profile_interaction.cpp" "$preview_project_root/src/model_surface.cpp" "$preview_project_root/src/viewer.cpp" \
                    -o "$preview_test_directory/interaction-check" "${preview_qt_flags[@]}" "${preview_tls_flags[@]}"
                ln -s "$preview_project_root/build/asset-preview-f3d.so" "$preview_test_directory/asset-preview-f3d.so"
                "$preview_project_root/tools/offscreen.sh" "$preview_test_directory/interaction-check" "$@"
            else
                c++ "${preview_compile_flags[@]}" "$preview_project_root/tests/model_snapshot.cpp" \
                    -o "$preview_test_directory/snapshot-check" "${preview_qt_flags[@]}" "${preview_tls_flags[@]}"
                "$preview_project_root/tools/offscreen.sh" "$preview_test_directory/snapshot-check" "$preview_project_root/build/asset-preview-f3d.so"
            fi
        fi
        ;;
    crash-logging) python "$preview_project_root/tests/crash_logging.py" "$@" ;;
    ovoxel) QT_QPA_PLATFORM=offscreen python "$preview_project_root/tests/ovoxel_integration.py" "$@" ;;
    ovoxel-gpu) exec "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 python "$preview_project_root/tests/ovoxel_integration.py" "$@" ;;
    cache-diagnostics)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-cache-diagnostics.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        read -r -a preview_qt_flags <<< "$(pkg-config --cflags --libs Qt6Core)"
        c++ -std=c++20 -O2 -fPIC -Wall -Wextra -Werror -I"$preview_project_root/src" \
            "$preview_project_root/tests/cache_diagnostics.cpp" "$preview_project_root/src/cache_diagnostics.cpp" \
            -o "$preview_test_directory/diagnostics-check" "${preview_qt_flags[@]}"
        "$preview_test_directory/diagnostics-check"
        ;;
    agy-sidebar-gpu) exec "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_FILES_NATIVE=1 python "$preview_project_root/tests/agy_sidebar_integration.py" "$@" ;;
    terminal-gpu) exec "$preview_project_root/tools/offscreen.sh" python "$preview_project_root/tests/terminal_environment_integration.py" "$@" ;;
    backend-compatibility) python "$preview_project_root/tests/backend_compatibility.py" "$@" ;;
    rebuild-activation) python "$preview_project_root/tests/rebuild_activation.py" "$@" ;;
    preview-cache)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-cache.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        read -r -a preview_qt_flags <<< "$(pkg-config --cflags --libs Qt6Gui)"
        c++ -std=c++20 -O2 -fPIC -Wall -Wextra -Werror -I"$preview_project_root/src" \
            "$preview_project_root/tests/preview_cache.cpp" "$preview_project_root/src/preview_cache.cpp" "$preview_project_root/src/cache_diagnostics.cpp" \
            -o "$preview_test_directory/cache-check" "${preview_qt_flags[@]}"
        "$preview_test_directory/cache-check"
        ;;
    projects) QT_QPA_PLATFORM=offscreen python "$preview_project_root/tests/projects_integration.py" "$@" ;;
    projects-gpu) exec "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 python "$preview_project_root/tests/projects_integration.py" "$@" ;;
    gallery) QT_QPA_PLATFORM=offscreen python "$preview_project_root/tests/gallery_integration.py" "$@" ;;
    gallery-gpu) exec "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 python "$preview_project_root/tests/gallery_integration.py" "$@" ;;
    overview) QT_QPA_PLATFORM=offscreen python "$preview_project_root/tests/overview_integration.py" "$@" ;;
    overview-gpu) exec "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 python "$preview_project_root/tests/overview_integration.py" "$@" ;;
    thumbnail-publication-gpu) exec "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 python "$preview_project_root/tests/thumbnail_publication.py" "$@" ;;
    content-thumbnails) QT_QPA_PLATFORM=offscreen python "$preview_project_root/tests/content_thumbnails.py" "$@" ;;
    content-thumbnails-gpu) exec "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 python "$preview_project_root/tests/content_thumbnails.py" "$@" ;;
    topology-gpu) exec "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 python "$preview_project_root/tests/topology_integration.py" "$@" ;;
    four-view-gpu|quad-view-gpu) exec "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 python "$preview_project_root/tests/four_view_integration.py" "$@" ;;
    model-reload-publication-gpu) exec "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 python "$preview_project_root/tests/model_reload_publication.py" "$@" ;;
    material-model)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-material-model.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        read -r -a preview_qt_flags <<< "$(pkg-config --cflags --libs Qt6Gui)"
        c++ -std=c++20 -O2 -fPIC -Wall -Wextra -Werror \
            "$preview_project_root/tests/material_sample.cpp" -o "$preview_test_directory/material-model-check" "${preview_qt_flags[@]}"
        "$preview_test_directory/material-model-check"
        ;;
    audio-waveform)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-waveform.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        read -r -a preview_waveform_flags <<< "$(pkg-config --cflags --libs Qt6Core libavformat libavcodec libavutil)"
        c++ -std=c++20 -O2 -fPIC -pthread -Wall -Wextra -Werror -I"$preview_project_root/src" \
            "$preview_project_root/tests/audio_waveform.cpp" "$preview_project_root/src/audio_waveform.cpp" \
            -o "$preview_test_directory/waveform-check" "${preview_waveform_flags[@]}"
        "$preview_test_directory/waveform-check"
        ;;
    compact-gpu) exec "$preview_project_root/tools/offscreen.sh" python "$preview_project_root/tests/compact_layout_integration.py" "$@" ;;
    reference-media-gpu) exec "$preview_project_root/tools/offscreen.sh" python "$preview_project_root/tests/reference_media_integration.py" "$@" ;;
    codex-origin) python "$preview_project_root/tests/codex_origin.py" "$@" ;;
    references-gpu) exec "$preview_project_root/tools/offscreen.sh" python "$preview_project_root/tests/codex_reference_integration.py" "$@" ;;
    animation) QT_QPA_PLATFORM=offscreen python "$preview_project_root/tests/animation_integration.py" "$@" ;;
    animation-gpu) exec "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 python "$preview_project_root/tests/animation_integration.py" "$@" ;;
    video-controls)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-controls.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        read -r -a preview_qt_flags <<< "$(pkg-config --cflags --libs Qt6Widgets)"
        c++ -std=c++20 -O2 -fPIC -Wall -Wextra -Werror -I"$preview_project_root/src" \
            "$preview_project_root/tests/video_controls.cpp" "$preview_project_root/src/video_controls.cpp" \
            "$preview_project_root/src/fullscreen_notice.cpp" "$preview_project_root/src/animation_controls.cpp" \
            -o "$preview_test_directory/controls-check" "${preview_qt_flags[@]}"
        QT_QPA_PLATFORM=offscreen "$preview_test_directory/controls-check"
        ;;
    theme)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-theme.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        read -r -a preview_qt_flags <<< "$(pkg-config --cflags --libs Qt6Widgets)"
        c++ -std=c++20 -O2 -fPIC -Wall -Wextra -Werror -I"$preview_project_root/src" \
            "$preview_project_root/tests/theme.cpp" -o "$preview_test_directory/theme-check" "${preview_qt_flags[@]}"
        QT_QPA_PLATFORM=offscreen "$preview_test_directory/theme-check"
        QT_QPA_PLATFORM=offscreen python "$preview_project_root/tests/theme_integration.py" "$@"
        ;;
    theme-gpu) exec "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 python "$preview_project_root/tests/theme_integration.py" "$@" ;;
    inspection-document)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-review.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        read -r -a preview_qt_flags <<< "$(pkg-config --cflags --libs Qt6Core)"
        c++ -std=c++20 -O2 -fPIC -Wall -Wextra -Werror -I"$preview_project_root/src" \
            "$preview_project_root/tests/inspection_document.cpp" "$preview_project_root/src/inspection/document.cpp" \
            -o "$preview_test_directory/review-check" "${preview_qt_flags[@]}"
        "$preview_test_directory/review-check"
        ;;
    inspection-cli) python "$preview_project_root/tests/inspection_cli.py" "$@" ;;
    inspection-matching)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-matching.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        c++ -std=c++20 -O2 -Wall -Wextra -Werror -I"$preview_project_root/src" \
            "$preview_project_root/tests/inspection_matching.cpp" -o "$preview_test_directory/matching-check"
        "$preview_test_directory/matching-check"
        ;;
    packaged) python "$preview_project_root/tests/packaged_entrypoints.py" "$@" ;;
    inspection-panel)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-panel.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        read -r -a preview_qt_flags <<< "$(pkg-config --cflags --libs Qt6Widgets)"
        c++ -std=c++20 -O2 -fPIC -Wall -Wextra -Werror -I"$preview_project_root/src" \
            "$preview_project_root/tests/inspection_panel.cpp" "$preview_project_root/src/inspection/panel.cpp" \
            -o "$preview_test_directory/panel-check" "${preview_qt_flags[@]}"
        QT_QPA_PLATFORM=offscreen "$preview_test_directory/panel-check"
        ;;
    placement)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-placement.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        read -r -a preview_qt_flags <<< "$(pkg-config --cflags --libs Qt6Core)"
        c++ -std=c++20 -fPIC -Wall -Wextra -Wpedantic "$preview_project_root/tests/window_placement.cpp" \
            -o "$preview_test_directory/window-placement" "${preview_qt_flags[@]}"
        "$preview_test_directory/window-placement"
        ;;
    metadata)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-metadata.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        read -r -a preview_qt_flags <<< "$(pkg-config --cflags --libs Qt6Core)"
        c++ -std=c++20 -fPIC -Wall -Wextra -Wpedantic "$preview_project_root/tests/triangle_counts.cpp" \
            -o "$preview_test_directory/triangle-counts" "${preview_qt_flags[@]}"
        "$preview_test_directory/triangle-counts"
        c++ -std=c++20 -O2 -fPIC -Wall -Wextra -Werror -I"$preview_project_root/src" \
            "$preview_project_root/tests/dependency_metadata.cpp" -o "$preview_test_directory/dependency-metadata" "${preview_qt_flags[@]}"
        "$preview_test_directory/dependency-metadata"
        ;;
    texture-preview)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-textures.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        read -r -a preview_qt_flags <<< "$(pkg-config --cflags --libs Qt6Gui)"
        c++ -std=c++20 -O2 -fPIC -Wall -Wextra -Werror -I"$preview_project_root/src" \
            "$preview_project_root/tests/texture_preview.cpp" "$preview_project_root/src/texture_preview.cpp" \
            -o "$preview_test_directory/texture-preview-check" "${preview_qt_flags[@]}"
        "$preview_test_directory/texture-preview-check"
        ;;
    gltf-image-decode-gpu) exec "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 python "$preview_project_root/tests/gltf_image_decode.py" "$@" ;;
    gltf-batching-gpu) exec "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 python "$preview_project_root/tests/gltf_batching.py" "$@" ;;
    gltf-import)
        preview_test_directory="$(mktemp -d /tmp/asset-preview-import-check.XXXXXX)"
        trap 'rm -rf -- "$preview_test_directory"' EXIT
        c++ -std=c++20 -O2 -fPIC -Wall -Wextra -Werror -I"$preview_project_root/src" -I/usr/include/vtk \
            "$preview_project_root/tests/gltf_import.cpp" -o "$preview_test_directory/gltf-import-check" -lvtkCommonCore -lvtksys
        "$preview_test_directory/gltf-import-check"
        ;;
    responsiveness) QT_QPA_PLATFORM=offscreen python "$preview_project_root/tests/responsiveness_integration.py" "$@" ;;
    responsiveness-gpu) exec "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 python "$preview_project_root/tests/responsiveness_integration.py" "$@" ;;
    optimization) QT_QPA_PLATFORM=offscreen python "$preview_project_root/tests/optimization_integration.py" "$@" ;;
    optimization-gpu) exec "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 python "$preview_project_root/tests/optimization_integration.py" "$@" ;;
    functional) QT_QPA_PLATFORM=offscreen python "$preview_project_root/tests/integration.py" "$@" ;;
    gpu) exec "$preview_project_root/tools/offscreen.sh" env ASSET_PREVIEW_GPU_TEST=1 python "$preview_project_root/tests/integration.py" "$@" ;;
    *) printf 'Usage: %s [functional|notifications-gpu|topology-gpu|four-view-gpu|gallery|gallery-gpu|files|files-gpu|thumbnail-queue|content-thumbnails|content-thumbnails-gpu|thumbnail-publication-gpu|model-reload-publication-gpu|wayland-gpu|overview-paint|overview-paint-wayland|overview-dispatch|async-loading|async-loading-gpu|model-snapshot-gpu|model-interaction-gpu|responsiveness|responsiveness-gpu|crash-logging|gpu|projects|projects-gpu|overview|overview-gpu|preview-cache|cache-diagnostics|terminal-gpu|agy-sidebar-gpu|backend-compatibility|rebuild-activation|references-gpu|compact-gpu|reference-media-gpu|codex-origin|material-model|audio-waveform|animation|animation-gpu|video-controls|metadata|texture-preview|gltf-import|gltf-image-decode-gpu|placement|inspection-document|inspection-cli|inspection-matching|inspection-panel|packaged|theme|theme-gpu|optimization|optimization-gpu] [unittest arguments]\n' "$0" >&2; exit 2 ;;
esac
