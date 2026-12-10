Multi-platform desktop release (Windows x86_64 and Linux x86_64), including the MIT application license.

### Highlights in 0.1.0

- **Windows x86_64 portable release** with bundled Python, Qt 6, F3D 4, VTK, libmpv, FFmpeg, and MD4C (`AssetPreview.exe` GUI launcher + `asset-preview.exe` CLI).
- **Per-project galleries and Overview:** organize previews by project and sub-gallery, browse all open assets in Overview (`Ctrl+0`), Image Gallery (`Ctrl+8`), Projects grid (`Ctrl+9`), or Explorer sidebar (`Ctrl+B`), with state preserved across restarts.
- **Non-intrusive background queue:** agent sends update in the background without stealing focus or notifying by default, queuing incoming previews in the top-right menu until you open them.
- **3D inspection and playback:** part selection, hide/isolate, X/Y/Z cut planes, and 0-200% exploded views (VTK 9.7+), 4-View orthographic layout (`Ctrl+Alt+Q`), glTF/GLB animation timeline and stepped playback, and fast 1024 px GLB preview cache.
- **Files, diffs, and selection cards:** native MD4C Markdown preview, syntax-colored code, inline/split diffs, before/after image toggle (`T`), `.selection.json` decision cards, and Undo Close (`Ctrl+Shift+T`).

### Downloads

- **Windows x86_64 (portable, no Python needed):** `asset-preview-0.1.0-windows-x86_64.zip` ([Windows instructions](https://github.com/RaresKeY/asset-preview/blob/main/docs/install-windows.md))
- **Linux x86_64:**
  - AppImage: `asset-preview-0.1.0-linux-x86_64.AppImage`
  - Portable: `asset-preview-0.1.0-linux-x86_64.tar.gz` and `.run`
  - Native packages: `.deb` (Ubuntu 24.04+/Debian 13+), `.rpm` (Fedora 42+), `.pkg.tar.zst` (Arch) + `PKGBUILD`
  - Flatpak: `asset-preview-0.1.0-linux-x86_64.flatpak` + host CLI bridge archive
  - Container: `ghcr.io/rareskey/asset-preview:0.1.0` (`latest` matches it)
  - ([Linux instructions](https://github.com/RaresKeY/asset-preview/blob/main/docs/install-linux.md))
- **Verification:** `SHA256SUMS` covers every Windows and Linux download.

### Requirements and Licensing

- **Windows:** Windows 10/11 x64 with OpenGL 3.3+ graphics drivers. Extract the ZIP and run `AssetPreview.exe` or `asset-preview.exe`.
- **Linux:** AppImage, portable, and native packages require glibc 2.39+, X11/XWayland, and host OpenGL/EGL/Vulkan loaders. Flatpak uses Freedesktop 25.08.
- **Licensing:** Asset Preview itself is MIT licensed. Bundled runtime libraries retain their own licenses (see `THIRD_PARTY_NOTICES.md` and `licenses/` inside each archive). Linux portable releases build LGPL FFmpeg and LGPL libmpv without GPL/nonfree components and accompany exact corresponding sources; the Windows MSYS2 UCRT64 portable bundle dynamically links MSYS2 packages (including GPL-licensed mpv/FFmpeg builds) with full license texts and package versions recorded in `licenses/` and `msys2-packages.txt`.
