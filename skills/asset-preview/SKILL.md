---
name: asset-preview
description: Select and preview user deliverables including images, media, 3D assets, materials, documents and file diffs; exclude viewer implementation and game profiling.
---

# Asset Preview

Use `bin/asset-preview` in `${ASSET_PREVIEW_PROJECT:-$HOME/workspace/asset-preview}`. The CLI owns service startup and socket communication; no fish setup is needed. Examples use `$preview` for this full executable path. The checkout's `specs/_readme.md` routes implementation contracts.

For a requested collection browser, `layout gallery --project ID` shows compact
left thumbnails and one full selected preview; see [projects](references/projects.md).

The user's preferred home view is **Overview, all projects, grouped by project**
(`layout overview --group-projects --project all`). Esc returns there from other
views; in fullscreen, Esc exits fullscreen first. Prefer this view when asked to
choose a layout; ordinary registrations still preserve the user's current view.

## Choose what to send

Infer what the user expects to receive, compare or approve from the request and context. Send each supported deliverable when ready. If nothing qualifies, skip registration. Requested options, drafts and live previews count as deliverables.

Keep tests, logs, contact sheets, routine diffs and successive drafts private by default. Include an intermediate if requested or if it answers a concrete review question the deliverable alone cannot easily answer. For example, a before image can clarify a restoration. Choose the fewest useful supporting views, put them in the same named bundle after the main result and use `--no-current`. When unsure, leave extras out. The user can ask for them later.

Keep routine registration and verification quiet. Mention the result once and flag any delivery problems. Skip per-file announcements and unsolicited inventories.

## Core flow

1. **Connect the selected deliverables.** Check `project list --json` before sending. Reuse the owning project and stable IDs across revisions. Organize relevant earlier posts alongside new work in named bundles such as `--group ships --group-label Ships`. Leave unrelated registrations alone. See [projects](references/projects.md) for regrouping. Register with `add` or `material` once the output is ready. For requested live iteration, connect early and watch one stable export per view. Read [connections](references/connections.md) for syntax, ID limits and reconnect behavior. Asset Workshop's `./workshop preview ASSET [--view NAME]` already supplies manifest-driven connections.
2. **Preserve the desktop.** Sends/updates stay in the background, preserving selection, layout, visibility and focus. The default view-protection preference sends files and navigation requests to the top-right notification menu. Treat a deferred response as successful delivery. Direct agent connectors should set `agent:true` on socket requests. Connecting an asset does not request a window. Open/raise only on an explicit user request; respect later closure/hiding. Never create another desktop instance or reopen for captures/load checks. Hidden or off-page registrations may remain suspended.
3. **Watch output saves.** Register once; ordinary watching is enough while the agent owns the build. For source-triggered exports, read [generators](references/generators.md) and attach one finite owner wrapper to one view. Preserve its runtime and locks; avoid duplicate builders and generated-output watch loops.
4. **Verify refresh.** Check `status --json` for the expected ID/path, actual active/build/loading state and successful revision. Registration, a Live label or last-good content does not prove a new build or visual correctness. Read [verification](references/verification.md) for async media, renderer evidence, failures and headless captures.
5. **Clean up narrowly.** Keep useful connections during iteration. `remove ID` unregisters that preview without deleting files. Avoid global hide/stop/close-all, which affects other work. Preserve user inspection and playback choices.

## Read for the asset

| Asset or task | Reference |
|---|---|
| Images, textures or baked material samples | [Images and materials](references/images-materials.md) |
| Markdown, code, configuration, logs or file comparisons | [Files and diffs](references/files.md) |
| Batch or single accept/deny choices with Markdown and saved decisions | [Selection](references/selection.md) |
| Music/SFX, video or rendered turntables | [Audio and video](references/audio-video.md) |
| Models, scenes, modular kits or assembled hosts | [3D assets](references/3d-assets.md) |
| Rigged, node or morph animation | [3D animation](references/animations.md) |
| Exact component targets, comments, pins or planar cuts | [3D inspection](references/3d-inspection.md); opt in on an existing model registration. Offline review reads need no viewer. |

Scenes, modules and animated GLBs use the existing `model` kind. The viewer inspects exported products; geometry, engine-specific shading and gameplay acceptance remain with their owning workflows.
