# Preview presentation by type

Source ownership: `src/preview_presentation.h`, `src/preview_combo.h`, `src/chrome.h`, `src/theme.h`, card/menu routes in
`src/service.cpp` and each native view. Add a row when introducing a kind or a
distinct content mode. This is the inventory of visible information and controls.

Auto follows the desktop palette. Dark uses a slate canvas, layered blue-gray
surfaces and pale blue focus. Light uses a cool gray window, white cards and
cobalt focus. The window menu bar, status bar, toolbars and popups use Qt palette
roles. Open uses the primary accent. Close actions use rose on hover.
New items have an amber dot. The selection outline identifies the active card,
while the check in the caption marks a file for batch actions.

Toolbars use scalable line icons. Navigation and filter controls have 30–32 px
targets. A filter accepts clicks anywhere inside its outline. Reference and
Agent collapse to icons below 920 px, followed by Open below 660 px. Tooltips,
accessible names and keyboard routes remain available. The layout selector
shows the same glyph on its face and in its popup.
On wide windows, navigation and a preview picker up to 320 logical pixels wide
sit on the left. Spare width separates them from the right-aligned actions.
Search is capped at 330 px on the shared row and uses the full width when stacked.
The central widget measures the visible filters and search field on resize and
layout requests, stacking search when the remaining width is insufficient.
The Overview and Gallery pages stay mounted across same-page publications.
Preview overlays remain dark on both themes so their text
does not depend on the displayed asset.

The window owns the selected-preview picker, navigation, layout, Reference,
Agent, Open and Close actions. Card actions offer options, remove and selection.
Its leftmost toolbar button toggles the fully collapsible category/file explorer;
folder activation opens Gallery and file selection opens Single. See [Projects](projects.md).
The top-right notification button counts pending agent previews. Its menu lists newest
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
| Image (`image`) | Image, title, live/loading/error status | Fit, options, remove, select; pan/zoom. Anti-aliasing (checked = smooth), Automatic anti-aliasing and background in options. Automatic keeps raster sources up to 256 × 256 crisp. View > Compare With opens a searchable thumbnail/name grid; optional Sync pan / zoom for image pairs. [Images](images.md). |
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

- Dark window and canvas share one slate base. Raised surfaces are lighter
  than the canvas. Selection, text and tooltip contrast stay at least 4.5:1.
  Auto releases every forced palette role when selected.
- A selector opens without changing the active entry. The tick denotes the
  committed selection even while a different row is highlighted. Closing
  without activation preserves the selection and current layout.
- Selectors keep Qt keyboard navigation and a uniform row height. Show up
  to 14 rows before scrolling. Long labels elide in the middle.
- Resize redistributes space between navigation and actions. Only the search
  row stacks. Existing project membership, selection and scroll anchors survive.

The theme test checks palette and selector invariants. The Overview resize
fixture covers narrow and wide layouts with the same 21 registrations.
