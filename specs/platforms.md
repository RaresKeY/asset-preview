# Platform and build contracts

`CMakeLists.txt`, `cmake/`, `src/build_features.h`, `src/desktop_entry.*`,
`src/platform_compat.h`, `src/windows_job.h`, `src/touch/` and the launchers
own these contracts. [Build and verification commands](../docs/platforms.md)
cover each profile.

## Desktop

Linux and Windows default to `desktop`. macOS defaults to `core`. Both use the
same project library, IPC protocol, Qt controls and saved configuration.
`desktop` requires F3D, libmpv and FFmpeg. Inspection needs compatible VTK.
Embedded terminal support requires Linux and KF6 Parts. The lazy module
signature includes the build profile, OS, CPU and renderer build contract.

`core` accepts images, files, selection documents and material graphs. It has
no renderer modules. Restored model, material, video and audio entries retain
their configuration and display an explanation. New unsupported registrations
fail before publication. Device-specific selection previews can still require
the full renderer. The CLI `capabilities` command runs the installed executable
with `--capabilities` without a GUI or service. The IPC method reports the
running service. Both report profile, kinds, Qt and viewer versions, inspection
and terminal availability. `--check-backends` checks the current module contract.

`--desktop [--] [files...]` uses the same private locations as the CLI.
Explicit socket or state switches belong to service mode. The runtime lock
survives GUI teardown. A second launch retries connection establishment within
five seconds and sends one bounded open or show request. Finder file events
enter the normal open path. The app keeps the current library on close according
to the user's preference. On macOS the Dock menu can show a hidden window.

| Platform | Default state | Runtime and IPC |
| --- | --- | --- |
| Linux | XDG state directory, then `asset-preview` | XDG runtime directory, then `asset-preview/preview.sock`, or the private per-user fallback |
| macOS | `~/Library/Application Support/Asset Preview` | `/tmp/asset-preview-UID/preview.sock` |
| Windows | `%LOCALAPPDATA%/AssetPreview/state` | Sibling `runtime` directory and the existing pipe derived from its normalized native path |

`ASSET_PREVIEW_RUNTIME_DIR` and `ASSET_PREVIEW_STATE_DIR` take precedence.
Unix directories must be private to their owner. Windows rejects reparse points
at the directory boundary. The server requests current-user socket access.
The Qt platform is native on Windows and macOS unless explicitly overridden.

Generators and thumbnail children use isolated process groups on Unix.
Linux also arms parent-death handling for thumbnail jobs. macOS uses a
close-on-exec signal pipe, Darwin timestamps, native crash registers and
background thread QoS for image work. Windows uses a new Job Object per
generator and per thumbnail child, assigned at creation. Closing its last
handle on completion or cancellation ends that job's descendants. A setup
failure aborts that launch. File opens, thumbnail arguments, crash paths and
3D imports preserve platform-native paths.

## Touch viewer

Android and iOS select `touch`. Desktop hosts can build the same UI for
testing. This target links Qt Widgets and SVG. It has no service, Python,
generator, media player or 3D renderer. Use the system picker, local file-open
events or desktop test arguments. Android accepts content-provider grants.
Ordinary remote URLs are rejected. The file list is session-only, holds up to
64 unique URLs and clears independently of source files.

One worker handles both reading and thumbnail scaling. Superseded pending
reads are discarded. Results require the current request number. While a new
file loads, the previous preview and its labels stay together for up to 120 ms.
Longer reads show the new filename and a loading message. Repeated navigation
does not extend that delay. Hiding or suspending drops decoded images,
text and thumbnails and invalidates pending output. Resuming reloads the
selection. The list retains at most 2 MiB of decoded thumbnails. Raster input
is bounded to 64 MiB, 100 million source pixels, 65,536 pixels per dimension,
a 64 MiB Qt image allocation setting and 2,048 pixels per preview edge.
Preview the first frame of PNG, JPEG, BMP, GIF or WebP when its Qt plugin
is present. UTF-8 text is limited to 256 KiB, rejects NUL and displays literally.

At fit, horizontal swipes navigate. When zoomed, dragging pans within bounds.
Pinch or double tap changes zoom between fit and 8×. Navigation remains
available through buttons and a keyboard. Rotation preserves the zoom and
constrains the pan. Controls keep their footprint across file types.
