Keep Asset Preview open while your agent sends work. [Try the interactive demo](https://rareskey.github.io/asset-preview/).

### New in 0.2.0

- Group related previews under a single cover in Overview. Open the cover in Gallery or search for a particular file.
- Fit more work on screen with tighter cards, desktop palette colors and a search field that adapts to the available space.
- Keep visible thumbnails in the cache while the rest of the project loads.
- Send revisions with a stable ID and `--no-current` to preserve the current view.

### Downloads

- **Windows x86_64 (portable, no Python needed):** `asset-preview-0.2.0-windows-x86_64.zip` ([Windows instructions](https://github.com/RaresKeY/asset-preview/blob/main/docs/install-windows.md))
- **Linux x86_64:**
  - AppImage: `asset-preview-0.2.0-linux-x86_64.AppImage`
  - Portable: `asset-preview-0.2.0-linux-x86_64.tar.gz` and `.run`
  - Native packages: `.deb` (Ubuntu 24.04+/Debian 13+), `.rpm` (Fedora 42+), `.pkg.tar.zst` (Arch) + `PKGBUILD`
  - Experimental Slackware package, `asset-preview-0.2.0-x86_64-1.txz` (glibc 2.39+)
  - Flatpak: `asset-preview-0.2.0-linux-x86_64.flatpak` + host CLI bridge archive
  - Container: `ghcr.io/rareskey/asset-preview:0.2.0` (`latest` matches it)
  - ([Linux instructions](https://github.com/RaresKeY/asset-preview/blob/main/docs/install-linux.md))
- **Verification:** `SHA256SUMS` covers every Windows and Linux download.

### Requirements and Licensing

- **Windows:** Windows 10/11 x64 with OpenGL 3.3+ graphics drivers. Extract the ZIP and run `AssetPreview.exe` or `asset-preview.exe`.
- **Linux:** AppImage, portable, and native packages require glibc 2.39+, X11/XWayland, and host OpenGL/EGL/Vulkan loaders. Flatpak uses Freedesktop 25.08.
- **Licensing:** Asset Preview itself is MIT licensed. Bundled runtime libraries retain their own licenses (see `THIRD_PARTY_NOTICES.md` and `licenses/` inside each archive). Linux portable releases build LGPL FFmpeg and LGPL libmpv without GPL/nonfree components and accompany exact corresponding sources; the Windows MSYS2 UCRT64 portable bundle dynamically links MSYS2 packages (including GPL-licensed mpv/FFmpeg builds) with full license texts and package versions recorded in `licenses/` and `msys2-packages.txt`.
