# Bounded preview cache and overview

[Projects](projects.md) owns persistent agent grouping, chosen current previews,
the interactive Projects grid and Overview grouping/filtering.
Its two-level project → group/gallery hierarchy reuses this same grid and queue;
parent headings add no previews, decoders, renderers or background ownership.

Owners: `src/preview_cache.*`, `src/preview_preload.*`, `src/overview_grid.*`, `src/thumbnail_queue.*`, `src/thumbnail_job.*`, cache/layout routes in
`src/service.*`, image reuse in `src/viewer.*`, waveform reuse in
`src/audio_view.cpp`. Verification: `tests/preview_cache.cpp`,
`tests/overview_integration.py` and existing lifecycle lanes.

`src/cache_diagnostics.*` owns bounded cache/reclamation telemetry. The optional
3D/media adapters report through the service-owned `CacheStore` interface.

`src/sha256.h` shares a resettable Qt SHA-256 context per calling thread for
source identities, thumbnail/preload identities and small-disk integrity checks.
This amortizes provider setup without retaining input byte arrays or memoizing
file identities. Each call still fingerprints the current filesystem and hashes the
complete original identity; cache filenames, checksums, quotas and invalidation
semantics are unchanged. Returned digests own their bytes independently of the
next reset. Worker threads never share mutable hash state.

## Navigation and file observation

Overview reuses the last thumbnail source list until file identity or inline
model paths change. Every switch still updates visible demand, readiness,
protected thumbnails and cancellation. The watcher pass deduplicates paths,
reuses the current Qt subscriptions and looks for the nearest existing parent
of a missing source. Stop at any filesystem root, including unavailable drive
roots. When every registered source and additional dependency has a file
subscription, a selection change can reuse the installed set after comparing
both current Qt subscription lists and the extra dependencies. Active file
stamps update on every pass. Registration changes, missing files, installation
failures and dropped subscriptions require a fresh reconciliation. Hidden
windows release subscriptions and pending return-target work. Windows reads
available physical memory at the existing pressure checkpoints, using the same
threshold as Linux. No additional polling runs.

## RAM

One service-owned LRU retains successfully displayed standalone image pixels,
eligible return-target image preloads and completed audio waveform envelopes
when views unload. Admission uses actual
payload bytes: 32 MiB each, 128 MiB total, 256 entries. Taking a payload transfers
ownership/accounting to the visible view. Active views, temporary decodes,
Qt/driver allocations and loaded libraries are outside this retained-payload
budget. Engines, players, full PCM and generators are never retained.
Large native image cache hits prepare their display copy on the ordinary bounded
image workers before UI publication; they do not decode again. Native hits with
at most 1 MiB of RGBA display pixels and raster hits transfer immediately. Source identity,
cancellation and framing follow [Images](images.md).

Queued departure captures obey the same hide/clear cancellation boundary as
background thumbnails. A later Show or reuse of a closed registration's ID cannot
revive an older capture. `tools/test.sh thumbnail-publication-gpu` holds native
worker captures across these transitions and checks both RAM and disk publication.

Keys include normalized path, device/inode/mode/size, nanosecond mtime/ctime and
algorithm version. Images recheck identity after decode and before retention;
waveforms also check duration. Sidecar-dependent/unsupported image readers bypass
reuse. Explicit Reload bypasses payload reuse. Failed/raced replacements cannot
cache previous pixels under a new identity. Existing scalar metadata caches keep
their own bounds.

Thumbnails share the RAM pool with a 16 MiB subquota and 256 KiB item cap; Overview derivatives store up to 160×100 RGBA8 (64 KiB), fitting all 256
possible tiles inside the 16 MiB thumbnail budget. Visible selection models
use a separate source identity and up to 320×200 RGBA8 (250 KiB) per derivative
inside the same quota. They share the content worker with Overview and have no
background demand once they leave the checklist viewport. Smaller sources keep their native
dimensions through decode, active-image contribution and disk/RAM admission,
so Overview, Gallery and the image picker can enlarge their exact pixels.
Image thumbnails use nearest-neighbor sampling when enlarged in both grouped
and flat Overview, as well as Gallery and the picker. Shrinking remains smooth.
Thumbnail identity version 2 skips
older smoothed enlargements. Legacy larger derivatives shrink once
on lookup. Thumbnail admission evicts inactive payloads before thumbnails when
the shared byte/entry limit is reached. Visible Overview, Gallery, picker and
inline selection thumbnails are protected in RAM: unprotected background
thumbnails and inactive payloads never evict protected visible thumbnails, and
unprotected admissions refuse with `protected_capacity` if every slot is
protected. The overview does not retain a widget,
pixmap or engine per registration. RAM clears on hide/minimize, Close all and
View > Clear Image and Thumbnail Cache. Linux MemAvailable is checked on cache
transitions, clearing/refusing retention below the greater of 256 MiB or 5% of
physical RAM. There is no memory polling timer.

## Return-target preload

The visible window prepares the single inactive preview that closing the current
selection would show. It follows Settings > After Closing a Preview: left
neighbor by default, or last viewed survivor; both fall back to the right neighbor
when there is no left neighbor/history. An already visible target needs no worker.
Overview, hidden/minimized windows, an empty registry and explicit cache clearing
cancel publication. Clear does not immediately refill the cache. In Projects the
same single preloader instead prepares the next member of the selected visible
project (previous at its edge), following the last native arrow direction.
It waits for visible previews to finish loading and never activates the neighbor.
The project target must remain unchanged for 250 ms before starting; fast pointer
motion cancels pending targets instead of decoding a full image for every pane.
Clearing/hiding cancels this finite delay as well as the owned preload worker.


One service-owned worker runs at a time, with one replacement target and
cooperative cancellation between reads. It decodes supported standalone images
using the ordinary image identity, auto-transform and 4096-edge settings, only
for regular files at most 16 MiB and at most a 32 MiB estimated full raster.
Decoded payloads enter the existing 32 MiB/item, 128 MiB RAM pool; existing
payloads skip work. Other regular files warm at most their first 32 MiB in the
OS file cache using a 64 KiB scratch buffer. No raw model/media bytes are retained
in the service; no hidden engine, player, waveform generator or asset command runs.
Model/media opening still performs its ordinary visible import/player setup.
Memory pressure skips speculative work and existing cache admission rules apply.

The preload worker has low thread priority. For models the same aggregate 32 MiB
read budget includes discovered sidecars (up to 64 paths / 16 KiB of path text),
instead of warming only a small glTF manifest. Source and sidecar fingerprints
invalidate the attempt. `list.preload` also reports file count, completed bytes
and elapsed ms; it never creates a hidden renderer.

Source identities are rechecked before publishing; navigation, closing, hiding,
preference changes and clearing discard obsolete results. The target's source
and nearest existing parent join the event-driven watcher set so replacement or
later creation can trigger one fresh attempt. Unrelated directory events do not
restart an unchanged attempt. There is no preload polling or recurring timer.
`list.close_target` reports the close destination and `list.preload` reports the
speculative target/state, worker activity and byte limits. Finite `preload` cache
events describe completion/discard, bytes and elapsed microseconds. Functional
and native menu/keyboard checks live in `tests/overview_integration.py`.

## Disk

Qt's private application cache contains two partitions totaling 256 MiB:

| Partition | Total | Per output | Count |
|---|---:|---:|---:|
| Existing GLB derivatives | 224 MiB | 96 MiB | 2,048 files |
| Thumbnails/waveforms | 32 MiB | 1 MiB | 1,024 files |

Before small-cache admission, an older recognized texture cache is trimmed under
its importer lease to reserve the partition. Contention, unrecognized or unsafe
roots disable disk reuse without affecting previews. Tests isolate both roots
with `ASSET_PREVIEW_SMALL_CACHE` and `ASSET_PREVIEW_TEXTURE_CACHE`.

Small derivatives use versioned names, typed bounded payloads, SHA-256 integrity
and atomic writes. Raw pixels/envelopes avoid compressed-media decode. Private
roots, ownership markers, regular-file checks, nonblocking leases and exact
filenames constrain deletion. Initial-use/write pruning removes oldest uses,
entries unused for 30 days and excess bytes/count. Admissions recheck shared disk usage under the lease. Only quota pressure requires sorting by last use. Expiry applies even below quota. No cleanup timer runs.
Corruption/unavailability is a miss. Original assets, reviews and registry files
are never cache contents. The clear action clears RAM and small derivatives;
GLB derivatives retain their separate pruning policy.

`list.cache` and `cache` (`action: stats` / `clear`) report bytes/limits,
thumbnail bytes, hits/misses, evictions and disk observations. Disk counters
describe the last bounded scan/publication, not a recurring scan.

## Churn and reclamation diagnostics

`asset-preview cache` summarizes retained bytes and likely churn sources;
`asset-preview cache events --limit 64 --after 0 --json` reads recent events.
These commands neither start nor raise the viewer. The socket `cache` action
`events` accepts integer `limit` 1..128 and nonnegative integer `after` sequence.
`list.cache.diagnostics` includes counters, the eight strongest recent suspects,
limits, dropped-history/event counts and logging errors. Reading it does not
generate cache events or scan files.

Events identify the source (last 256 characters), kind, exact cache identity,
UTC time, session sequence/PID, tier, operation, reason, payload bytes and work
microseconds where measured. RAM admissions/takes/hits/misses, replacements,
evictions/clears, disk hits/writes/identical-write attempts/prunes, image/waveform
decode, thumbnail generation/discard and glibc heap trimming are covered.
Removal reasons distinguish RAM bytes, entry count, thumbnail quota, disk quota,
expiry, memory pressure, hiding, Close all and explicit clearing. A heap trim's
boolean result is recorded; no reclaimed RSS/VRAM byte count is inferred.

Likely churn includes eviction/removal without a hit, a miss within 30 seconds
of removal, and re-admission within 30 seconds of eviction/pruning. Normal take
and return within two seconds has a separate counter, not a churn score. Per-key
history holds 128 tier/identity records, so older churn may fall outside that
bounded history; drops are visible. Metadata labels also have a 128-item bound.

The event ring holds at most 128 records / 64 KiB serialized bytes. Repeated hit
lookups increment counters without allocating event JSON or emitting records;
repeated misses for a key are sampled once per second except a new refault.
Prune scans report duration/files removed, including scans that free nothing.
Summary counters are lifetime totals for this service session; they are distinct
from the bounded event tail and per-key history.

`STATE/cache-churn-v1.jsonl` and one `.1` backup are each at most 256 KiB, separate
from asset-cache storage. A private 32 KiB pending batch flushes on one finite
250 ms timer after activity, with no fsync per event and no idle polling or
recurring flush. Overflow is counted. Shutdown flushes the final bounded batch.
Only recognized, private, same-user regular log files may be appended/rotated;
foreign/unsafe files are preserved and failures appear in diagnostics. Log lines
contain only metadata, never pixels, geometry or PCM. Cache policy is unchanged
by the observer. `tools/test.sh cache-diagnostics` covers classification, limits,
hit suppression, batching/rotation and ownership; integration checks the CLI,
reclamation records and absence of continuing idle logging.

## Overview

The layout picker, View > All Open Previews, Ctrl+0 and `layout overview` select
one compact scrollable view of all registrations, including missing outputs.
It persists separately from live 2×2/3×3/4×4 grids, activates zero ordinary
previews and stops their players/generators. Home [bundle cards](projects.md) open a filtered Gallery and reuse one member thumbnail. Click, Enter or Space opens an individual tile
in single view through atomic `zoom`. Arrows/Home/End and scrolling navigate;
failed saves preserve selection/layout. Palette styling, elided labels and full
path tooltips follow the application.

Reflow builds ordered row bounds and a registration index. Painting, hover,
scroll and demand use the intersecting rows. Only visible headings borrow
Gallery and close buttons from a reusable pool. The Overview size control offers nine
minimum widths from 120 to 480 logical pixels. Its initial step is 190 px.
Clicks on the track, dragging, the two end buttons and keyboard navigation
adjust the step. The preference lives in `window.ini`. The two smallest sizes
use 10 px gutters and the others use 13 px. At the smallest step 21 individual
previews fit in two rows at 1916 px and reflow into four columns at 565 px.
Gallery independently uses a 170 px minimum width and 8 px gutters.

Thumbnail wells clip the corners, preserve the whole frame of individual
files and draw selection outside the image. Captions sit on the canvas.
Checks appear on hover, focus or selection. A stack of sheets with a
center-cropped cover, member count and chevron represents a group. Standalone
projects share a row when they fit. Each heading sits above its own cover,
which shows the count without repeating the project name. Heading hit tests
resolve both axes.
A Gallery reparent clears viewport keys. Visible active members recover their
existing thumbnail keys during demand updates because they bypass the queue.
The dispatch check switches palettes on the same grid and checks retention.

The Overview search field takes focus on entry. It filters within the active
project as you type. Every whitespace-separated word must occur in the label,
preview ID, path, type, or project/group names and IDs. Matching ignores case
and word order. Each group ranks exact labels and IDs first, followed by label
prefixes, ID prefixes, other label/ID matches and metadata matches. Ties keep
their original order. Flat Overview ranks across the whole result set.
Ctrl+F focuses the field and selects its text. Returning to a nonblank field
outlines the first result, which Enter will open, without changing the
saved selection. Tab moves into the results for arrow navigation and Enter.
`presentation.overview.highlighted` identifies the outlined tile.
Opening a search result keeps the query while the preview is open. Esc returns
to the same project filter, grouping and scroll position, and restores focus to
the search field or results, depending on how the preview opened. Results
reflect any registration or viewed-state changes made during the visit. In
Overview, Esc or the clear button clears the query. Switching to Gallery,
Projects or a grid ends the search. An unmatched query offers Clear search, which preserves the active project.
Other empty states offer Clear filters or Open files when space permits. Edits update the local grid without changing the saved selection or
registry.

**New only** beside the project filter shows previews that have yet to
load in visible Single view. It combines with the project filter and search.
The toggle persists and applies only to Overview. Returning from Single keeps
it active so newly viewed items disappear from the results. Escape inside
Overview clears search first, then restores the all-project, all-preview view.
An empty list with the filter active reads “No new previews.” Overview and
Gallery place an amber dot beside the metadata of New items and show
**New** or **Seen** in the tile tooltip.

**Incoming only** sits beside **New only** and is mutually exclusive with it:
enabling one clears the other atomically in UI, RPC (`overview_incoming_only` vs
`overview_unviewed_only`) and persisted state. Unlike **New only**, **Incoming only**
applies across Overview, Gallery and Single Left/Right arrow navigation, ordering
pending incoming entries in arrival order (deduplicated across file, inspection and
comparison notices) and honoring project filtering, grouping and search. While
**Incoming only** is active in Overview or Gallery, a compact **Dismiss all**
action clears pending notifications without closing registered files; empty states
read “No incoming previews.” Escape from Incoming Gallery returns to all-project
grouped Overview with **Incoming only** cleared; Escape inside filtered Overview
behaves identically to **New only**.

The 28 px checkbox targets in the 44 px caption area and Ctrl/Shift selection share the live cards' session-only
close selection described in [Preview lifecycle](preview.md). Modifier clicks
and checkbox clicks keep the overview open without activating any ordinary view.
Ctrl+Space toggles the keyboard target. Shift ranges follow the displayed result
order, including offscreen matches. Checked state survives filtering, scrolling and
layout changes; thumbnail refreshes do not reset it.

Loaded thumbnails keep their memoized identities through overlapping scrolls,
resizes and label/group changes. Source notifications revalidate visible paint
keys together, so unrelated saves do not flash cached tiles to placeholders.
Reflow commits integer tile/header rectangles and column count together after
the vertical scrollbar settles; column edges distribute rounding remainder.
Registration changes anchor the first surviving visible card at its previous
viewport offset. Resizing and keyboard navigation use the committed geometry.
The opaque viewport repaints from its logical origin after scrolling/reflow,
avoiding rounded backing-pixel shifts at fractional scale. Partial tile damage
includes antialiased border spill; checkbox hover/style state belongs to each
painted cell. Painting remains RAM-only and never validates or reads files.
Overview stays in the top-level raster backing store under the
[native surface isolation contract](preview.md).

### Shared thumbnail scheduling

The scheduler indexes registration IDs and shared keys separately. An
in-flight job can transfer to another eligible alias of the same key without
starting a second decoder. Completion checks current ownership before publishing.
If navigation happens between preparation slices, a visible item with the same
path, kind and thumbnail dimensions can keep a foreground renderer alive until
its key is prepared. Only a full key match transfers ownership or permits
publication. Completion also validates that key when it beats the next slice.
Hiding or removing the source still cancels the worker immediately.
Front demand and four background buckets retain their ordering between slices.
Each background bucket has independent preparation and completion cursors.
A demand change invalidates the relevant order. A reentrant change during
publication ends the current generation before it can consume stale indices.

Compare With reuses the Overview tile renderer in selection-only mode: names,
project labels and thumbnails, without close-selection checkboxes or its own
thumbnail queue. While its dialog is open, visible comparison candidates take
over the existing window queue's foreground demand and background warming is
paused. Closing restores ordinary demand. Search, scroll and registration
changes update that demand; no candidate becomes an ordinary active preview or
runs its generator. The existing worker/process limits and source checks apply.

`ThumbnailQueue`, owned by the existing Overview widget for the window lifetime,
serves all layouts. It admits at most two independent image decodes plus one
isolated content child for models, materials, files or video. Workers run at
nice 19 and idle I/O priority; content processes retain their independent
hard-cancellation and resource limits.
There is no queued thread backlog: slots are filled from current demand.

Visible images lead visible content jobs. After 250 ms without a demand or
source change, nearby project members lead background work. The queue warms
all open candidates when their estimated derivatives fit the disk partition.
At 160×100 RGBA8 plus 48 bytes of headers per tile, the 32 MiB / 1,024-file
partition fits 523 full tiles. This estimate counts supported registrations
before alias resolution, excluding inline selection models. Actual derivatives
can be smaller and share space with waveforms.

For larger collections, background work covers project neighbors plus up to
one column count of tiles on each side of the visible range in displayed order.
Other registrations wait for demand, avoiding a sweep that evicts its own
results every time the window reopens. Moving out of range cancels jobs without
an eligible owner. Shrinking the collection restores all-open warming.
`tools/test.sh overview-dispatch` checks both policies, scrolling, reuse
and the transition after removing registrations.

Visible raster images can have a second, sharper copy in RAM when wells
exceed 160 device pixels across and the foreground has at most 48 entries.
The ordinary 160×100 disk derivative remains the fallback. Cold foreground
decodes can supply both sizes in one pass. For warm disk hits the queue
waits for 250 ms of quiet before refining large images. Both routes use the
same two bounded workers and source validation. Refinement skips tiny images
and attempts each key at most once per demand. Loss of a detail copy alone
never triggers recovery work.

The optional copy fits 320×200 and uses an unprotected entry in the existing
16 MiB thumbnail and 256-entry quotas. It can only evict unprotected
thumbnails. It never writes a second disk file. Hiding clears both sizes.
`refined` counts successful detail publications, `decoded` counts base
decodes and `detailed` records each visible tile's resident detail.

All 256 tiny thumbnails fit the existing 16 MiB subquota. Once RAM reaches its
thumbnail/entry budget, distant background warming beyond visible and nearby
items verifies or writes small-disk derivatives without evicting RAM entries, so
sessions with more than 256 registrations do not churn visible tiles out of RAM.
Ordinary active views
are excluded when they provide their own frame on departure. Files and video
keep canonical first-page/midpoint derivatives and can generate their selected
Gallery tile while an ordinary preview is active. Warming pauses while
ordinary views are loading or their generators are running. Background warming
also pauses during ordinary preview mouse gestures and resumes after
250 ms of input quiet; an active background model child is cancelled promptly.
Background image work uses only one decode slot, reserving capacity for foreground arrivals.
A newly visible content request preempts the exact background child. A formerly
visible content job moved offscreen is cancelled and can retry after quiet.

A visible cache miss waiting for a worker must leave the next slice free for later disk hits. Recheck RAM immediately and retry disk when a slot opens.

Source validation and cache hydration yield after at most four candidates or
approximately 8 ms per GUI callback. Source identities deduplicate concurrent
jobs across aliases. Successful frames enter the existing bounded shared cache;
source/config/dependency fingerprints are checked again before publication.
OBJ MTL membership changes refresh the dependency manifest even if the OBJ is
unchanged. Failed identities are tracked separately from warmed/succeeded ones
so genuinely failed or unsupported sources are attempted once, cancelled
identities can retry, evicted visible tiles report `visible_ready: false` and
recover asynchronously from disk or decode (with `paintEvent` staying strictly
RAM-only), and old identity keys are pruned with the current bounded
registration identities.

Hiding/minimizing cancels the owned model group and cooperatively cancels raster
publication, clears RAM through the ordinary service lifecycle, and stops finite
dispatches. Clearing the cache suppresses background refill until demand changes;
visible Overview tiles can still regenerate. Completion and invalidation are
event-driven; settled queues have no polling, rendering or recurring work timer.
Only visible loading tiles animate the existing spinner, using elapsed-time
rotation and a precise 16 ms timer. Each tick invalidates only the spinner bounds
with antialiasing spill, preserving the surrounding thumbnail and tile pixels.

On departure, a successfully displayed current preview contributes one frame
before its visible engine/player is destroyed. Ordinary F3D views enqueue a finite
render at at most 256×160 before worker destruction; navigation does not wait for
it. Publication rechecks the thumbnail key and visible window.
Other surface captures are refused above a 16 MiB RGBA estimate; images reuse
decoded pixels. No idle copies.
Files and videos use canonical content derivatives instead of departure captures,
so reading position and playback position do not change their thumbnails.
Keys include source/dependency fingerprints and visual settings. Unknown-format
dependency discovery remains best effort; thumbnails are navigation aids.

File derivatives show a first-page 640×400 native document crop, stored at
160×100. Markdown uses rendered headings/lists/code unless Source is selected;
other text uses line numbers and syntax colors. The finite child reuses the
existing document renderer, validates the ordinary 2 MiB UTF-8/line bounds, and
prepares at most 16 Ki characters / 96 lines. It uses a consistent dark document
palette and never fetches embedded images or other resources. Invalid/oversized
documents retain the existing placeholder. No ordinary FileView is activated.

Video derivatives use installed `ffprobe`/`ffmpeg`, one finite local decode at a
time inside that same owned child group. They select the first video stream near
half the container duration, falling back to the opening frame when duration is
unknown or seeking produces no frame. Audio, subtitle/data streams, network
protocols and playlist demuxers are disabled. Inputs are regular local files up
to 8 GiB / 32 megapixels; probing is capped at 1 MiB / two seconds of analysis,
with 4-second probe and 8-second decode waits. Each helper inherits nice 19,
single-thread settings, job CPU limits and parent-death cancellation. Hide/clear/
navigation kills the owned group. Only the resulting at-most-160×100 frame is
retained; no player or media module starts for Overview. Missing tools, malformed
or over-budget media keep placeholders. New file/video identities invalidate old
departure screenshots. Tests: `content-thumbnails` / `content-thumbnails-gpu`,
the file component lane and the shared queue lane.

Missing thumbnails use the bounded lanes above.
Self-contained raster inputs are limited to 16 MiB files and a 32 MiB decoded
raster estimate, with 160×100 cached output. Unvisited models and material samples use
one task-owned `--thumbnail-job` child at a time of the prepared server binary, sharing the
ordinary F3D importer/plugins, visual settings and camera conventions. It renders
one offscreen 256×160 frame without opening a desktop window, playing animations,
activating registrations or executing asset commands. The child runs at nice 19
and idle I/O priority with one-thread hints, a 20/25-second CPU limit and a
30-second parent deadline; inputs retain the ordinary 256 MiB model-file bound.
Each job releases its engine on exit; successful frames enter the existing
bounded RAM/disk cache. There is no retained speculative renderer.
The child has a parent-death kill signal; failed-attempt bookkeeping is bounded
to one current identity per registration.
Job scratch lives in private `thumbnail-jobs/job-XXXXXX` directories beside the
service socket, under its lifetime `server.lock`. Children use their job directory
as TMPDIR so cancelled material imports leave no loose temporary GLBs. Normal
completion/cancellation removes the complete job; the next locked service startup
reclaims up to 256 recognized private orphan jobs after an abrupt service exit.
The child's application cache identity matches the service, so texture derivatives
reuse the same bounded partition rather than creating a separate cache tree.

Removing/replacing a source, hiding or minimizing cancels the exact owned child
and rejects stale outputs. Navigation updates demand without resetting cached
pixels or selection; leaving Overview continues eligible quiet warming for the
other layouts. Unvisited video/audio/graph and unsupported assets retain a kind
placeholder until an ordinary view supplies a frame. Thumbnail jobs never start
a player or asset generator.

While visible, the service watches registered source files and nearest existing
parents, with dependency watches limited to visible tiles and running thumbnail
jobs. There is no recursive scan. Queue dirtiness is processed in bounded slices;
unchanged identities do not rerun failed imports. `presentation.overview` retains
tile geometry and model-child fields, and adds `image_workers`, `image_peak`,
`image_worker_limit:2`, `render_worker_limit:1`, aggregate `worker_limit:3`,
`decoded`, `targets`, `enabled` and `warming`. It remains available while the
Overview widget is hidden so clients can observe warming in Projects/single.
`visible_ready`/`foreground_active` separate viewport readiness from all-open
warming; consumers need not wait for every background job before navigating.

Visible demand retains a 25 ms debounce; completion yields for 1 ms, with failures
and rejected results using 25 ms. Background preparation has the separate 250 ms
quiet period. A pending background deadline cannot delay a freed foreground
slot, while a real demand/source debounce still protects its quiet period.
Image job completion does not rebuild source watchers; visible/running model
dependency changes use a separate coalesced notification.
`tools/test.sh thumbnail-queue` verifies parallel lanes, priority,
alias deduplication, preemption, freshness, hidden cleanup and clear/resume.
`overview-dispatch` checks debounce, hide/minimize/reentry and cached-pixel
stability. Native integration covers actual model/image overlap, all-open and
Projects warming, predictive neighbor preload, cache limits and idle settling.

`tools/test.sh overview-paint` compares retained partial paints with clean frames
at 100%, 125%, 150% and 200% in Fusion/Breeze. `overview-paint-wayland` checks
actual private-compositor pixels against raster references at the same scales;
Wayland rotating buffers are not treated as retained-frame references. Both
exercise scrolling, selection/checkbox hover, resizing and arrivals above the
viewport. Native integration also checks raster ancestry after 3D/media/Projects.

Run `tools/test.sh preview-cache`, `overview`, `overview-gpu`, `functional` and
the existing GPU lifecycle/texture lanes. Evidence goes under
`evidence/cache-overview/`; verify the actual hardware OpenGL renderer.

## Responsiveness measurements

Overview painting uses memoized visual keys and RAM-only thumbnail lookups. File
fingerprinting, disk lookup and diagnostic events run on finite refresh/work
transitions, never on hover repaint. Image unloads reuse an existing identical
thumbnail instead of rescaling and rewriting it. Only the active thumbnail tile
animates a small spinner; the timer stops when work finishes or Overview hides.
Image cards use ordinary Qt overlays; model/material, embedded media and
component inspection surfaces use isolated native overlays under the
[Preview lifecycle](preview.md) contract. Project cards
are created directly in their owning pane. Image workers prepare 160×100 RGBA
thumbnails during decoding or large cached display preparation, so unload does
not scale full-resolution pixels on the UI thread. Small cache-hit images reuse
existing thumbnails or let Overview prepare a missing one asynchronously.

`tools/profile_responsiveness.py` runs a private 96-registration workload under
`tools/offscreen.sh`: cold/warm 16-project loads, Overview hover/return, left-return
preloads and optional real-model first/reopen. It records completed-load wall
and CPU time, PSS/RSS, cache/preload counters and concurrent socket ping latency.
Ping RTT measures event-loop service latency, not display frame time. `--perf`
adds attributed samples; those runs are separate from clean timing comparisons.
The script owns its state/cache/process and never invokes asset generators.
Its opt-in `--extended` lane adds generated document/diff, embedded model and
paused media fixtures, hide/reentry and quiet-state CPU/render checks. Fixture
video creation uses installed ffmpeg. Idle samples drain background preparation
and pause observer RPCs. `--captures` saves settled windows outside readiness
timing and skips hidden windows. Reports distinguish complete runs from failures;
failed/incomplete runs cannot establish acceptance.

View admission yields between batches of at most two new cards / approximately
8 ms of construction work. Each finite callback recomputes visibility, so
navigation/hide cancels undisplayed work. Project panes show loading feedback
while waiting for their card. Hover redraw touches only changed tiles; finite
thumbnail work memoizes keys until a source/layout/viewport refresh.

[Performance notes](../docs/performance.md) summarize
matched 96/256-registration readiness, preparation latency tails and resource
bounds. The rejected project presentation cache is not part of the implementation.

Gallery reuses the same Overview widget and queue beside one active preview. Its
visible thumbnail IDs still contribute watched sources and foreground thumbnail
demand; the selected preview keeps normal full-payload ownership. Cache budgets,
hide cancellation and event-driven idle behavior are unchanged.
Grouped Overview headers host native Qt buttons to open the filtered Gallery
and close the group. Buttons share the raster viewport, follow committed header
geometry on scroll/reflow, and reserve label width. Both actions have a 30 px height and
3 px top inset. The closing X mirrors the heading's outer margin.
Compact Gallery and flat Overview hide these actions.
`presentation.overview.groups[].gallery_button` and `close_button` expose visible
button rectangles in window coordinates for native input checks.

In Gallery, an active image contributes its existing decoder thumbnail. A
full-payload cache hit can derive the bounded thumbnail once from already
decoded pixels; it does not reopen the source or create another full decode.
Visible tile metrics expose `thumbnail_ready`, including the selected tile.
