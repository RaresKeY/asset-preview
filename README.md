# Asset Preview

One persistent desktop window for images, 3D models, baked materials, video, audio, Markdown, code, and diffs. Open files directly or let scripts and AI agents push outputs into per-project galleries in the background.

![Asset Preview Gallery showing a selected render beside project thumbnails](docs/screenshots/hauler-gallery.png)

## Highlights

- **Per-project galleries and session persistence:** organize assets by project and sub-gallery in **Overview** (`Ctrl+0`), **Image Gallery** (`Ctrl+8`), **Projects** (`Ctrl+9`), or the **Explorer** sidebar (`Ctrl+B`). Grouped Overview shows one cover per bundle. Open it to browse the gallery or search for any member. Layouts, cameras, zoom/pan, and open galleries persist across restarts.
- **Non-intrusive background queue:** agent sends update files in the background without stealing focus or popping notifications; incoming items collect in the top-right queue until you choose to open them.
- **3D inspection and playback:** orbit/pan/zoom, orthographic presets (`1`/`3`/`7`/`9`/`5`), 4-View (`Ctrl+Alt+Q`), wireframe/quad edges (`E`), triangle counts (`M`), glTF/GLB animation timeline and stepped playback, synced side-by-side 3D compare, fast 1024 px GLB cache, plus **Part mode** and **Cut mode** (component selection, hide/isolate, X/Y/Z section planes, 0-200% exploded views, and JSON/Markdown review comments).
- **Rich media, files, and diffs:** rendered Markdown, syntax-highlighted code, inline or side-by-side diffs, linked before/after image toggle (`T`), `.selection.json` accept/deny cards, live `.ptex` material graphs, music-reactive audio, and libmpv video playback.
- **Low idle footprint:** static/paused views run no render loop, media players unload when off-page or hidden, and image/thumbnail caches stay strictly bounded.

More screenshots: [image comparison](docs/screenshots/image-preview-hauler.png) · [3D model preview](docs/screenshots/model-preview-hauler.png).

## Downloads

Grab the latest builds from [GitHub Releases](https://github.com/RaresKeY/asset-preview/releases) (`SHA256SUMS` covers every archive):

- **Windows x64 (portable ZIP, no Python required):** `asset-preview-0.1.0-windows-x86_64.zip` (`AssetPreview.exe` GUI + `asset-preview.exe` CLI). See [Windows installation](docs/install-windows.md).
- **Linux x64:** AppImage, portable `.tar.gz`/`.run`, `.deb`, `.rpm`, Arch `.pkg.tar.zst` + `PKGBUILD`, and Flatpak (+ host CLI bridge). See [Linux installation](docs/install-linux.md).

## Quick start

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

## Key shortcuts

| Area | Shortcuts / controls |
|---|---|
| Navigation | `Ctrl+0` Overview · `Ctrl+8` Gallery · `Ctrl+9` Projects · `Ctrl+B` Explorer · `Esc` return to Overview · `Left`/`Right` step · `F11` fullscreen |
| Management | `Ctrl+O` open · `Ctrl+W` close · `Ctrl+Shift+T` undo close · checkboxes/`Ctrl+click` multi-select · `Ctrl+F` search in Overview/files |
| 3D models | Drag orbit · right/middle/Shift drag pan · `F` fit · `Ctrl+Home` reset · `1`/`3`/`7`/`9` views · `5` ortho · `E` edges · `M` tris · `Ctrl+Alt+Q` 4-View |
| 3D animation & inspection | `Space` play/pause · `,`/`.` step frames · `Home` restart · **Preview / Part mode / Cut mode** toolbar selector for parts, cuts, explosion, and review notes |
| Images, media & files | `T` toggle linked before/after images · `Ctrl+Shift+S` save screenshot · `Ctrl+Shift+C` copy image/frame · `Alt+Z` wrap · `Shift+Left`/`Right` seek |

## Build from source

**Linux:** requires CMake 3.22+, C++20 compiler, Python 3, Qt 6.4+ (Widgets, Network, OpenGL, OpenGLWidgets), F3D 3.5+ (4.0+ recommended), VTK 9.7+ (for Part/Cut/Exploded inspection), MD4C, libmpv, and FFmpeg (`libavformat`, `libavcodec`, `libavutil`). Optional KF6 Parts enables the embedded Konsole Codex sidebar.

```sh
./tools/build.sh
python3 tools/install.py   # optional desktop entry, fish completion, and skill link
./bin/asset-preview
```

**Windows (MSYS2 UCRT64):** install `qt6-base`, `qt6-svg`, `qt6-imageformats`, `f3d`, `vtk`, `mpv`, `ffmpeg`, `md4c`, `cmake`, `ninja`, and `pkgconf`, then build:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
```

## Documentation and verification

```sh
./tools/test.sh functional    # plus gpu, files, selection, overview, projects, animation, crash-logging
```

[Agent workflow](docs/agent-flow.md) · [Protocol and settings](docs/protocol.md) · [Specs](specs/_readme.md) · [Windows install](docs/install-windows.md) · [Linux install](docs/install-linux.md) · [Verification](evidence/verification.md)

## License

[MIT](LICENSE) for Asset Preview. Bundled dependencies retain their own licenses; run `asset-preview licenses` or see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
