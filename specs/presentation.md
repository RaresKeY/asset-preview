# Preview presentation by type

Source ownership: `src/library_rail.h`, `src/quick_switcher.h`, `src/preview_row.h`, `src/popup.h`, `src/preview_presentation.h`, `src/preview_combo.h`, `src/chrome.h`, `src/theme.h`, card/menu routes in
`src/service.cpp` and each native view. Add a row when introducing a kind or a
distinct content mode. This is the inventory of visible information and controls.

Auto follows the desktop palette. Dark pairs a charcoal canvas with warm orange
controls and Light uses white and porcelain surfaces with burnt orange accents.
Both use the same scalable line icons, focus rings and pressed states. A small
dot flags new items. The outline identifies the current preview. A check marks
the file for batch actions. Close controls turn rose on hover.

The app icon returns to grouped Overview across all projects. The next button
toggles the file explorer (Ctrl+B). Search occupies the main toolbar in Overview.
Other views use the space for navigation and the selected preview. Overview,
Gallery, Single and Projects have direct buttons on wide windows. The adjacent menu
contains every layout and becomes the sole layout control at small widths.
The notification button reserves space for two digits. Contextual actions
sit before the layout buttons so the trailing controls stay in place.
Overview and Projects skip populating the hidden selection picker. Returning
to a view with that picker synchronizes its entries and selection.
The action area includes notifications, Reference, Agent, selection actions
and Open. The application menu and F10 expose the native menus. Ctrl+M pins
the menu bar and saves that preference in `window.ini`.
Desktop toolbars use 6 px vertical insets, 4 px gaps and a single line of
controls around 30 px high. The image footer occupies 34 px at both small
and large card heights. Library shortcuts are 32 px tall and project rows
are 30 px tall. Touch layouts keep their own controls.
The transient status bar floats above the bottom controls. Errors and copy or save
feedback never consume layout space, change the fit transform or move the
toolbar. Long messages elide within the surface. The comparison picker keeps
two columns whenever both small tiles fit with their gutters. Controls over imagery retain a dark backing. Attached file and selection
controls follow the application palette.

Application, context and nested menus and combo lists share a translucent
rounded surface with an inset shadow. Qt still handles menu actions,
mnemonics, focus and scrolling. Picker widths and visible row counts adapt
to the window. Under an explicit Wayland Qt scale override, the combo anchor
uses the same scale as the popup surface. The pinned menu bar retains its text labels.
Menu actions add 5 px above and below the content. Keyboard shortcuts and
icons use Qt's native columns. Desktop pickers retain at least 32 px per row
and the layout list has a 160 px minimum width.

The Library sidebar appears in Overview when the workspace is at least 840 × 350,
outside fullscreen and with the file explorer closed. All previews resets the
filters. New and Incoming work within the current project. Counts for parent
projects include their groups. Libraries with more than 18 project and group
rows expand only the selected branch. Right-click a project to organize it.
Smaller windows move those filters to the content header. The Overview and
Gallery pages stay mounted across same-page publications.

Ctrl+K opens Jump to. A blank query starts with five recent previews, followed
by projects. Type words from labels, IDs, paths or displayed details to search.
Matches ignore case and rank exact labels before prefixes, other label hits
and metadata. The popup presents at most 80 results and reports the total.
Jump to and notifications share 46 px rows with a 44 × 32 thumbnail.
Jump to fits up to seven whole rows when opened. Typing or switching
filters keeps the popup and search field in place.
Tab cycles through All, Projects and Previews. Arrows navigate, Enter opens
and Escape cancels. Opening a project goes to its Overview. Opening a preview
uses the ordinary Single route. The popup reads resident thumbnails only.
The `presentation.library` diagnostics expose visible controls, project row
count, size step and popup visibility for native input tests.

The top-right notification button counts pending agent previews. Its panel
anchors below the bell, within the window. A scrollable list shows up to six
rows with resident thumbnails or project marks, titles and details. The
header and actions remain visible while scrolling. Arrows, Home and End navigate, Enter opens a row, A
opens all incoming previews and D dismisses the displayed notifications.
Escape closes the panel. The empty state has no batch actions.
`presentation.incoming_panel` reports the visible bounds, count, list,
scroll position and action geometry for input checks. The panel lists newest
first and holds the displayed order while open. Choosing a file opens it in Single.
Choosing a layout, comparison or inspection opens that view. **Open all incoming**
(also available as View > Incoming Previews) opens all pending incoming previews in
flat arrival order inside Gallery with **Incoming only** enabled, starting from the
first incoming preview so Left/Right arrows step through the queue in order without
collapsing notices underfoot. Dismiss all clears the displayed notices and keeps their
files registered; Ctrl+Shift+T or File > Undo Close restores dismissed notices (and
notices pruned by closing previews or Close All) in their original order. Settings →
Keep my view when agents send previews is checked by default.

Every preview kind offers **Copy Original File** and **Open in Dolphin** in
the File menu and preview options. Right-clicking an Overview or Gallery
thumbnail or a file in the folder explorer offers both actions for that file.
Fit belongs to content with spatial framing; Reset camera belongs to 3D. These
capabilities share one policy in `preview_presentation.h` across card buttons,
the View menu and context menus.

| Type / mode | Content and information shown | Controls and conditional details |
|---|---|---|
| Selection (`selection`) | Sectioned selectable Markdown proposals and stable decision counts | Batch / One at a time, search, answer filter, large square green check/red X, Clear choice; saved separate results with changed-content invalidation. No Fit or duplicate title overlay. [Selection](selection.md). |
| Image (`image`) | Image, title or format and dimensions, live/loading/error status | Fit, options, remove, selection, pan and zoom. Anti-aliasing (checked = smooth), Automatic anti-aliasing and background in options. Automatic keeps raster sources up to 256 × 256 crisp. View > Compare With opens a searchable thumbnail/name grid; optional Sync pan / zoom for image pairs. [Images](images.md). |
| Model (`model`) | Exported geometry, title, status, enabled triangle count | Fit, Reset, options, remove, select; orbit/pan/zoom. Camera, projection, materials/textures, edges, grid/axes, lighting and texture detail in menus. [Models](models.md). |
| Scene / modular assembly (`model`) | Complete authoritative export and model information above | Model controls; companion registrations can show owner-generated part/fit proof views. These are content uses of `model`. [Scenes](scenes.md), [modular assets](modular.md). |
| Animation / rig (`model`) | Model information, available clips, timeline and position | Model controls plus clip, play/pause, loop, speed, seek, exact time entry and stepped playback. Transport appears only when clips exist. [Animations](animations.md). |
| Material sample (`material`) | Baked maps on a sample or supplied host, title/status/count | Fit, Reset, options, remove, select; camera controls. Sample shape, fallback roughness/metallic and display settings in menus. [Materials](materials.md). |
| Material graph (`graph`) | Recipe graph, title/status, node inspector and saved-map material preview | Fit, options, remove, select; graph zoom, node expansion, channel/target selectors. Selected-node parameters in inspector. [Graphs](material-graphs.md). |
| Audio / music (`audio`) | Filename, status, energy-history bars, clip waveform and position/duration | Play/pause, seek, restart, mute, loop; options, remove, select. No Fit or Reset. Controls condense in small cards. [Audio](audio.md). |
| Video (`video`) | Frame, title/status and position/duration | Play/pause, seek, restart, mute, loop, fullscreen; options, remove, select. No Fit or Reset. Controls and healthy status hide after inactivity; busy/errors stay visible. [Video](video.md). |
| Markdown (`file`, Rendered) | Rendered document and bounded local images | Mode, find, options, remove, select. Ctrl+scroll or Ctrl++ / Ctrl+- zooms. No Fit, duplicate title badge or separate metadata row. Source mode enables Soft wrap. [Files](files.md). |
| Code / configuration / logs (`file`, Source) | Selectable source, line numbers and syntax colors | Mode, Soft wrap, find, options, remove, select. Wrap defaults on; Alt+Z toggles it. No Fit. [Files](files.md). |
| Comparison / patch (`file`, Inline / Side by side) | Changed-file navigation, original line numbers, green addition/red deletion counts, colored rows and changed substrings | Inline by default. Mode, Soft wrap, Full context, find and card actions. Previous/next change is available in the preview options menu. Wrap defaults on in both modes; Alt+Z toggles it without rebuilding document text. Paired rows align when wrapped. File list becomes a selector below 760 px; counts keep their colors in both. [Files](files.md). |
| 4 View (3D) (`model` / `material`) | Four joined panes: orbit, front, right and top, with camera labels | Preview Options > 4 View, Ctrl+Alt+Q; wheel zoom per pane, drag axis panes to pan. Shares one scene and the existing transport. [Models](models.md#4-view). |
| Mesh topology (`model`) | Source quad counts when available, alongside tessellated triangle counts | Edge topology: Quads / source faces or Triangulated faces; selecting enables edges. OBJ/PLY retain source polygons; GLB/glTF stays triangulated. [Models](models.md#source-quads-and-edge-topology). |
| Parts / Cuts workspace (`model`, inspection) | Geometry, camera, solid amber selection, optional per-part colors/explosion, filled sections and selected-part UV/map pictures | Preview/Parts/Cuts selector, Color each part, Explode/Reassemble, cut planes with Fill cut faces, visibility/selection and review controls. The UV/map inset has a resize grip, picture count controls and per-picture page navigation. Parts prioritizes component tools; Cuts focuses on sections. [Inspection](inspection.md). |

File previews use one attached compact toolbar. Below 900 px, search and context
move to a second compact row so document and action controls stay reachable.
The selected filename/counts appear there when space permits. Path, encoding,
line count and read-only details
stay in tooltips. Loading/building/waiting/errors appear in an attached status
row; healthy refresh status stays in the action area's tooltip and status data.
Other kinds retain their existing overlays, including title/path tooltips.

Narrow cards condense controls before reducing content width. Hidden/off-page
previews unload; presentation does not create players, render loops or generators.
See [preview lifecycle](preview.md) for shared ownership and interaction rules.

The Gallery window layout adds a compact left thumbnail grid beside the selected
ordinary preview, retaining the controls above. Project filtering/grouping and
the resizable divider belong to [Projects](projects.md#gallery).


## Interface laws

- Dark uses lighter surfaces above the charcoal canvas. Selection, text and tooltip contrast stay at least 4.5:1.
  Auto releases every forced palette role when selected.
- A selector opens without changing the active entry. The tick denotes the
  committed selection even while a different row is highlighted. Closing
  without activation preserves the selection and current layout.
- Selectors keep Qt keyboard navigation and a uniform row height. Show up
  to 14 rows before scrolling. Long labels elide in the middle.
- Resize redistributes space between navigation and actions. Filters follow
  the sidebar and Gallery strip. Existing project membership, selection and scroll anchors survive.

The theme test checks palette and selector invariants. The Overview resize
fixture covers narrow and wide layouts with the same 21 registrations.
