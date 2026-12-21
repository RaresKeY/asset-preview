# Asset Preview in the browser

[GitHub Pages](https://rareskey.github.io/asset-preview/) opens directly into
Gallery. The sample library starts with six expedition images across Vehicles,
Stations and Equipment. **Send sample** delivers the other three, one at a
time, to the local inbox. Preserve the open view, position, zoom and project
pickers. The menu resets the session. A reload discards all changes.

## Runtime boundary

The Qt views and the browser build share `src/preview_core.h` for search ranking,
Overview and Projects column counts, fit scale and pointer-anchored zoom.
`src/web_demo.cpp` exports these operations to WebAssembly. Desktop search uses
Qt case folding. The demo has an ASCII catalogue and passes a normalized UTF-8
query with bounded field offsets. Both rank exact matches first and use stable
ordering for ties.

`site/demo.js` and `site/style.css` implement the browser controls and session.
Overview supports search, project filters, thumbnail density and collection
covers. Gallery and Single remember each image transform for this session.
Projects lets the user choose an image per pane. The native app owns disk
access, file watching, persistence, agent connections, generators, media
and 3D. The static demo has no upload or service endpoint.

## Build and check

Use Python 3, Clang with the wasm32 target and LLVM's wasm-ld. Choose an
empty output directory. Serve the build over HTTP so the browser can load the
module and Wasm file.

```sh
python3 tools/build_demo.py build/web
python3 -m http.server --bind 127.0.0.1 --directory build/web 8080
```

The optional Linux browser check uses the installed PySide6 Qt WebEngine,
Gamescope and glxinfo. It runs its own loopback server for a local build.

```sh
ASSET_PREVIEW_TEST_WIDTH=1280 ASSET_PREVIEW_TEST_HEIGHT=850 tools/offscreen.sh python3 tests/web_demo.py build/web
```

The Pages workflow builds from `main`, prints the candidate SHA-256 digests
and uploads only the HTML, CSS, JavaScript, Wasm, root app icon and nine
bundled WebP files. Check the deployed bytes against those digests. Pass
`https://rareskey.github.io/asset-preview/` in place of the build directory to
exercise the published app with the same browser checks.
