# Distribution

Source ownership: `packaging/`, `.github/workflows/ci.yml`, `.github/workflows/release.yml`,
`CMakeLists.txt`, `LICENSE`, `THIRD_PARTY_NOTICES.md`. Current release version: `0.2.0`;
platforms: Linux x86_64 and Windows x86_64.
The [platform contracts](platforms.md) define the additional macOS core bundle
and touch development builds. These have no public release target. macOS CI
builds the app, checks its metadata and tests the service and CLI together.
With Qt 6.5 or newer, the macOS core install target stages a separate developer
bundle. It redirects a dynamic MD4C dependency to a local copy in Frameworks,
includes license notices and uses Qt deployment for the app and plugins. The
CI job checks Cocoa, offscreen and SVG plugins and repeats the startup test
from an install prefix containing spaces. If the Homebrew Brotli decoder references
its common library via `@rpath`, stage the exact filename in `Contents/lib`.
If Qt deploys a second copy in Frameworks, link the lookup path to that copy
and renew the local signature. CI checks for unresolved paths, duplicate loads
and loading that library outside the app. The touch
build sets `Qt6Svg_DIR` for Homebrew's separate SVG prefix. Local ad-hoc signing does not
produce a notarized release.

The Pages workflow builds the [web demo](web-demo.md) and publishes only its
static output. It shares desktop C++ logic and cannot connect to agents.

The Ubuntu 24.04 build image compiles FFmpeg 7.1.5 without GPL/nonfree components,
libmpv 0.41.0 in LGPL mode, VTK 9.7.2, F3D 4.0.1 with native/Assimp 6.0.5 readers,
the optional `asset-preview-inspection.so` backend, and the current application. Downloaded sources are SHA256-pinned. Qt and other
system libraries come from Ubuntu's authenticated package repositories. Ubuntu
package versions and corresponding sources accompany each artifact; subsequent
rebuilds can receive distribution updates.

The standalone `.run` bundles compiled service/backend modules, Qt plugins,
Python interpreter/stdlib and their dynamic dependency closure. It self-extracts
into a private version/content-addressed cache directory. glibc and graphics
loader/driver libraries remain host requirements (glibc >=2.39). Optional GPL
Python readline/GDBM extensions are excluded. Runtime libraries remain replaceable.
The compiled Qt icon resource avoids checkout-specific paths.

The runtime container includes the same bundle plus Ubuntu graphics libraries,
fonts and corresponding-source archive. Its default command runs a foreground service supervisor and opens the window.
Override the command to run the CLI against a shared mounted socket.
Display, GPU and project mounts must be provided explicitly. The local workstation
uses the shared managed Podman runner for validation. No host GPU drivers are
copied into release artifacts. Container generators execute inside the container.

The manually dispatched GitHub workflow builds artifacts (or loads locally
validated artifacts from the draft release), checks service startup,
pushes the private GHCR package using its scoped GITHUB_TOKEN, and uploads a draft
release. Publish the draft only after local hardware validation and privacy review.
Application source uses MIT in root `LICENSE`; dependencies retain their licenses. Source packages,
notices, dependency manifest and checksums are release artifacts.
`packaging/validate.py` checks image/model/material/video loads and hardware
renderer identity in an isolated Gamescope display session. Local generated
release outputs are removed after remote upload verification.

The release omits Qt’s optional TIFF plugin because Ubuntu’s TIFF library links
GPL JBIG code. Convert TIFF image previews to PNG; this restriction does not
change the separately built VTK model readers. Minimal libmpv omits scripting.
The minimal FFmpeg filter allowlist includes metadata-only `astats` and
`aspectralstats` for music-reactive audio previews, alongside the existing media
conversion filters.

Historical release 0.0.1 is available on GitHub with private GHCR tag `0.0.1`.
Its application snapshot is commit
`6a1ca605c8f12018649d51193a3b1a1c3803aa7d`; later CI-only fixes prepare the
GitHub runner's host graphics loaders. `evidence/releases/0.0.1/validation.json`
records remote digests and isolated native/container hardware preview checks.
Proof covers NVIDIA RTX 2080 Ti with X11/XWayland, not every Linux/GPU combination.
The container supplies OpenGL loaders and font configuration; host GPU drivers
are supplied at launch. `docs/distribution-options.md` compares conventional
Linux formats and documents the MIT application license.
The root `VERSION` controls package/CLI versions; all 0.0.2 formats include MIT
`LICENSE`. Historical 0.0.1 artifacts are retained at their original tag.


Desktop formats share one portable dynamic payload: `.tar.gz`, self-extracting
`.run`, AppImage, `.deb`, `.rpm` and makepkg-built Arch `.pkg.tar.zst`. Native
packages install private libraries under `/opt/asset-preview` and standard
CLI/desktop/icon/AppStream/license entries. They require glibc >=2.39 and system
graphics loaders; packages remain unsigned local downloads, not apt/dnf/AUR
repository publications. AppImage assembly uses a checksum-pinned type-2 runtime
and SquashFS; its MIT/LGPL and static-library notices/rebuild sources accompany
the corresponding-source archive. Runtime binary downloads are content-checked;
if upstream replaces a continuous asset, refresh the pin and sources together.

Flatpak uses `io.github.RaresKeY.AssetPreview`, Freedesktop 25.08 and the
committed binary-payload manifest. It has X11/IPC/DRI access, broad host and temp
filesystem permissions, a writable private socket prefix and the Flatpak host
command D-Bus permission for generators. This is a trusted developer tool with
host execution; no strict sandbox claim. Its host CLI bridge is a separate small
release archive requiring host Python 3. The `.flatpak` bundle and bridge are
GitHub Release downloads; no public Flathub submission or remote update channel.
`docs/install-linux.md` owns install/remove/update commands and platform limits.
Source and packaged desktop entries use `open %F`, accepting local file drops
and file arguments while retaining ordinary no-file launches. This changes source
integration and future packages; frozen release artifacts remain unchanged.
Flatpak routes those file activations through the foreground supervisor, which
shares CLI parsing and owns the native service until shutdown. Concurrent or later
activations reuse that child under the private startup flock. Explicit `start`
starts or pings the service without opening a window; a later GUI/file activation
can reuse that hidden owner. Read-only and
control commands retain the ordinary client path. `tools/test.sh packaged` checks
these lifetimes against the prepared native binary in a temporary fixture bundle;
it does not create distribution artifacts or install dependencies.

Public GitHub release 0.0.2 uses frozen tag snapshot
`4bb0516f7825ca3234848470f8a8fb11cdd85db7`, with all desktop formats, the host
Flatpak bridge, verified PKGBUILD, dependency sources and checksums in GitHub
Releases. GHCR `0.0.2` and `latest` share digest
`sha256:45968df011d338526ccf61c923bfc699b1b32659470fd8b38dfc7164bd935bee`.
`evidence/releases/0.0.2/validation.json` records remote hashes, native installs,
AppImage/Flatpak/container NVIDIA GPU previews and Flatpak host child-group
cleanup on hide, shutdown, timeout and normal completion. Source on `main` may
include later UI work beyond the frozen release. The packaging recipe pins VTK
9.4.2. The optional Parts/Cuts inspector requires VTK 9.7+ and is available in
compatible source builds. Runtime libraries and graphics
drivers remain external as described above; native packages are unsigned.
The temporary OCI transport archive is removed from Releases after private GHCR
publication; generated local candidates are removed after remote verification.

Local Podman builds use `packaging/build-image.sh`. The default runtime target is retained; `ASSET_PREVIEW_BUILD_TARGET=build` or `artifacts` marks task images ephemeral. Intermediate build images carry ephemeral retention and project labels. The wrapper holds the shared workstation build-retention flock. This local policy does not change published Docker/GHCR release workflows.

Host source builds optionally find KF6 Parts and load the installed Konsole KPart
for the Codex dock. Existing portable releases do not bundle Konsole. Builds
without KF6 Parts retain capture/annotation and report terminal unavailability;
future distribution of the optional terminal must account for its KDE dependency
closure and component licenses in THIRD_PARTY_NOTICES.md.

The native Markdown compatibility bridge directly links the installed MD4C
library. CMake requires `pkg-config md4c`; Ubuntu build images install `libmd4c-dev`
headers, and `vendored/` is copied so its supplemental MD4C license notice accompanies
the payload.

Continuous integration (`.github/workflows/ci.yml`) runs public-hygiene checks,
Linux builds and offscreen tests (Arch container with Qt 6, F3D 4, VTK 9.7+,
mpv, FFmpeg, and MD4C), and Windows x86_64 MSYS2 UCRT64 builds with isolated-PATH
smoke tests of the portable bundle. All three desktop jobs exercise the touch
profile on the host. The Windows ZIP includes FFmpeg and FFprobe executables
next to the service and checks their DLL closure. The GUI launcher forwards
file arguments to the native viewer. The console launcher uses bundled Python.
Native icons are reproducible from the root SVG via `packaging/platform-icons.py` with librsvg.

Release workflow (`.github/workflows/release.yml`) triggers on `v*` tags (matching
`VERSION`) or manual dispatch. It builds Linux desktop/container artifacts alongside
the Windows x86_64 portable ZIP (`packaging/bundle-windows.py`, statically linked
`asset-preview.exe` / `AssetPreview.exe` launchers from `packaging/win-launcher.cpp`,
SHA256-pinned Python 3.12 embeddable runtime, MSYS2 UCRT64 DLL closure, `qt.conf`,
and bundled MSYS2 license notices), merges all outputs into one unified `SHA256SUMS`,
and publishes the GitHub Release.

The experimental Slackware x86_64 TXZ uses the same native payload under
`/opt/asset-preview` as DEB and RPM, with root ownership, a CLI wrapper and
`install/slack-desc`. The packaging job verifies both executable modes and the
package description. It requires glibc 2.39+ and the same host graphics stack.

Windows defaults to the stock F3D glTF reader. The MSYS2 DLL omits importer
symbols required by the optional strided-byte adapter. The inspection module
links VTK CommonExecutionModel explicitly and vtksys directly on Windows. Linux retains the optimized reader where
the SDK supports it.
