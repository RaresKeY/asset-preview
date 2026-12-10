# Windows installation

Downloads: [latest release](https://github.com/RaresKeY/asset-preview/releases).

## Portable ZIP (Windows 10 / 11 x64)

1. Download `asset-preview-0.1.0-windows-x86_64.zip` (and optionally `SHA256SUMS` to verify with `Get-FileHash`).
2. Extract the archive to any writable folder (for example `C:\Tools\asset-preview`).
3. Launch or connect files:
   - **GUI:** double-click `AssetPreview.exe`, or drag and drop `.glb`, `.png`, `.mp4`, `.wav`, or `.md` files onto `AssetPreview.exe`.
   - **CLI / agents:** add the folder to `PATH` or invoke `asset-preview.exe` directly:

```powershell
.\asset-preview.exe add C:\path\to\model.glb --project my-game --group props
.\asset-preview.exe status --json
.\asset-preview.exe stop
```

No separate Python, Qt, F3D, VTK, or mpv installation is required; the portable archive bundles its own runtime DLLs and embedded Python 3.12 interpreter. Keep the extracted folder layout intact.

## Paths and Requirements

- Requires Windows 10/11 x64 with OpenGL 3.3+ GPU drivers.
- State and crash logs are stored under `%LOCALAPPDATA%\AssetPreview\state` (override with `ASSET_PREVIEW_STATE_DIR`).
- Local IPC uses a per-user Windows Named Pipe (`\\.\pipe\asset-preview-...`), printed by `asset-preview.exe paths`.
- For building from source on Windows, install MSYS2 (`UCRT64`) with `qt6-base`, `qt6-svg`, `qt6-imageformats`, `f3d`, `vtk`, `mpv`, `ffmpeg`, and `md4c`, then configure with CMake + Ninja (`cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release`).
