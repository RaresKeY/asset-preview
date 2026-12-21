# Asset Preview

Keep one desktop window open while your AI agents send images, 3D models, materials, videos, audio and code for review. New work lands in the inbox without taking focus. Save a file again and its preview refreshes.

[**Open the web demo**](https://rareskey.github.io/asset-preview/) · [Downloads](#downloads) · [Quick start](#quick-start) · [Agent workflow](docs/agent-flow.md) · [Shortcuts](#key-shortcuts) · [Build](#build-from-source)

[![CI](https://github.com/RaresKeY/asset-preview/actions/workflows/ci.yml/badge.svg)](https://github.com/RaresKeY/asset-preview/actions/workflows/ci.yml)

[![Asset Preview on Linux showing the ice rover in Gallery with the thumbnail strip on the left](docs/screenshots/desktop-gallery.png)](https://rareskey.github.io/asset-preview/)

**[Try the expedition library in your browser](https://rareskey.github.io/asset-preview/)**. Zoom in on the rover, choose **Send sample** (+), then open the bell. The new preview waits in the inbox while you keep your place.

The demo runs the desktop app’s C++ search ranking, grid layout and image transforms through WebAssembly. It uses nine bundled images. Reload to reset it. Local files, agent connections, 3D and media playback stay in the desktop app.

| Overview | Projects |
| --- | --- |
| ![All nine expedition images in the desktop Overview, with search and project filters](docs/screenshots/desktop-overview.png) | ![Desktop Projects with individual pickers for Vehicles, Stations and Equipment](docs/screenshots/desktop-projects.png) |
| Find previews by name or project. Turn on **Group** to browse collections. | Keep one preview from each project in view and switch them independently. |

All three screenshots show the current Linux desktop build from `main`. Published downloads can lag behind this view.

## Downloads

Choose a build from the [latest stable release](https://github.com/RaresKeY/asset-preview/releases/latest). Verify your download against `SHA256SUMS`.

| Platform | Recommended download | Other options |
| --- | --- | --- |
| [Windows x64](docs/install-windows.md) | Portable ZIP, including Python | Launch `AssetPreview.exe` or use `asset-preview.exe` from a terminal |
| [Linux x64](docs/install-linux.md) | AppImage for glibc 2.39+ | Portable archive, self-extracting installer, Debian, RPM, Arch and experimental Slackware packages |
| [Other Linux distributions](docs/install-linux.md#flatpak) | Flatpak with Freedesktop 25.08 | Download the Flatpak client archive for host CLI integration |

Desktop downloads are available for Windows and Linux. The [build guide](docs/platforms.md)
covers the macOS app bundle and the experimental touch viewer for Android and iOS.
Run `asset-preview capabilities` to see which preview types the installed build supports.

## Quick start

Open Asset Preview, then run these commands where you keep your renders.

```sh
asset-preview add rover.png --id rover --project expedition --group vehicles --group-label Vehicles --no-current
asset-preview add skiff.png --id skiff --project expedition --group vehicles --group-label Vehicles --no-current
```

Open **Overview** with `Ctrl+0`. One Vehicles cover holds both renders. Open it to browse the gallery, search for a member with `Ctrl+F`, or press `Esc` to return. Reuse an ID for each revision and keep the same group when a new session picks up the project.

### Give an agent a standing instruction

> Send the requested deliverables to Asset Preview when ready. Check existing previews first, reuse stable IDs and keep related work in named project bundles. Use `--no-current` to preserve my view and verify registration with `asset-preview status --json`.

See the [agent guide](docs/agent-flow.md) for automation, generators and sender detection.

## What you can review

- Toggle before and after, link pan and zoom, or review selection cards.
- Orbit a model, compare cameras, isolate parts, cut sections and leave annotations.
- Scrub animations frame by frame or switch to four orthographic views. Use the optional 1024 px texture cache for heavy GLBs.
- Inspect baked materials and live `.ptex` graphs, play video and audio, or compare code and Markdown side by side.
- Return to your saved layout, cameras and projects. Hidden players unload, caches are bounded and paused views have no continuous render loop.

<details>
<summary>More command examples</summary>

```sh
asset-preview                                            # open the window
asset-preview model.glb image.png                        # open files directly
asset-preview add /path/chair.glb --project game --group props
asset-preview material albedo.png --normal n.png --orm orm.png --shape sphere
asset-preview diff before.cpp after.cpp --mode split
asset-preview add /path/choices.selection.json           # batch accept/deny cards
asset-preview add /path/material.ptex --kind graph       # live material graph
asset-preview layout overview                            # single | grid | overview | projects | gallery
asset-preview status --json
asset-preview stop
```

On Windows, run `asset-preview.exe` for CLI commands or double-click / drag files onto `AssetPreview.exe`.
To rebuild an asset automatically on source saves while its view is visible, attach a finite command with `--watch SOURCE --cwd DIR --exec CMD ...` (put `--exec` last).

</details>

## Key shortcuts

| Area | Shortcuts / controls |
|---|---|
| Navigation | `Ctrl+0` Overview · `Ctrl+8` Gallery · `Ctrl+9` Projects · `Ctrl+B` Explorer · `Esc` return to Overview · `Left`/`Right` step · `F11` fullscreen |
| Management | `Ctrl+K` jump to a preview · `Ctrl+F` search in Overview or the active file · `F3` / `Shift+F3` next / previous file match · `Ctrl+O` open · `Ctrl+W` close · `Ctrl+Shift+T` undo close · checkboxes/`Ctrl+click` multi-select |
| 3D models | Drag orbit · right/middle/Shift drag pan · `F` fit · `Ctrl+Home` reset · `1`/`3`/`7`/`9` views · `5` ortho · `E` edges · `M` tris · `Ctrl+Alt+Q` 4-View |
| 3D animation & inspection | `Space` play/pause · `,`/`.` step frames · `Home` restart · **Preview / Part mode / Cut mode** toolbar selector for parts, cuts, explosion, and review notes |
| Images, media & files | `T` toggle linked before/after images · `Ctrl+Shift+S` save screenshot · `Ctrl+Shift+C` copy image/frame · `Alt+Z` wrap · `Shift+Left`/`Right` seek |

## Build from source

**Linux** requires CMake 3.22+, C++20 compiler, Python 3, Qt 6.4+ (Widgets, Network, OpenGL, OpenGLWidgets), F3D 3.5+ (4.0+ recommended), VTK 9.7+ (for Part/Cut/Exploded inspection), MD4C, libmpv, and FFmpeg (`libavformat`, `libavcodec`, `libavutil`). Optional KF6 Parts enables the embedded Konsole Codex sidebar.

```sh
./tools/build.sh
python3 tools/install.py   # optional desktop entry, fish completion, and skill link
./bin/asset-preview
```

**Windows (MSYS2 UCRT64)** requires you to install `qt6-base`, `qt6-svg`, `qt6-imageformats`, `f3d`, `vtk`, `mpv`, `ffmpeg`, `md4c`, `cmake`, `ninja`, and `pkgconf`, then build:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
```

**macOS and mobile development** uses separate CMake profiles. See the [platform guide](docs/platforms.md)
for prerequisites, launch commands, included features and device checks.

## Documentation and verification

```sh
./tools/test.sh functional    # plus gpu, files, selection, overview, projects, animation, crash-logging
```

[Agent workflow](docs/agent-flow.md) · [Protocol and settings](docs/protocol.md) · [Specs](specs/_readme.md) · [Windows install](docs/install-windows.md) · [Linux install](docs/install-linux.md) · [Verification](evidence/verification.md)

## License

[MIT](LICENSE) for Asset Preview. Bundled dependencies retain their own licenses. Run `asset-preview licenses` or see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
