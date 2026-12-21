# Building Asset Preview for different platforms

| Profile | Intended use | Included |
| --- | --- | --- |
| `desktop` | Linux and Windows releases | Project library, text and images, media, 3D and optional inspection |
| `core` | macOS development and smaller desktop builds | The same desktop library with images, code, Markdown, diffs, selection documents and graphs |
| `touch` | Android and iOS development, desktop testing | Local images and plain text, a session file list, swiping, pinch zoom and pan |

The macOS and touch profiles are development targets. Native packaging,
graphics, file-provider, hardware and signing checks remain release work.
Existing desktop libraries can be reopened in the full viewer after using core.
Core keeps unsupported entries and explains which renderer they need.

## Desktop options

Use CMake 3.22+, a C++20 compiler and Qt 6.4+ for host builds.
See [desktop dependencies](../README.md) for the full renderer stack.
Core needs Qt Widgets, Network, OpenGL, OpenGLWidgets and MD4C.
Include the Qt SVG and image format plugins for the formats you use.

The Ninja presets build in separate `cmake-build-*` directories. For example,
a Linux developer can run the following commands.

```sh
cmake --preset core
cmake --build --preset core --parallel 3
./cmake-build-core/asset-preview-server --capabilities
python3 tests/desktop_startup.py cmake-build-core/asset-preview-server --profile core
```

The `desktop` preset uses the full dependencies. Use `./tools/build.sh` for
the regular Linux checkout and its coordinated rebuild. `bin/asset-preview`
uses the regular `build/` location. A direct launch with `--desktop` and an
optional list of files contacts the same user library as the CLI. To compare
profiles, stop the previous service first or set both
`ASSET_PREVIEW_RUNTIME_DIR` and `ASSET_PREVIEW_STATE_DIR` to private test
locations. The startup test creates its own separate locations.

Run `asset-preview capabilities` to inspect an installed build without opening
a window. `--check-backends` on the server validates the renderer modules
required by that build. Keep each desktop executable with its own modules.

## Windows

Use [the portable ZIP](install-windows.md) for a release. For source builds,
use the UCRT64 dependencies in the [Windows CI job](../.github/workflows/ci.yml).

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DASSET_PREVIEW_PROFILE=desktop
cmake --build build --parallel 3
./build/asset-preview-server.exe --check-backends
python tests/desktop_startup.py build/asset-preview-server.exe --profile desktop
```

The packaged `AssetPreview.exe` handles file drops directly. `asset-preview.exe`
runs the CLI through the embedded Python runtime. Keep the complete ZIP layout.
The service uses a private named pipe. Jobs use Windows' [creation-time job
assignment](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-updateprocthreadattribute)
to keep generated helpers together. Check paths with spaces, Unicode, a
missing drive, Explorer reveal and video thumbnails on a clean Windows machine.

## macOS

With Xcode command line tools, CMake and the Homebrew `qtbase`, `qtsvg` and
`md4c` development packages available, build from the checkout root.

```sh
prefix="$(brew --prefix qtbase);$(brew --prefix qtsvg);$(brew --prefix md4c)"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DASSET_PREVIEW_PROFILE=core -DCMAKE_PREFIX_PATH="$prefix"
cmake --build build --parallel 3
plutil -lint "build/Asset Preview.app/Contents/Info.plist"
python3 tests/desktop_startup.py "build/Asset Preview.app/Contents/MacOS/Asset Preview" --profile core
open "build/Asset Preview.app"
```

To test the touch viewer on macOS, point Qt to Homebrew's separate SVG package.

```sh
cmake -S . -B build/touch -DCMAKE_PREFIX_PATH="$prefix" \
  -DQt6Svg_DIR="$(brew --prefix qtsvg)/lib/cmake/Qt6Svg" \
  -DASSET_PREVIEW_PROFILE=touch -DCMAKE_BUILD_TYPE=Release
cmake --build build/touch --parallel 3
ctest --test-dir build/touch --output-on-failure
```

Finder can send local images and documents to the app. The Dock menu offers
**Show Asset Preview**. Test file-open delivery both on cold launch and while
hidden, Finder reveal, Command shortcuts, external displays and Retina scaling.
The build-tree app references local libraries. With Qt 6.5 or newer and its
deployment tools, stage a separate developer copy in a fresh directory.

```sh
stage="$(mktemp -d)"
cmake --install build --prefix "$stage"
app="$stage/Asset Preview.app"
otool -L "$app/Contents/MacOS/Asset Preview"
python3 tests/desktop_startup.py "$app/Contents/MacOS/Asset Preview" --profile core
```

The install step copies the Markdown library when dynamically linked and
prepares Qt frameworks and plugins using
[Qt's deployment tooling](https://doc.qt.io/qt-6/qt-deploy-runtime-dependencies.html).
Check the staged app on a separate Mac without development packages, including
Finder opens, thumbnails and SVG icons. Audit all transitive libraries and
notices before distribution. The [macOS deployment guide](https://doc.qt.io/qt-6/macos-deployment.html)
describes signing options. This build uses only local ad-hoc signing and has
no release signing or notarization workflow.

## Touch development

Test on a desktop first with Qt Widgets, SVG and Qt Test.

```sh
cmake --preset touch
cmake --build --preset touch --parallel 3
ctest --preset touch
```

For a device build use the target kit's [Qt CMake wrapper](https://doc.qt.io/qt-6/qt-add-executable.html)
and Qt 6.9 or newer. Keep each target's build tree separate. The examples assume
the matching host tools and SDKs are already installed.

### Android arm64

Set `QT_ANDROID` to the Android arm64 Qt kit. Configure the matching JDK,
[SDK and NDK paths](https://doc.qt.io/qt-6/android-build-environment-variables.html)
first.

```sh
"$QT_ANDROID/bin/qt-cmake" -S . -B cmake-build-android -G Ninja \
  -DASSET_PREVIEW_PROFILE=touch -DANDROID_ABI=arm64-v8a \
  -DANDROID_SDK_ROOT="$ANDROID_SDK_ROOT" -DANDROID_NDK_ROOT="$ANDROID_NDK_ROOT" \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build cmake-build-android --target apk
```

### iPhone and iPad

Set `QT_IOS` to the iOS Qt kit on a Mac with Xcode.

```sh
"$QT_IOS/bin/qt-cmake" -S . -B cmake-build-ios -G Xcode -DASSET_PREVIEW_PROFILE=touch
cmake --build cmake-build-ios --config Debug -- -sdk iphonesimulator CODE_SIGNING_ALLOWED=NO
```

Use the generated Xcode project to select a development team and physical
device. Confirm the native picker grants access, cancel and reopen it, rotate
while zoomed, check safe areas and accessibility, then background and resume
under memory pressure. Check WebP support with the device's actual Qt plugins.
The viewer previews the first image frame and up to 256 KiB of plain UTF-8
text. It does not run desktop projects, media or generators.
