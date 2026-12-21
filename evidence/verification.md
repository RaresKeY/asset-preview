# Verification

## Platform checks · December 21, 2026

The thumbnail queue reproduced redundant worker creation when switching to
an alias before its key was known. Six repeat runs and the standard queue test
kept the child PID for matching keys, replaced it for different settings and
rejected stale output. Two native Overview checks covered navigation and
foreground input preemption. The macOS loader trace showed one copy of the
Brotli common library inside the staged app's Frameworks directory.

The selection service previously missed an externally saved decision on the
fifth local run. With the directory and file watches active before the read,
25 consecutive runs passed creation, atomic replacement, incomplete writes,
revision invalidation and restart. The native selection fixture and both
Gamescope service tests passed with the same desktop build.

The crash fixture passed 12 tests with expression-style signal macros. The
macOS runner then built and launched both the development app and its staged
copy. The touch navigation checks passed locally at both scales with an explicit
Qt SVG package directory.

With only Adwaita fonts, a 330 px video bar offered 176 px for the 178 px
elapsed and total label at 100 hours. Accounting for all timeline column gaps
passed the playback and fullscreen checks with the normal font set and with
Adwaita at both standard and 125% scale.

## Browser demo and native captures · December 21, 2026

Linux Release and the static Pages build were exercised on private Gamescope
displays with an RTX 2080 Ti. Native startup and backend checks, four Overview
tests, pointer zoom, project grid, eleven Gallery tests, compact layout and
seven platform contracts passed. The three 1180 × 780 README screenshots were
captured from the desktop service after loading the nine bundled images.

Qt WebEngine exercised the built app over loopback. Gallery, Single, Overview
and Projects fit widths from 320 to 1260 px. The check covered keyboard search,
project selection, the inbox, per-image zoom retention, background deliveries,
dark and light themes, expanded view and reset. The WebAssembly build has no
imports. Column counts matched the desktop formulas across nine size steps and
1,200 viewport widths. Pointer zoom round trips preserved the anchor.

## Desktop controls and search · December 21, 2026

Linux Release, Qt 6.12.1, isolated Gamescope and nested Wayland on the RTX
2080 Ti. With the same 1100 × 800 output and nine local images, the toolbar
went from 57 to 43 px. Five incoming items occupied a 378 × 329 panel,
down from 404 × 409. The 540 × 380 check kept whole rows, both actions
and the panel inside the window. Dark and light captures covered menus,
pickers, project panes, Jump to and attached file controls.

Before the fix, inserting a paragraph above a Markdown hit selected an
unrelated word after reload. Editing the query retained that highlight.
The repeat check followed the second hit and cleared it on edit. Returning
to Overview search after moving right now outlines the entry Enter opens.
Regression checks include manual selections, UTF-16 offsets, removed matches,
the two find buttons, initial keyboard focus and stable field geometry.

Native suites passed for Overview (38), Projects (18), Gallery (11),
notifications (11), files (10), selection (2) and themes (3). Two animation
transport checks and two nested Wayland menu and comparison checks passed.
The clipboard fixture now waits for compositor activation and exposure
before sending its first shortcut. Compact layout, project grid, playback
geometry, Overview dispatch, backend preflight and desktop startup passed.
The native theme run covered the hardware case skipped by the offscreen run.
Fusion and Breeze each passed Overview paint checks at 1×, 1.25×, 1.5× and
2× with 872 retained frames and 24 Wayland compositor captures in total.

## Image navigation · December 20, 2026

`tools/profile_stepping.py` sends a native arrow event and samples the center
of the application window until it shows the next source color. A matching
thumbnail counts as the first visible response. The test also checks the
selected ID in memory and on disk, one active view and zero active views on
hide. It excludes physical display scanout and does not measure full decode
completion. Separate burst tests check the final full image dimensions.

Linux Release builds ran in one private 1280 × 850 Gamescope session on the
RTX 2080 Ti. Each fresh library had 2,700 registrations and 300 projects.
The first 13 files were distinct 384 × 384 PNGs. Each pass moved forward 12
times and back 12 times. The builds ran in the order below and then in reverse,
giving 48 timings per layout per build. Host contention was high throughout.

| Build | Gallery median / p95, ms | Single median / p95, ms |
| --- | ---: | ---: |
| Before the redesign, 41257cd | 288.26 / 371.18 | 268.16 / 355.74 |
| Previously installed, 53521ea | 183.55 / 489.41 | 154.76 / 201.69 |
| Reused image display | 47.59 / 68.11 | 52.24 / 67.64 |

After activation, the same six-process comparison ran against the installed
executable as contention eased. Compare builds within the same run.

| Build | Gallery median / p95, ms | Single median / p95, ms |
| --- | ---: | ---: |
| Before the redesign, 41257cd | 184.67 / 302.45 | 144.06 / 205.08 |
| Previous installation, 53521ea | 95.81 / 138.38 | 72.73 / 94.96 |
| Installed, 80c28f1 | 32.66 / 35.66 | 32.68 / 34.07 |

With 40 entries and 1,536 × 1,536 PNGs, one forward and reverse pass of
eight steps each measured 189.75 → 36.09 ms median in Gallery and
218.29 → 70.10 ms in Single against 53521ea before activation.

The Gallery (11), Projects (18), focused image and persistence (10),
registration optimization (4), platform contract (7) and rebuild activation
(5) cases passed along with desktop startup, forwarding and restoration.
The first checks caught an optional thumbnail field written by a read and a
Gallery selection scrolled above the sidebar during initial sizing. Both
regressions passed after the fixes.

Under heavy CPU contention, one capture and five Overview cases involving
background models timed out. A retry also lost a grid request, and the
previous installation reproduced the initial OBJ thumbnail timeout. As load
eased the installed build passed all 38 Overview cases together in 102.20 s
and all 11 Gallery cases together in 17.56 s. After two initial Wayland
timeouts the installed build passed the comparison picker, return from native
layouts and image/model/material checks together in 51.81 s. All runs used
the normal deadlines.

For Overview, `tools/profile_navigation.py` switched projects in a library
of 2,700 distinct files. Across two passes with four warmups and 12 timed
requests per build per pass, the median request fell from 80.80 to 44.61 ms.
The second pass reversed the order of the two builds.
This measures the layout response separately from key-to-image timing.

The main checkout rebuilt the desktop executable and all requested modules.
Backend checks, desktop startup, five activation cases and the launcher
check passed. The service stayed hidden across activation. The running
executable matched the installed file, and the ordered IDs, project contents,
selection, layout, filters, preferences and notifications matched the
pre-activation readback.

## Platform profiles and navigation · December 20, 2026

Measured Release builds against 4300d6a on Linux x86_64 with Qt 6.12.1 and an
NVIDIA GeForce RTX 2080 Ti in a private 1280 × 850 Gamescope session.
`tools/profile_navigation.py` switches Overview between two nine-file projects
in a library of 300 projects and 2,700 entries. Each process takes four warmups
and 16 timed layout requests. The checks read back the selected project,
visible count, registration count, active views and file subscriptions. Hiding
must release every subscription. The readback itself is outside the timing.

| Fixture | Observations per build | Median request, ms | p95 request, ms | Median reconcile, ms |
| --- | ---: | ---: | ---: | ---: |
| Distinct files | 48 | 57.53 → 34.18 | 82.40 → 56.28 | 27.84 → 9.03 |
| Shared file | 32 | 64.94 → 21.75 | 77.28 → 29.92 | 38.86 → 8.82 |

The distinct-file registry shrank from 1,164,442 to 579,066 bytes. Every
measured switch reused unchanged entry bytes. A separate, busier run measured
91.15 → 42.76 ms and 87.67 → 31.24 ms median request time respectively.
Repeating the same alternating runs on the installed 53521ea build gave
68.76 → 49.84 ms for distinct files and 48.85 → 17.75 ms for the shared
file. Their p95 times were 105.24 → 64.15 ms and 64.11 → 22.43 ms. Registry
sizes matched the earlier measurements. The five rebuild and activation cases
passed. The updated service resumed hidden with identical registrations,
project order, layout, selection, theme and notifications. It had zero active
previews and no file or directory watches.
The numbers apply to this local fixture. They exclude first launch, an
uncached asset decode and time from dispatch to physical screen presentation.

The full Linux build and Clang core build passed startup, Unicode filenames,
atomic replacement, delete/recreate, single-instance forwarding, theme-only
save reuse, additional file registration and restart. Core rejected new
unsupported content and retained an unavailable saved 3D entry. Four portable
component tests, seven platform checks, CLI syntax, CI workflow parsing and
public hygiene passed. The renderer compatibility (4), crash logging (12),
project (18), gallery (9), notification (11), file (10), Overview (38),
optimization (29) and content thumbnail (3) suites passed. Project grid,
compact layout, thumbnail queue, Overview dispatch, cache and waveform checks
also passed. The first combined Wayland run hit its 180-second compositor
deadline. All seven cases passed in three isolated groups of three, two and
two, including native overlay composition, file copy, inspection, media and
returning to Overview. A fresh combined run with the installed application
passed in 147.83 seconds. After optimizing the test PNG decoder, all seven
passed together in 79.20 seconds under the same 180-second limit.

The new decoder returned byte-identical RGB on 60 generated RGB/RGBA images
and all 41 actual Wayland captures. Total decode time for the 41 captures
fell from 113.69 to 27.52 seconds. This measures the test harness only.
Six focused checks passed, covering PNG reconstruction and invalid inputs,
fixture identity, visibility, idle rendering, color and overlapping cuts.

The first full GPU run found a 22-pixel viewport shift during save errors,
a single-column 420-pixel comparison picker, a stale backdrop color assertion
and an outdated size expectation after compact saves. The last failure left
the private fixture removing entries one at a time. Stopping that fixture
interrupted two following cases. The test now cleans up in bulk, restores a
legacy registry over 40 MiB and verifies the smaller rewrite plus all 5,120
registrations after restart. The six focused cases and then all 63 GPU tests
passed. A capture confirmed the error stays above the zoom controls.

The host touch target passed at 100%, 125%, 150% and 200% display scale.
The test exercises a pinch, a pan, navigation at fit, rapid replacements,
hide and resume, invalid and oversized inputs, retention limits and palette
changes. Inspected light and dark captures in portrait and landscape. A
200% test originally injected a gesture below the virtual display. The test
now uses visible coordinates and runs at both 100% and 200% in CTest.
Switching rapidly keeps the previous preview, filename and position together
until replacement. Hiding during the handoff also passed beyond the 120 ms
loading delay. Updated captures matched the previous settled views.

Linux CMake fixtures generated the Mac deployment script with automatic Qt
plugin discovery both enabled and disabled. Simulated `otool` output resolved
versioned, relative and space-containing MD4C paths and rejected a different
library. These checks did not execute Apple's binary tools. A fresh Clang
core build passed the isolated desktop test. After the packaging edits, the
desktop backend check, compact view, 11 notification cases and the Wayland
comparison picker also passed.

Windows, macOS and device SDKs were unavailable on this host. The native CI
jobs and phone checks in [the platform guide](../docs/platforms.md) remain
unverified here. No release artifacts were signed or published.

## Menus and stable project controls · December 20, 2026

Checked the Release build in private Gamescope and KWin sessions. The native
notification (11), theme (3), project (18), gallery (9), compact layout and
project grid checks passed, including Home/End, dismissal and reopening,
long titles, picker geometry and F10 focus routing. Examined light and dark
captures of the empty, populated and scrolled panel, nested menus, project
filters, density and member pickers, including a 460 px window.

At a 1,180 px window width, the layout buttons and bell previously moved
24 px as the notification count changed through 0, 1, 9 and 10. Search width
changed 18 px. Switching long and short project filters moved the filter
149 px and switching members moved the picker 184 px. The same sequence
after reserving space and sizing controls from their containers measured
0 px on all five checks. The compact 796 px case kept the bell, search width,
filter and picker stable with the direct layout buttons collapsed.

A visible Library with 2,700 file previews in 300 projects alternated two
nine-result filters. Each switch checked the filter, item count and zero
active full previews. Compared the new menu build before and after the
navigation optimizations, with three interleaved Release sessions per build,
four warmups and twelve measured switches per session. Across 36 samples
per build, median navigation time fell from 63.16 to 18.83 ms and median
total reconciliation from 99.72 to 49.95 ms. The host was busy. These
are service timings for this fixture. Display latency and frame rate were unmeasured.

## Library, controls and media · December 20, 2026

The native Release build passed `--check-backends`. Private Gamescope
sessions used an NVIDIA GeForce RTX 2080 Ti with a separate registry and
cache. X11 input used `ASSET_PREVIEW_TEST_XKB=1` on the headless display.
KWin sessions exercised native Wayland surfaces, popups and screenshots.

The GPU suites passed for Overview (38), Gallery (9), Projects (17), files (10),
notifications (10), selection (2), themes (3) and Wayland (7). The native
theme run covers the hardware case excluded from the offscreen theme run.
Compact layout, project grid, async loading, inspection panel, preview cache,
thumbnail queue, Overview dispatch, video controls and audio waveform checks
passed. Focused native checks covered audio/video playback, seeking, hover
and shortcut routing, two animation transport cases, thumbnail refinement
and restoring an inspection draft across a restart. The selection capture
test needed a fresh output directory on rerun.

Breeze and Fusion each passed 109 retained repaints at 100%, 125%, 150%
and 200%. The Wayland paint run checked three compositor frames at each
style and scale. The Wayland comparison test now flushes keyboard events
within the input helper that owns the private display. Project selection
checks follow the actual header position and cover both ends of a scrolling
Gallery.

At 125% scale the installed viewer and the development build both hid
newly native project panes. Restoring visible panes at attachment let 3D and
paused video render before returning to raster Overview. One development
run crashed during the mixed-media startup. Its log is retained locally.
The crash did not recur during a repeat of the transition test, six fresh
process runs or the subsequent complete Wayland suite. Its cause remains
unconfirmed.

An isolated library of 2,767 registrations exercised 63 root projects and
298 groups. Ctrl+K found a collapsed child and an individual preview.
Escape restored the top-level view. The native Wayland check switched the
menu bar with Ctrl+M and opened the selected Ctrl+K result with Enter.
A separate restart retained the keyboard-adjusted thumbnail size and pinned
menu. Visual review used film stills in both palettes, narrow and wide windows,
image controls, Markdown, audio and the keyboard switcher.

## Desktop themes and controls · December 20, 2026

A private Gamescope display used an NVIDIA GeForce RTX 2080 Ti. The final
runs of `theme-gpu` (3 tests), `overview-gpu` (34), `gallery-gpu` (9),
`files-gpu` (10), `notifications-gpu` (10) and `selection-gpu` (2) passed.
The harness used `ASSET_PREVIEW_TEST_XKB=1` to preserve modifier state on
this headless display. The hardware theme run covered the native menu and
model lifecycle case skipped by the offscreen `theme` run.

`overview-paint` compared 109 retained paints to full paints at each of
100%, 125%, 150% and 200% under both Fusion and Breeze. All matched.
`compact-gpu` retained the sidebar split at widths from 700 to 1920 px
and across a restart. `overview-dispatch`, `project-grid-gpu`, `inspection-panel`,
`video-controls` and `async-loading-gpu` passed, including the checker boundary
and solid matte outside a panned image.

Visual checks used an isolated registry with film stills. They covered
grouped and flat Overview, Gallery, narrow grids, Markdown and audio controls
across the two palettes. The release build passed `--check-backends`.

## Large collection thumbnail CPU · December 16, 2026

A private Qt offscreen service opened flat Overview with a clean cache, hid
for 400 ms and reopened. Each run used 584 distinct 160×100 PNGs followed by
16 Markdown files. All 20 visible tiles were ready and no ordinary preview
was active at each measurement endpoint.

| Phase | Prior build | Bounded warming (5deca0b) |
| --- | --- | --- |
| First show | 584 decodes, 16 children, 7.96 CPU seconds | 24 decodes, no children, 0.30 CPU seconds |
| Reopen, additional work | 167 decodes, 16 children, 5.93 CPU seconds | No decodes or children, 0.07 CPU seconds |

CPU sums server and reaped child time from show to a settled queue, including
the cost of serving status requests. One run per build under variable load
establishes the work avoided for this viewport. A repeat on the installed
build yielded the same work counts and 0.20 / 0.05 CPU seconds. Distant
tiles may now need work when reached. These figures measure neither first
paint latency nor a general desktop speedup.

`tools/test.sh overview-dispatch` covers the 600-entry scroll, return and
shrink case alongside 300-entry eager warming. The thumbnail queue, offscreen
Overview and content thumbnail checks passed. Under headless Gamescope on
the NVIDIA GeForce RTX 2080 Ti, the serial model/material thumbnail and
background OBJ manifest checks passed, including child cancellation, reuse
and dependency changes.

## Show Textures · December 3, 2026

On the RTX 2080 Ti under headless Gamescope, an 8 MiB textured GLB took a
median of 1,067 ms to hide textures and 1,193 ms to restore them in the prior
workstation build. The updated build took 11.6 ms and 11.4 ms, respectively.
Each build switched six times in each direction. Timing starts at the settings
request and ends at the next reported native frame. Both texture modes matched
pixel for pixel between builds, and the updated scene stayed at one load.

The native Wayland compositor showed both modes and restored the original
pixels and camera. Focused GPU checks passed for the Options menu, rapid
toggles on a paused skin, the Fast GLB quality, a textured OBJ, 4 View, material
shading and last-good replacement. The texture-preview component check and the
F3D4 build with the optional native adapter disabled also passed. Packaged
F3D 3.5 was outside this run.

The normal build activation restored the running Wayland viewer with its
selection, Overview layout and all 135 registrations. Raw measurements are
under `.local/texture-toggle/`.

## Automatic image pairing · December 3, 2026

`files-gpu` passed the file component checks and all 10 service tests on the
RTX 2080 Ti. The service tests cover image header detection with an unexpected
suffix, text comparisons, invalid image input, atomic save failure, reconnect,
restart recovery, Overview thumbnails and the T shortcut. `projects-gpu` passed
all 13 service tests, including registration and registry rollback.

A private copy of the saved registry recovered all six linked image pairs.
Headless Overview generated all 12 before/after thumbnails from the actual
sources. The saved registry lists those six pairs as linked image previews
under their original project group.

## Undo Close · December 3, 2026

The headless native Gallery check clicked the Overview section X and restored
all 37 previews with one Ctrl+Shift+T. The native multiselect check restored a
checked batch in one action. Functional checks covered single-preview settings,
registry save failure and retry, re-registration, project hierarchy and order.
The capacity check restored all 512 registrations in one undo. All 13 project
checks passed in headless Gamescope.

The running viewer loaded 138 recovered project registrations from
the saved preview list and recent registrations. All recovery source files
existed and the viewer retained every registration open at the restart.

## Agent sidebar · December 3, 2026

A disposable agy 1.5.22 terminal published a text file through the normal
Preview CLI. The sidebar selected its exact conversation, displayed the native
transcript and delivered a typed message to that session. The matching receipt
cleared the draft and the same conversation produced the requested model reply.
The original terminal process remained alive after Preview exited.

On the activated build, the headless Gamescope agy check passed on the RTX
2080 Ti. It covers late and replaced transcripts, switching between two
publishers, pinned selection, draft retention, explicit Send and a stale port.
The Codex Konsole PTY regression passed, including remote resume arguments and
active and parked client reconnects. All three CLI origin checks, the focused
native origin-replacement check and all seven agent notification checks passed.
Activation restored the visible workstation viewer with all 386 registrations.

## Viewed status and the Overview filter — December 2, 2026

The functional check covered legacy entries, Overview thumbnail warming,
visible grid and Gallery loads, hidden Single selection, a late output,
registry-save rollback, reopen, restart and re-registering an ID. The
Overview functional suite passed 18 checks and skipped its 14 GPU cases.
The Gallery functional suite passed four checks and skipped five GPU cases.
The close-many fixture now tests the documented 512-ID request limit.

Headless Gamescope checks covered the checkbox, diamond, filtered count
and empty state. Mouse and keyboard both opened previews in Single and
returning to Overview removed those items from the filtered list. Search
and project filters combined with the setting. Gallery showed every tile
while the setting was active. Captures covered dark at 1000 px and light
at 520 px. The native search and Escape checks also passed. Escape verified
model and video status using the RTX 2080 Ti. Its parallel run timed out
waiting for thumbnails to settle, and the isolated rerun passed.

Release backend preflight and managed activation passed. The workstation's
Wayland viewer restored the same visible Single selection and all 418
registrations. The open preview reported viewed after loading.

The follow-up uses **New** and **Seen** in tile tooltips. The native Overview
check passed again and the capture showed **New only**, “0 new” and
“No new previews.” Managed activation restored the session and saved status.

## Compact exploded layout — December 3, 2026

Matched 100% captures of an instrument assembly reproduced 1,134 overlapping
silhouette samples with the previous layout. The updated view separated the
three overlapping indicators with fewer than eight overlapping samples under
the same camera. Reassemble reproduced the original pixels.

Four focused inspection GPU checks passed on the NVIDIA GeForce RTX 2080 Ti.
They covered the compact layout, pickable source identities, overlapping cut
faces and restart state. Native Wayland passed compositor checks for Explode,
Reassemble and Cuts. The inspection panel and eight functional checks passed.
The functional lane skipped 23 GPU or optional cases, and the remaining
inspection GPU cases outside the focused set were skipped.

Release build and backend preflight passed. Activation restored the visible
Wayland viewer with the same selection, layout and 239 registrations. The
running executable and installed inspection adapter match the activated build.

## Part colors and picture sizing — December 3, 2026

Matched captures of the reported model show muted surfaces and an olive slide
stop against the slate-blue lower frame. A synthetic fixture separately checks
swatch and rendered contrast for a small detail laid over a larger surface.

Seven focused inspection GPU checks passed in headless Gamescope on the NVIDIA
GeForce RTX 2080 Ti. The final resize rerun verified drag in both directions,
anchoring, independent pages, fitting to a narrower window, restoring the
chosen size, and removing and reopening the last picture. Native Wayland
also passed the pointer resize and compositor pixel checks above the animated
model. Eight functional inspection checks passed. The functional lane skipped
22 GPU or optional cases, and the remaining inspection GPU cases outside the
focused set were skipped.

The Release build and backend preflight passed. Activation restored a visible
Wayland viewer, retained all 232 registrations sampled before the restart and
reported 238 afterward. The running executable matches the activated build.

## Animated cuts, part pictures and slow playback — December 2, 2026

On the RTX 2080 Ti, a textured GLB with a two-joint skin and omitted inverse
bind matrices rendered both with and without its maps. A fractional seek moved
its section fill and pick target with the skin. The selected part reported 12
triangles, one UV set and four map channels. Native input opened two pictures
and changed one without changing the other. The same test restored a saved
surface anchor and clip time, verified slow playback and paused settling, and
switched to ordinary Preview and back at the same time. The GLB hash stayed exact.

Three ordinary animation checks passed, covering schema and persisted settings,
interpolation across glTF STEP keys, 0.001× elapsed playback, and rendered skin,
node and morph poses. Static closed sections, overlapping fills and inspection
restart also passed. The functional inspection lane passed eight checks and
skipped its 21 GPU or optional real-model cases. All 17 review-document checks,
the inspection-panel check and the transport layout check passed.

At 820 × 700, the actual Wayland compositor showed both the UV picture and
the animation transport. The initial native overlay hid the transport behind
the render surface. Reserving a raster strip below the viewport passed the
compositor pixel check and the existing Parts/Cuts compositor test.
The Release build passed backend preflight and activation restored the running
Wayland viewer's open inspection session, including its camera and cuts.

## Overlapping cut fills — December 2, 2026

Matched synthetic GLB captures reproduced competing cut fills in headless
Gamescope on the NVIDIA GeForce RTX 2080 Ti. The later cap owned 14,505 of
60,554 shared perspective pixels before the change and all 60,554 afterward.
It also owned all 55,065 shared pixels in the orthographic view with explosion
enabled. Clicks selected the visible cap, hiding it exposed the other part,
and a nearer original surface still occluded the fill and accepted a source
anchor. The fixture GLB retained its exact hash.

Seven focused GPU inspection checks passed, covering overlapping caps, multiple
cuts, cavities, mirrored parts, open meshes, display controls and restart.
The functional lane passed eight checks and skipped its 20 GPU or optional
real-model cases. Release build and backend preflight passed. Activation
restored the active Wayland session, including its camera, cuts, display and
selection. The native Wayland Parts/Cuts compositor check passed on retry. Its
first run completed the pixel assertions and hit a temporary state-directory
cleanup race. Visual verification used the synthetic fixture.

## Agent preview notifications — November 28, 2026

All seven `tools/test.sh notifications-gpu` cases passed on the installed viewer in
headless Gamescope. The OpenGL renderer was the NVIDIA GeForce RTX 2080 Ti.
The checks covered CLI and direct-socket agent identification, hidden delivery,
batch validation, the 64-target limit, repeats, inspection and comparison requests,
and preserving named and Ungrouped project panes. Real mouse and keyboard input
confirmed that a mid-menu arrival kept the clicked destination stable and an
Overview search kept its keyboard focus. Dismissal retained the registered files.
Turning protection off restored direct opening after restart. A managed restart
kept the visible gallery, filter, selection, pending notification and preference.

The build passed backend preflight and activated on the workstation. The running
executable and enabled preference were checked directly. Native KDE Wayland
original-file clipboard, Dolphin reveal, Codex origin metadata, live-view
reconnect and native Konsole terminal regression checks passed. All 12 native
project integration checks passed, including project-pane keyboard navigation.

## Original file actions — November 28, 2026

`WaylandIntegration.test_copy_original_file` passed on the native KDE Wayland
test desktop. A separate clipboard client received each original PNG, MP4 and GLB
file URL from the File menu while Overview had zero active previews.
`FilesIntegration.test_original_file_dolphin_target` passed with a recording
Dolphin launcher. Right-clicking each thumbnail preserved the selection and
passed the clicked file as a single encoded URL to `dolphin --select`.
The File menu targeted the selected preview.

In an isolated KDE session, Dolphin highlighted the requested PNG among two
files. Pasting into a second folder preserved its filename and exact bytes.
The KDE URI list was necessary for this check with the document portal
unavailable. The headless Gamescope X server replaced URL clipboard data with
plain text, including in a standalone Qt control. The clipboard check runs
inside KWin.

## Overview search — November 27, 2026

The native Overview search check exercised case-insensitive multiword matching,
label and ID ranking, nested project names, grouping and project filters. A
background registration appeared in the active query while typing retained
focus. Enter, Tab, arrow keys, Ctrl+F, Escape, empty results and Shift-selection
all followed the displayed matches.

Headless Gamescope checks on the NVIDIA GeForce RTX 2080 Ti covered the existing
Overview keyboard, multiselect and Escape paths, including wide and narrow
captures. The Gallery and Projects GPU suites, the file-view Ctrl+F focus check
and the thumbnail dispatch fixture also passed.

The December 3 regression reproduced a lost project filter on Escape in the
previous build. Four native checks passed on the RTX 2080 Ti after the fix.
They covered mouse and keyboard openings, query and focus restoration,
scrolling, the project and New only filters, and fullscreen Escape. Overview
and Gallery functional suites passed 18 and four cases, with 15 and five GPU
cases skipped in those runs. All five activation checks passed. Managed
activation restored the workstation session with all 184 registrations.

## Large selection images — December 3, 2026

The Release build, backend checks, native selection fixture and both service
integration cases passed. Gamescope used the NVIDIA GeForce RTX 2080 Ti.
The fixture exercised compact and large cards, horizontal navigation in a
narrow view, separate interactive model access and choice preservation when
changing the image size.

The 47-option Freight cargo checklist was checked at 1760 × 980 and 620 × 900.
The installed hinge comparison was inspected at desktop size. A private viewer
saved an accept and a deny from those cards and recovered both after reload.
Managed activation restored the running Wayland viewer and its registrations,
including the Freight cargo checklist notification. The actual checklist was
registered with all 47 choices undecided.

## Selection model thumbnails — November 27, 2026

- The Release build and `git diff --check` passed. `tools/test.sh selection-gpu`
  passed in headless Gamescope on NVIDIA GeForce RTX 2080 Ti. It covered lone
  variant width and preview height, compact siblings, inline image and model
  coexistence, real thumbnail rendering, model arrival and replacement, and
  hidden/reopened views. Model thumbnails left the ordinary registry untouched.
- `tools/test.sh preview-cache` and `tools/test.sh thumbnail-queue` passed. The
  queue fixture now keeps the model child pending until the foreground images
  finish. A fixed 500 ms delay failed the concurrency assertion under load.
- The initial cold offscreen capture of the full review timed out at 85 seconds.
  The live Wayland viewer then rendered all nine current GLBs on the NVIDIA GPU
  and reported all nine ready and undecided. Headless captures used isolated
  copies of those derivatives to verify the nine-model batch and a search result
  expanded from 254 to 704 pixels wide at a 1900×1040 viewport.

## November source update

- A fresh Release build from a Git archive passed on the NVIDIA GeForce RTX
  2080 Ti host. The source checks covered the paired-image shortcut and saved
  registry migration, Gallery, file previews, selection, Wayland, backend
  compatibility, packaged entry points and rebuild activation. The activation
  fixture expects the staged executable and modules from the build wrapper.
- Native NVIDIA Gamescope checks covered Gallery and project hierarchy, file and
  video thumbnails, preview navigation and native input, image and model
  publication, animation and video playback, and selection. Repeated hide/reopen
  and failed replacements preserved the expected view state and last good content.
- Rendered Markdown checks covered source parity, search and zoom, local images,
  external resource rejection and bounded image decoding. File and diff previews
  also passed native interaction and reload checks.
- Selection checks covered inline raster and model actions, variant rows and
  scrolling, preserving decisions across presentation changes, stale and corrupt
  results, and live reload.
- Native Wayland checks covered fractional-scale compositor output, rendering and
  mixed-grid media. Native F3D/VTK checks covered static GLB/glTF parts and cuts,
  original data preservation and reload. The optional real-model inspection
  test was skipped in the final focused inspection suite.
- Older 0.0.2 packages have their own [release validation](releases/0.0.2/validation.json).
  The November source update has no corresponding downloadable package.

## Hover targeting — October 14, 2026

The release build and `git diff --check` pass. The final functional lane passes
24 tests with 13 hardware skips; all 37 hardware tests pass. Native mouse input
targets 3D, image and video shortcuts without a click, including overlays,
camera presets, reload, fit, screenshots, close/reopen and video playback keys.
Open menus and ongoing drags retain their target. Explicit keyboard/CLI selection
survives reflow beneath a stationary mouse; subsequent movement resumes hover.
Failed hover saves preserve the old target and existing loaded views.

Matched 540×380, 1000×720 and 1600×1000 window captures show identical card-title
styling across targets, with no selected tint/border change. Mixed grids and
comparison use NVIDIA GeForce RTX 2080 Ti/PCIe/SSE2 inside Gamescope headless.
The [hover review](ui/hover-review.md) records scope, checks and remaining limits.
The shortcut's checkout build was redeployed with a graceful restart, preserving
all six registrations, selection, layout, comparison state and preferences.

## Desktop controls — October 14, 2026

The host release build and `git diff --check` pass. `tools/test.sh functional`
passes 24 tests with 12 hardware skips; `tools/test.sh gpu` passes all 36 tests.
Final-build focused reruns pass native menu interaction, active-card selection,
image-view persistence, Ctrl+W/Ctrl+Shift+T, screenshot saving and clipboard image
retrieval by a second Qt process, and bidirectional comparison camera sync.
Regression coverage includes video mute after navigation, paused/live playback,
model camera reload/restart preservation, and visible-only resource ownership.
The final focal-point correction passes all 36 hardware tests again: off-center
3D wheel zoom and orbit retain the panned focal point in perspective and
orthographic projections, with horizon lock both on and off. Linked comparison
zoom preserves both focal points; image wheel zoom still anchors at the pointer.
The video grid fixture explicitly requests playback instead of assuming a
remembered paused preference will be absent.

Gamescope headless visual scenes report NVIDIA GeForce RTX 2080 Ti/PCIe/SSE2.
Matched before/after checks cover normal and small grids; additional checks cover
540×380, 1000×720 and 1600×1000 windows, compact 3×3/4×4 grids, comparison,
empty/waiting states, and native File/View/card popups. Desktop-native Breeze Dark
and the default Qt style were inspected. Captures stay in task-local `/tmp` proof
folders; generated screenshot fixtures are removed from the repo's `captures/`.
No distribution artifacts were rebuilt or published for this local UI change.
The desktop shortcut's checkout build was redeployed with a graceful service
restart; the saved registry, selection, layout and preferences were retained.

## Original verification

Release build on the owning CachyOS workstation, Qt 6.11.2 and F3D 3.5.0.
Automated visuals stayed inside Gamescope's headless backend. The loaded view
reported **NVIDIA GeForce RTX 2080 Ti/PCIe/SSE2**, using Qt `xcb` through XWayland.

Functional lane: 18 tests, 14 passed and 4 hardware-only skips.
Hardware lane: all 18 passed. Coverage includes concurrent startup, private
socket, inert registration, visible-only paging, atomic replacement, missing files
and directories, failed-save recovery, generator coalescing and descendant
cancellation, timeouts, persistence, read-only completion, corrupt-state preservation,
OBJ/MTL/material-map refresh, keyboard navigation, native model orbit, idle paint
counts and saved intermediate outputs during a running generator.
New checks include larger-grid paging/persistence, compact status visibility,
zero horizon roll and pitch limits through native mouse input, Z-up, native
overlay menu clicks, and texture/clay appearance restoration without moving the
camera. The [UI review](ui/review.md) records matched captures and exact commands.
The [video verification](video/verification.md) covers libmpv playback/decoding,
pause/seek, file refresh/recovery, concurrent grid videos and off-page release.

The fish function/completions and managed desktop entry are installed. Normal fish
autoload resolves `asset-preview`; layout completion returns `single` and `grid`.
The desktop entry passes `desktop-file-validate` and KDE's application cache was
refreshed. The updated real desktop service reports `platform=xcb`. Its already
open window was gracefully closed to save geometry, then reopened with the
video-capable build; eight registrations, selection and layout were retained.
Automated scenes stayed offscreen.

## Measured resources

Current [raw measurements](profile/performance.json) use one fresh process and the
same sequence of settled states. Each sample measures a 1.5-second idle interval
after a short settling period; `/proc` CPU ticks and view paint counters are sampled
without enabling a render loop. RSS/PSS are process memory, not dedicated GPU memory.
PSS apportions shared pages and depends on other running processes.

| State | Active | RSS MiB | PSS MiB | Idle CPU seconds | Additional paints |
|---|---:|---:|---:|---:|---:|
| Fresh background | 0 | 48.1 | 14.9 | 0 | 0 |
| 256px image | 1 | 66.1 | 22.4 | 0 | 0 |
| Textured sugar-cube GLB | 1 | 457.4 | 341.6 | 0 | 0 |
| Walnut material, three 2048px maps | 1 | 461.7 | 345.9 | 0 | 0 |
| Four-card grid | 4 | 538.8 | 421.0 | 0 | 0 |
| Hidden after using 3D | 0 | 366.8 | 249.4 | 0 | 0 |

The lazy backend keeps F3D/VTK out of fresh background and image-only sessions.
3D loading brings substantial library and GPU-driver memory. Hiding destroys all
engines/images/generators and trims free heap pages, but retains the backend and
driver caches. Stop/restart returns to the fresh-process baseline. These short
idle measurements establish event-driven behavior; they are not a benchmark of
large imports, interactive frame times, or every supported scene format.
These samples use the new default studio lighting and current overlay layout.
Nine/sixteen active complex 3D scenes have not been benchmarked; opting into
larger grids raises the active-resource limit rather than making scenes cheaper.

Visuals: [four-card grid](profile/grid.png), [textured model](profile/model.png),
[baked sphere](profile/material.png), [image](profile/image.png).
The separate [hardware test snapshot](gpu/hardware.json) records renderer identity
and map reload counts; its temporary fixture paths have been cleaned up.

Replay the real-asset measurement from the checkout:

```sh
./tools/offscreen.sh python tools/profile.py \
  --model ../material-atlas/assets/models/sugar_cube/sugar_cube_textured.glb \
  --albedo ../material-atlas/assets/materials/smoked_walnut_albedo.png \
  --normal ../material-atlas/assets/materials/smoked_walnut_normal.png \
  --orm ../material-atlas/assets/materials/smoked_walnut_orm.png \
  --output evidence/profile
```

## Current boundaries

Native Wayland embedding failed the 3D check (daemon exited while creating the
embedded view). The supported launcher defaults to `xcb`/XWayland; explicit Qt
platform overrides remain caller-owned. No native Wayland support is claimed.

F3D previews exported assets and baked maps. Godot shaders and Material Maker graphs
require their owning exporter/baker or a finite PNG capture command. The inspected
material appearance is not evidence of an exact Godot shader match. Imported scenes
can block the GUI during loading and have no guaranteed resident-memory ceiling.
The agent skill is now versioned in `skills/asset-preview/`; the maintained connection contract is in
[agent-flow.md](../docs/agent-flow.md) and [protocol.md](../docs/protocol.md).
