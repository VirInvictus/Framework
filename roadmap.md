# Framework: Roadmap

<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

What's done, what's next, what's deferred. Sequenced for maximum performance and a strictly defined 1.0 Wayland/Linux release.

---

## Maintenance releases

- **v1.0.9 (2026-12-18):** Stress harness fails loudly and reflow formats gain synthetic CI coverage (#7, #8). See [patchnotes.md](patchnotes.md).
- **v1.0.8 (2026-12-18):** Native scrolling restored, crop/facing geometry aligned, state restore hardened (#16, #17, #18). See [patchnotes.md](patchnotes.md).
- **v1.0.7 (2026-12-18):** Cache byte-cap enforcement inside the priority window (#19). See [patchnotes.md](patchnotes.md).
- **v1.0.6 (2026-12-18):** Reflow injection closes and WebView/file trust boundaries harden (#13, #20). See [patchnotes.md](patchnotes.md).
- **v1.0.5 (2026-12-12):** DjVu search and geometry, MOBI/AZW3 record checks, and PDF rendering and outline cleanup (#11, #12, #15). See [patchnotes.md](patchnotes.md).

## Phase 0 (The "Framework" lololol)
- [x] MuPDF PDF backend with mutex-serialized thread safety
- [x] DjVuLibre backend with async decode, TOC, text, search, links
- [x] Pre-cache engine with thread pool, priority ordering, generation invalidation
- [x] GtkScrollable view with continuous vertical scroll
- [x] Horizontal scroll when zoomed past fit-width
- [x] Fit-width default zoom (deferred until widget allocation)
- [x] Kinetic scrolling
- [x] Arrow key scrolling (Up/Down/Left/Right)
- [x] Page Up/Down, Home/End navigation
- [x] Go to page (Ctrl+G)
- [x] Zoom in/out (Ctrl+/-, buttons, editable entry)
- [x] Actual size (Ctrl+0), fit-width (Ctrl+1)
- [x] TOC sidebar (F9) with tree view
- [x] Fullscreen (F11)
- [x] Search bar (Ctrl+F)
- [x] Open file dialog (Ctrl+O) with MIME type filters
- [x] Per-document state persistence (page, scroll, zoom, rotation)
- [x] Live page number tracking in header bar
- [x] About dialog with app info and links
- [x] Desktop entry, AppStream metainfo, GSettings schema
- [x] App icon and logo
- [x] `--version` / `-v` flag
- [x] *Legacy:* Memory-bounded cache (50-page sliding window, *replaced in v1.2*)

## Phase 1: The Engine Room (Memory & Velocity)
*Replacing the brute-force static cache with intelligent resource pacing. If it eats RAM here, the rest doesn't matter.*

- [x] **64MB MuPDF Clamp**: Hardcode `fz_new_context` limit to drop baseline RAM footprint.
- [x] **Velocity Tracker**: Implement `dy/dt` calculation via `gtk_widget_add_tick_callback`.
- [x] **High-Velocity Abort**: Ensure `FwCache` drops all queued jobs instantly when the user scrubs.
- [x] **Surgical Mutexing**: Move Cairo surface copying outside the MuPDF global lock.
- [x] **Thread Drip-Feeding**: Force the `GThreadPool` worker to evaluate velocity post-render.
- [x] **Two-Tier Cache Split**: Separate parsed backend objects (low RAM) from rendered cairo surfaces (high RAM).
- [x] **Ref-Count FwView Pointers**: Use `g_object_ref`/`unref` for `document` and `cache` to fix dangling pointers and prevent segfaults on document swap.
- [x] **DjVu Serialization Queue**: Implement thread-safe abort/queue management for `ddjvuapi` to prevent 100% CPU lockups during rapid scrolling.
- [x] **Fast DjVu Probing**: Implement a fast-path for DjVu page dimensions on open to kill startup latency for large scans.
- [x] **MuPDF Render Bottleneck**: Context-per-thread scaling bypasses the single `GMutex` serialization.

## Phase 2: The Rendering Pipeline
*Ensuring the pixels hit the glass cleanly on modern hardware.*

- [x] **Wayland Fractional Scaling**: Multiply MuPDF render resolution by the GTK widget scale factor. No blurry text on 150% scaling.
- [x] **Backend Parity**: Standardize DJVU & PDF interactions so the UI doesn't care what format is loaded.
- [x] **Invert Colors (Dark Mode)**: Bitwise NOT on RGB channels of rendered surfaces (Ctrl+I).
- [x] **Persistent Thumbnail Tier**: Lazy low-resolution previews cached for the life of the document, used as placeholders during fast scroll and zoom transitions (v1.5).
- [x] **Per-Frame Texture Cache**: Cache `GdkTexture` in `CacheEntry` so snapshot doesn't re-allocate wrappers every frame (v1.5).
- [x] **Hot-Path Pixmap Conversion**: Hoist branches and unroll the 4-pixel inner loop in the MuPDF → cairo pixel shuffle (v1.5).
- [x] **Scroll Velocity Cap**: Bound per-event scroll distance so sustained fast scrolling cannot outpace the render pipeline (v1.5).
- [x] **Zero-Copy MuPDF Render**: Use `fz_device_bgr` + `fz_new_pixmap_with_bbox_and_data` to render directly into the cairo ARGB32 buffer. No intermediate pixmap, no channel shuffle, no scalar loop (v1.6, technique from zathura-pdf-mupdf).

## Phase 3: Spatial Navigation
*How the user moves around the document. It must feel physical and precise.*

- [x] **Ctrl+Scroll Wheel Zoom**: Anchor zoom to the pointer coordinates, not the viewport center.
- [x] **Fit-Page & Fit-Width**: (Ctrl+1, Ctrl+2). Re-calculate bounding boxes on widget resize allocations.
- [x] **Rotation**: (Ctrl+Shift+Plus/Minus). 90-degree increments, invalidating and re-rendering the Cairo cache.
- [x] **Scroll Position Precision**: Restore sub-page scroll coordinates accurately across zoom level changes.

## Phase 4: Text & Geometry
*Extracting data from the render without locking the UI thread.*

- [x] **Text Selection**: Click-drag to select text using backend `get_text` with rectangle calculations.
- [x] **Selection Overlay**: Paint a semi-transparent blue GTK overlay over the selected region (avoid re-rendering the base PDF).
- [x] **Copy to Clipboard**: Pipe selected text directly to `GdkClipboard` (Ctrl+C).
- [x] **Dynamic Cursors**: I-beam over selectable text, pointer hand over link areas.

## Phase 5: Search & Illumination
*Finding data fast.*

- [x] **Async Search**: Pass search queries to a background worker. (v0.7)
- [x] **Search Result Highlighting**: Paint semi-transparent yellow overlays on matching text regions; active hit in orange. (v0.7)
- [x] **Search Navigation**: F3 / Shift+F3 to cycle through matches, automatically scrolling to the active match. (v0.7)
- [x] **Match Count**: "3 of 47" label in the search bar (with `+` while still scanning). (v0.7)

## Phase 6: Document Topology
*Moving through the structure and embedded contents of the file.*

- [x] **Sidebar TOC Highlight**: Track the current page and highlight the active section in the sidebar during scrolling. (v0.8)
- [x] **Sidebar Click Navigation**: Clicking a TOC entry jumps immediately to the target page. (shipped early; formally landed v0.8)
- [x] **Internal Link Jumps**: Clicking a linked footnote or index item navigates to the target page.
- [x] **Navigation Stack (History)**: Alt+Left / Alt+Right to go back/forward after jumping via links or TOC. (v0.8)

- [x] **Embedded File Extraction**: `Save Embedded Files…` menu entry walks the PDF /EmbeddedFiles xref via `pdf_is_embedded_file` + `pdf_get_filespec_params` + `pdf_load_embedded_file_contents` + `fz_save_buffer`; user picks an output folder and every attachment is saved under a sanitized basename (defeats `../path/traversal`). DjVu and CBR backends return NULL; neither format has an attachment mechanism. (v0.11)

## Phase 7: Format Expansion
*MuPDF opens everything in the anti-library.*

- [x] **Comic Books (CBZ)**: Routed through the MuPDF backend; CBR best-effort with a libunrar caveat. (v0.9)
- [x] **CBR via libarchive**: New `FwDocumentCbr` backend at `src/fw-document-cbr.c` enumerates RAR/7z/tar image entries via libarchive, decodes via MuPDF's image API, paints into cairo using the v0.7 zero-copy draw-device pattern. Single-mutex per archive (libarchive isn't thread-safe per-reader); the velocity engine + thumbnail tier hide the serial cost. (v0.11)
- [x] **XPS / EPUB / FB2 / MOBI Support**: Factory dispatches all of these to the MuPDF backend; reflowable formats (EPUB / FB2 / MOBI) get an `fz_layout_document(600, 900, 11)` pass on every render-instance open. EPUB pagination is "wherever MuPDF's default layout puts it"; Foliate handles serious EPUB reading better. (v0.11)
- [x] **External Links**: Open web URLs in default browser via `GtkUriLauncher`.

## Phase 8: Desktop Symbiosis
*Making it a native, well-behaved GTK citizen.*

- [x] **GtkListView Migration**: `fw-sidebar.c` rewritten against `GtkListView` + `GtkTreeListModel` + `GtkSingleSelection`; new `FwTocItem` GObject replaces the `GtkTreeStore` row data; current-page highlight walks the `FwTocItem` tree, expands ancestor `GtkTreeListRow`s, then walks the flat model to find the position to select. (v0.11)
- [x] **Empty Window State**: `AdwStatusPage` with "Open File…" button when no document is loaded; crossfades to the document view on open. (v0.10)
- [x] **Drag-and-Drop**: `GtkDropTarget` accepting `G_TYPE_FILE` on the window; routes through `fw_window_open_file`. (v0.10)
- [x] **Printing**: `GtkPrintOperation` wired to `Ctrl+P`; renders each page via `fw_document_render_page` at the print context's DPI capped at 300. (v0.10)

## Phase 9: Session Resilience
*Bulletproofing the state tracker.*

- [x] **LRU Eviction**: Cap `state.json` at 500 entries. Evict the oldest document state so the config file doesn't bloat.
- [x] **Document Properties Dialog**: `AdwDialog` driven by a new `get_metadata` interface method. PDF backend extracts via `fz_lookup_metadata` (Title/Author/Subject/Keywords/Creator/Producer/CreationDate/ModDate + format/encryption); DjVu and CBR fall back to filename, size (`g_format_size`), pages, and extension-derived format. PDF date strings (`D:YYYYMMDD…`) are parsed to human-readable form. (v0.12)
- [x] **Keyboard Shortcuts Dialog**: Custom `AdwDialog` containing `AdwPreferencesPage` groups (File / Navigation / Zoom & Rotation / Search / View / Selection) with `GtkShortcutLabel` rows. Wired to `win.show-help-overlay` (the conventional GTK action), bound to `Ctrl+?` and `F1`. Avoids `GtkShortcutsWindow` (deprecated in GTK 4.18). (v0.12)

## Phase 11: Reference-Repo Borrows
*Wins identified by surveying SumatraPDF, Zathura, zathura-pdf-mupdf, Sioyek, Plato, and the canonical mupdf-gl viewer. Each item names **the source code to study** in the reference repo and **the Framework target** where the change lands (see `CLAUDE.md` "Reference repos" for the per-repo file map and license matrix). Ranked by ROI, not chronology; promote items into earlier phases when they ship. Line numbers are accurate at the time of writing; verify with `grep` if drifted.*

### Tier 1: High-impact / pre-1.0 candidates

- [x] **`fz_cookie` in-flight render cancellation**: Implemented as a PDF-backend-internal feature rather than threading the cookie through the public `FwDocument` interface (DjVu and CBR have their own cancel mechanisms with different semantics). Each `pdf_render_page` allocates an `fz_cookie` on its worker stack and publishes the pointer in `FwDocumentPdf::active_cookies[MAX_RENDER_INSTANCES]` under a *separate* `cookies_lock` mutex, distinct from the per-instance render lock, so cancel never blocks on a worker mid-`fz_run_page`. New `pdf_cancel_render` walks the array and writes `abort = 1`; MuPDF sees the flag at its next checkpoint and bails. `render_page_direct` discards the partial surface when `cookie->abort` was set. The PDF backend previously had no `cancel_render` implementation, so this also closes that gap. Verified ASan-clean. (v0.17)

- [x] **Cached `fz_stext_page` per page**: Implemented as a PDF-backend-internal cache (`FwDocumentPdf::stext_cache`, GHashTable<int, fz_stext_page*>) rather than threaded through `ParsedEntry`: the PDF backend doesn't use the parsed-handle cache (each render uses one of 8 independent fz_documents), so there's no `ParsedEntry` to extend for it. All entries owned by `self->ctx`; populated lazily on first `pdf_get_text` / `pdf_search` call per page. `pdf_search` switched from `fz_search_page` to `fz_search_stext_page` to consume the cached entry. Verified clean under ASan, with a new `stress-search-cache` test asserting ≥1.5× warm/cold speedup (observed: 6.85× on Effective Java, 332 ms cold → 48 ms warm). (v0.18)
  - **Open follow-up:** opportunistic render-time pre-warm (Sumatra's `RenderCache.cpp:790` pattern): extract stext from the rendered fz_page during render-worker success path. Would shift the first-search latency off the search path entirely. Skipped in v0.18 because it requires using the per-instance `fz_context` (since rendering uses inst→ctx), which means cleanup needs per-instance tracking. Not hard, just a separate concern. (open)

- [x] **GThreadPool sort-function priority**: `RenderJob` carries `last_view_time`; the pool runs `g_thread_pool_set_sort_function (render_job_compare)`; `submit_next_jobs` pushes all unrendered in-window pages at once and lets the pool reorder by recency. The asymmetric "near vs far" priority tiers and the `active_jobs < job_limit` throttle are gone. Pattern from zathura's `zathura/render.c:94`. (v0.14)

- [x] **Symmetric ±10-page parsed window with toggleable kinetic scrolling**: Priority window is now visible + 10 forward + 10 backward, interleaved, in all non-SCRUBBING states. A capture-phase `GtkEventControllerScroll` on `FwView` caps each scroll event at 90 px (wheel ticks scaled via `SCROLL_WHEEL_STEP = 60` first), applied directly to the vadjustment; this replaces GTK's default kinetic momentum scrolling. The cap is gated by a new GSettings key `kinetic-scrolling` (bool, default false) wired to a primary-menu toggle "Kinetic Scrolling" via `g_settings_create_action`; flipping the menu item switches behavior live. Default off = cache-friendly (the v0.14 default; FLIPPED to default-on in v0.25.0 - the schema is authoritative). (v0.14)
  - **Correction (2026-09-13):** this box's default-false framing is historical. v0.25.0 removed the per-event scroll cap entirely and repurposed `kinetic-scrolling` as the standard `gtk_scrolled_window_set_kinetic_scrolling()` knob, flipping the shipped default to **true**; the schema description records why the old rationale is obsolete. The symmetric ±10 window itself shipped as described and is current.

- [x] **Startup blur on saved-state open (regression)**: Real fix, not the predicted "obviated for free." Root cause was `update_cache_priority` in `fw-view.c` bailing on `gtk_widget_get_height <= 0` during state-restore (the adjustment value-changed fires before allocation settles). Fix adds a fallback path: when widget height is unallocated, derive the visible page from `page_y_offsets[]` and push that single page as priority. Combined with the sort-function dispatch above, the saved-page job lands ahead of the initial pages 0–13 queue and renders before the window first paints. (v0.14)

- [x] **Bytes-aware cache cap**: `CACHE_WINDOW = 30` replaced by `total_cached_bytes` tracking + `byte_cap` (512 MB default, `FW_CACHE_BYTES_CAP_MB` env override). Accounting is live at every surface store/replace/evict path under the existing mutex; `cache_entry_free` is documented as not auto-decrementing (callers handle it). Eviction fires only when over cap and prefers outside-priority pages (visible + ±10 are never evicted). The new policy keeps outside-priority surfaces in cache until cap is hit, so scroll-back is instant when there's headroom; the v1.3.3 "drop everything outside window" behavior is gone. Verified across all six backends (PDF/DjVu/EPUB/MOBI/CBZ/CBR), and the `stress-scrub` test pins a tight 128 MB cap to exercise the eviction path during Phase 4 (slow walk). Under ASan: clean. Pattern from sumatra's `src/RenderCache.cpp` `FreeIfFull` translated to GLib idioms. (v0.16)

### Tier 2: Medium-impact / post-1.0

- [x] **`try_closest_rendered_page` zoom transition**: `CacheEntry` now retains up to `MAX_PREV_ZOOM_SLOTS = 3` previous-zoom snapshots in a `ZoomSlot[]` array (each carrying `zoom`/`rotation`/`scale_factor`/`size_bytes`). `fw_cache_start` demotes the current surface into `prev_slots[0]`, shifts older slots right, evicts the oldest on overflow. `fw_cache_get_texture` returns the slot with minimal `|zoom − target|` (matching rotation+scale) when the current-gen surface isn't ready: GTK's `gtk_snapshot_append_texture` already auto-scales, so the view code didn't need a transform change. Bytes accounted in `total_cached_bytes` so the existing 512 MB byte_cap still bounds RAM. ASan-clean; `stress-zoom-storm`'s settled-RSS cap was raised 1024 → 1280 MB to accommodate the legitimate extra cache. (v0.28)

- [~] **High-zoom render-bytes cap** (shipped pragmatic alternative to tile slicing). Per-render allocation capped at 64 MB; over-cap renders scale `render_zoom` down so the surface fits, and GTK upscales the resulting texture to fill the requested rect on paint. `entry->zoom` is set to the effective post-cap value so `try_closest_rendered_page` (v0.28) retains capped renders correctly. Same memory bound as the original tile-slice spec in ~10 LOC vs. several hundred for a real slice path. True N×M slicing remains a follow-up if a poster-PDF need ever surfaces. (v0.35)

- [x] **TTL + LRU hybrid cache eviction**: `last_access_us` field added to `CacheEntry`; bumped on every `fw_cache_get_page` / `fw_cache_get_texture` hit and on worker-store success. Bytes-cap eviction loop now sorts outside-priority candidates oldest-first via a fileop-scope `LruVictim` GArray. The 1 Hz `g_timeout_add` GC layer is intentionally skipped: eviction-on-overflow already drops cold pages, and a separate idle GC would race the workers without measurable benefit. (v0.26)

- [x] **Hue-preserving recolor (smarter "Invert Colors")**: Replaces the bitwise-NOT 4×4 with a luminance-aware affine: compute BT.601 luma `Y` and add `(1−2Y)` to every channel, preserving each pixel's chromatic offset (R−Y, G−Y, B−Y). Red stays red, blue stays blue, but the lightness axis flips. Single `gtk_snapshot_push_color_matrix`, GPU-side, GSK clamps gamut for free. Configurable `recolor-light` / `recolor-dark` GSettings keys (the full zathura-style customization) remain a follow-up; the current implementation hardcodes the standard white↔black mapping. (v0.22)

- [x] **Per-instance MuPDF store size scaling**: `pdf_pick_store_size(path)` helper picks 16/32/64/128 MB based on `g_stat` of the file (under 5 / 20 / 100 MB / above). Both `fz_new_context` call sites (main + per-instance render context) use the scaled value. Worst-case is now 1 GB across all 8 contexts on heavy textbooks (down from "uniform 32 MB regardless of doc size", which both wasted RAM on novels and pinched on PDF/A-3 textbooks with embedded JPEG2000 + TrueType). bench-render p50 cold/warm confirms ~3× store-hit speedup. (v0.26)

### Tier 3: Investigation / measurement before commit

- [~] **Reconsider 8× `fz_open_document` model**: *Validated by measurement (v0.36); current model retained.* The pre-1.0 stress harness exercises the worst real-world memory cases this Tier 3 entry was hedging against:
  - `stress-multidoc` runs 10 `FwDocument` + `FwCache` instances *simultaneously* (50 sequential open/close cycles plus 10 held in parallel, all backends) and lands under 2 GB peak RSS even with ASan instrumentation overhead.
  - `stress-corpus-soak` walks every fifth page of all 7 corpus samples (PDF×2, DjVu, EPUB, MOBI, CBZ, CBR) and lands at 1.5 GB peak RSS.
  - `bench-render` reports a clean 3× warm/cold render-time speedup on Effective Java, confirming the per-instance MuPDF stores are doing their job at the v0.26-scaled sizes (16/32/64/128 MB).

  Reasoning: the 8-instance model's worst case is one open doc × 8 contexts × max 128 MB stores = 1 GB of stores, plus thumbs (~120 MB) and the 512 MB cache byte cap = ~1.6 GB ceiling. The original concern was 4 GB low-RAM laptops where that ceiling is 40% of RAM. On the development target (Brandon's 30 GB Fedora) and on any contemporary laptop with 16+ GB, the headroom is comfortable. The measured corpus never exceeds the cap.

  Decision: keep the current independent-document model. The clone-context refactor is a real architectural change with non-trivial threading risk (locks-callback contract, per-thread context lifetime, store-eviction semantics across cloned contexts) for a benefit that hasn't materialized. **Revisit if** an actually-memory-constrained target (Plato-style e-reader port, Flatpak sandbox memory limit, embedded distro) becomes a real deployment target; the roadmap entry stays as a tracked option.

- [~] **Per-thread-shared-context hybrid**: *Validated by measurement (v0.36); current model retained.* Sioyek's middle-ground (one parent context, `fz_clone_context` per render thread, per-`(thread, path)` document) has the same memory-savings rationale as the previous item; the same measurement reasoning applies. Adopting it would also lose the "per-instance lock means workers never wait on each other" property that makes the current model dead-simple to reason about. Tracked as a fallback if memory constraints ever push us off the 8-independent-document model.

## Phase 12: Stress-Testing & Debugging Suite
*Until we can break it on demand, every release is a guess. Build the harness that proves "still fast" and "still doesn't leak" before the borrows in Phase 11 land. Every item lives under `tests/` (currently doesn't exist) and is gated by a meson option so packagers don't pay the cost.*

### 12.1 Test infrastructure

- [x] **`tests/` tree + `meson_options.txt`**: `-Dstress=true` (default false) gates the harness build. Top-level `meson_options.txt` and `tests/meson.build` exist; `tests/stress/` is populated. The src layer was refactored into a `framework-core` static library so internal symbols (`fw_cache_*`, `fw_document_*`, etc.) are reachable to tests via `framework_lib_dep` without exposing them publicly. (v0.15)
- [x] **Corpus manifest**: `tests/corpus.json` holds the canonical sample list (default root `/home/bdkl/docs/Calibre Library/`, env override `FW_TEST_CORPUS_ROOT`). Tagged samples (`large`, `textbook`, `djvu`, `scanned`, `reflow`). Currently consumed by `stress-scrub` via argv; the manifest reader for fully manifest-driven tests lands as bench/soak tests come in. (v0.15)
  - **Correction (2026-09-13):** this box's default-root framing is historical. The shipped default corpus root is the repo's gitignored `.testfiles/` (set in `tests/stress/meson.build`; `FW_TEST_CORPUS_ROOT` overrides at runtime per invocation). The Calibre Library is only the ad-hoc debugging source.

### 12.2 Stress tests (the "can it survive abuse" set)

- [x] **`stress-scrub`**: opens a document headlessly via `FwDocument` + `FwCache` (no widget tree; `view_widget = NULL`). Simulates worst-case scrub: 0 → last page in 500 ms (50 steps × 10 ms), 5 × back-and-forth, 3 s settle. Asserts no crashes, peak RSS under `FW_STRESS_RSS_CAP_MB` (default 800 MB), workers drain to idle. **Verified clean across all six backends**: PDF, DjVu, EPUB, MOBI, CBZ, CBR, both natively and under `-Dsanitize=address`. The CBZ run (Berserk v25, 212 pages) peaks at 789 MB under ASan, confirming the bytes-aware cache cap below is genuinely needed for comic-heavy use. The CBR run (From Hell, 583 pages, RAR-streamed) renders very few surfaces during the test window; the streaming-RAR cost noted in `fw-document-cbr.c` is real. (v0.15)
- [x] **`stress-zoom-storm`**: pins a single page in priority and runs 50 zoom cycles across realistic zoom levels (25%–400%, alternating direction). Each cycle bumps `render_gen`, exercises the v1.4 `prev_surface` stash and the v1.5 texture-before-surface unref ordering. Peak RSS during transition is allowed to be high (a typical run hits ~1.2 GB on the Effective Java sample); the leak signal is **post-settle current RSS** read from `/proc/self/status` (not `getrusage`'s high-water mark). Cap is `FW_STRESS_RSS_CAP_MB` (default 1024 MB). Verified clean natively and under `-Dsanitize=address`. The post-storm RSS drops from ~1218 MB peak to ~660 MB, confirming the prev_surface lifecycle correctly releases transient memory. (v0.15)
- [x] **`stress-multidoc`**: Sequential 50 open/close cycles across the 6-format corpus + parallel 10-instance phase + reverse-order dispose. Caught a real leak on first run: `g_thread_pool_free(pool, immediate=TRUE, ...)` was discarding queued `RenderJob` structs without invoking their workers' free path. Fixed by switching to `immediate=FALSE` so workers drain the queue via the cancel-bail path. ASan-clean after fix. Registered in `meson test`. (v0.25)
- [x] **`stress-corpus-soak`**: Full-corpus walk: opens each of the seven canonical samples (PDF×2, DjVu, EPUB, MOBI, CBZ, CBR), pushes priority on every fifth page through the cache up to 200 pages per doc, asserts no crashes / no open failures / peak RSS under 1.8 GB. Registered with `meson test`; clean under ASan+UBSan. The `--max-time` and per-file timing JSON are deferred; the current shape is sufficient as a regression net for backend coverage. (v0.26)

### 12.3 Benchmarks (the "is it still fast" set)

- [x] **`bench-render`**: Cold + warm pass over an evenly-spaced span of pages on a single document (default 50, override `--pages` / `--stride` / `--zoom`). Reports n / mean / p50 / p95 / p99 / max in milliseconds plus total elapsed. The cache is intentionally bypassed: it measures backend speed, not cache effectiveness. Built but not registered as a meson test (latency benchmark, not pass/fail). The JSON-output + commit-keyed regression-diff layer is deferred; manual runs are sufficient until we have a CI gate to feed the diffs into. (v0.26)
- [x] **`bench-cache-hit-rate`**: Drives the cache through three synthetic scroll patterns (STATIC walk, CRUISING walk, SCRUBBING jumps) and reports hit ratio per pattern. Recorded trace files were dropped in favor of inline patterns: no recorder infrastructure, fully reproducible. Built but not registered with `meson test`. (v0.30)
- [x] **`bench-startup`**: Times each corpus sample's `fw_document_new_for_path` (open_ms) and the wait until `fw_cache_get_texture(0)` first returns non-NULL (first_paint_ms). Reports per-file timings as a table; built but not registered with `meson test`. Default corpus = the seven canonical samples; pass paths as argv to override. (v0.29)

### 12.4 Debugging setup

- [x] **Sanitizer build option**: `-Dsanitize=` array option in `meson_options.txt`, choices `address` / `undefined` / `leak` / `thread`. Forwarded to compile and link as `-fsanitize=` flags. ASan verified working on Brandon's Fedora; `-Dsanitize=undefined` and `leak`/`thread` require additional runtime libs (`libubsan`, `liblsan`, `libtsan`) not currently installed. `stress-scrub` runs clean under `-Dsanitize=address`. The `LSAN_SUPPRESSIONS` file (`tests/lsan.supp`) for known MuPDF/DjVu statics is still TODO; add it when leak detection is enabled. (v0.15 partial)
- [x] **`tests/scripts/debug.sh`**: gdb-batch wrapper with breakpoints from `framework.gdb` (`fz_throw`, `cache_entry_free`, `submit_next_jobs`) loaded; runs `./builddir/src/framework "$@"` with `GSETTINGS_SCHEMA_DIR` auto-set, prints multi-thread bt + registers on crash. Used for one-shot crash investigation. (v0.31)
- [x] **`tests/scripts/coredump-triage.sh`**: Non-interactive coredump capture. Resolves the dump via `coredumpctl dump --output` (rather than `coredumpctl debug` which interleaves its own info with gdb's output and breaks capture), then runs `gdb -batch` directly against the binary+core. Writes to `~/.local/share/framework/triage/<UTC-timestamp>/`: coredumpctl info, command line, full gdb session (multi-thread bt + registers + maps), and a per-thread bt slice. The custom `FwCache` pretty-printer is left as a placeholder for follow-up. (v0.32)
- [x] **Trace-domain matrix**: `tests/scripts/trace-replay.sh` parses `FW_DEBUG=1` output and emits an SVG timeline with five tracks: state bands (STATIC/CRUISING/SCRUBBING), zoom changes, worker start/done ticks, byte-cap eviction triangles. Pure bash + awk (no Python), reads from a file argument or stdin. (v0.33)
- [x] **`framework --self-test`**: Built only with `-Dstress=true` (new `FW_STRESS_BUILD` config define). Opens a known-good document (argv[2] override or hardcoded corpus default), drives the cache through the open path + a 12-step stride scrub, asserts page 0 paints within 5 seconds. Hash-baseline check from the original spec dropped: too brittle across MuPDF versions / platform fonts to be useful CI signal; the smoke gate checks the property that actually breaks on toolchain regressions (binary opens, page 0 paints, no crashes). Non-stress builds reject `--self-test` with exit 2 and a clear message. (v0.34)

## Phase 13: Layout & Reflow Architectures
*Structural shifts for specific formats beyond the single-canvas raster paradigm. Focus on rich aesthetics and format-specific native behaviors.*

- [~] **Foliate-Style Reflow Rewrite**: Native-GTK reflow for EPUB / MOBI / AZW3 / FB2 / TXT, bypassing MuPDF's fixed-layout engine for these formats. Design locked in `docs/foliate-rewrite.md`, which covers format scope (LIT/CHM/DOCX/RTF explicitly skipped), `FwReflowDocument` interface, `FwReflowView` GtkListView pattern, format-specific implementation notes for each backend, and a 6-phase shipping plan. Format-parsing canon: `.foliate-js/`'s `mobi.js` / `epub.js` / `fb2.js`. (Earlier patchnotes call this "Fractal-style", a slip renamed to "Foliate-style" in v0.51.0.)
  - [x] **Phase 1: `FwReflowView` + TXT backend** (v0.40.0). `FwReflowDocument` interface, `FwBlock` GObject, `FwReflowTocItem` GObject, `FwReflowDocumentTxt` backend with UTF-8 / UTF-16 BOM detection + Latin-1 fallback + Pango-escape, `FwReflowView` widget hosting `GtkListView` + `GtkSingleSelection` + `GtkSignalListItemFactory` driven by per-kind CSS classes, 720 px reading-column cap, extension-based dispatch in `fw-window.c` between the fixed-layout and reflow pipelines, `*.txt` + `text/plain` added to the file dialog. ASan + UBSan clean. Caught one transfer-full ownership bug on `gtk_list_view_new` during smoke test (see v0.40.0 patchnote).
  - [x] **Phase 2: `FwReflowDocumentFb2`** (v0.41.0; libxml2 rewrite v0.57.0). v0.41.0: GMarkupParser-based walker producing CHAPTER markers + nested HEADING + PARAGRAPH (with inline Pango markup) + BLOCKQUOTE + HR + IMAGE (resolved against `<binary>` base64 → `GdkTexture`). v0.57.0 swap: rewritten as a libxml2 tree walker mirroring foliate's STYLE / SECTION / POEM / BODY transform tables in C dispatch. Three-pass open (metadata → binaries → body); same inline-stack auto-close pattern as EPUB / MOBI; encoding declarations handled natively by libxml2. Bare `.fb2` only; `.fb2.zip` is a follow-up.
  - [x] **Phase 3: `FwReflowDocumentEpub`** (v0.42.0; libxml2 + nav.xhtml in v0.56.0). Original v0.42.0: libarchive ZIP read → container.xml → OPF → manifest + spine + `dc:` metadata; per-chapter XHTML walked through GMarkupParser into HEADING / PARAGRAPH / BLOCKQUOTE / CODE / IMAGE / HR / LI blocks; NCX → TOC; manifest images → `GdkTexture` hash keyed by resolved zip path and manifest id. v0.56.0 swap: chapter walker switched to libxml2's `htmlReadMemory` (tolerant of malformed XHTML, matches foliate's DOMParser); EPUB 3 `nav.xhtml` added as TOC fallback when NCX is absent or empty (foliate's `parseNav` ported to C). Tested clean on five Calibre EPUBs.
  - [x] **Phase 4: `FwReflowDocumentMobi`** (v0.52.0). PalmDB envelope + PalmDOC LZ77 + EXTH metadata, transcribed line-by-line from `.foliate-js/mobi.js` with explicit C guards mirroring foliate's accidental JS-runtime tolerance (LZ77 bad back-refs emit 0; trailing-data over-counts clamp to empty). Tag-soup balancer pre-pass handles MOBI's malformed HTML (orphan closes, unclosed voids, unquoted attribute values). Heuristic pagination kicks in at ≥ 800 blocks so 5 000-block MOBIs render immediately. Verified on three real Calibre MOBIs (Ryder-Hanrahan, Gemmell ×2). KF8 / AZW3 / HuffDic / MOBI image extraction / NCX TOC are deferred to follow-up slices.
  - [x] **Phase 5: `FwReflowDocumentAzw3` / KF8** (v0.55.0). KF8 boundary detection (combo MOBI/KF8 + pure AZW3); INDX parser ported from foliate's `getIndexData` (TAGX schema, bit-controlled variable-length tag values); SKEL + FRAG splice ported from `loadSection` to produce real HTML from the spliced sections. HTML walker switched to libxml2's `htmlReadMemory` (tolerant of malformed markup, matches foliate's DOMParser). Inline-tag-stack auto-close at block boundaries fixes `<a>`-wrapping-`<p>` markup. Verified on three real Calibre AZW3s (Wood, Krebs, Feeney). KF8 TOC now extracted via the NCX index (v0.67.0, see below); HuffDic compression remains untested-against-a-real-file (none in the corpus) but is decoder-hardened.
  - [x] **Phase 6: Polish** (completed v0.67.0). Search-hit highlight in the GtkListView (shipped in the v0.67.0 release commit, recorded as the v0.66.0 patchnotes entry; synchronous block-model search, markup-aware splice, F3/Shift+F3 cycling); font-size adjustment (Ctrl+ / Ctrl-); chapter sidebar, including **KF8/AZW3 NCX TOC** (v0.67.0; foliate `getNCX` port: NCX INDX + CNCX labels + `[fid,off]`→spliced-body-offset mapping + anchor injection) and **complete nested-navPoint EPUB TOCs** (v0.67.0); **"% read" progress indicator** (v0.67.0); **"Render as Fixed Pages"** fall-through-to-MuPDF toggle (v0.67.0; `prefer-fixed-layout` GSetting, re-opens the document).
- [x] **Comic Facing Pages (Left/Right)**: `FwView::facing_pages` GSettings boolean (F10, primary menu under Comic Layout). `recompute_layout` builds a `pair_partner[]` array with **aspect-ratio-based spread detection** (v0.27.1): page 0 is the standalone cover; pages with `w/h > 1.0` are pre-rendered spreads and stand alone, orphaning their natural partner so alternation resumes after; everything else pairs (1+2, 3+4, ...). The snapshot path centers each pair as a unit with a fixed gutter; `view_pair_first` is consulted by `fw_view_get_current_page` so the header label tracks the lower-numbered page of the active pair. Mismatched page heights handled: pair height = max(h0, h1). Click-to-doc mapping (`fw_view_widget_to_doc`) walks both pages of the row before falling through. (v0.27, spread detection v0.27.1)
- [x] **Manga Mode (Right-to-Left)**: `FwView::manga_mode` GSettings boolean (F4, primary menu). When on, Left Arrow advances to next page and Right Arrow goes to previous (RTL reading order). Combined with facing-pages, also flips left/right within each pair so the lower-numbered page sits on the right. Pure scroll behavior unaffected when facing-pages is off; only directional page-nav keys swap. (v0.27)
- [x] **Webtoon Mode (Infinite Canvas)**: `FwView::webtoon_mode` GSettings boolean (F5, primary menu). Drops `PAGE_GAP` to zero in `recompute_layout` so vertically-laid-out long-strip comics stitch into a seamless single canvas. No-op when facing-pages is also active. (v0.27)

## Phase 14: UX Polish (The "Sumatra Clone" Pass)
*Features identified across reference repositories, translated into native GTK/GNOME idioms.*

- [x] **Smart Text Selection (from SumatraPDF)**: Implemented via a `select_at(page, x, y, FwSelectGranularity)` interface method backed by MuPDF's `fz_snap_selection` against the v0.18 cached `fz_stext_page`. The view's existing `on_click_pressed` handler branches on `n_press`: 2 = word, 3 = line. Multi-press takes priority over link clicks (user intent is selection, not nav). DjVu and CBR backends return FALSE; drag selection still works on DjVu, CBR has no text. Sumatra's `FindClosestGlyph`/`SelectWordAt` pattern was the conceptual reference; the implementation uses the equivalent MuPDF builtin since fz_snap_selection does the same thing the canonical way. (v0.19)
- [x] **Auto-Reload (from SumatraPDF / Zathura)**: `GFileMonitor` attached to the open document path; reacts to `CHANGES_DONE_HINT` and `CREATED` events with a 200 ms debounce, saves state via `fw_state_save`, calls `fw_window_open_file` again with the same path, restores scroll via the existing deferred `restore_state_tick`. `AdwToastOverlay` was added to the window content tree to host an `AdwToast` ("Document updated") on each reload. `WATCH_HARD_LINKS` flag covers atomic-rename editors. Backend-agnostic: DjVu and CBR get auto-reload for free even though the design driver was the PDF/LaTeX flow. (v0.21)
- [x] **Margin Cropping (from Plato / Sioyek)**: Auto-detect via the v0.18 cached `fz_stext_page`: union of all char bboxes gives the content rect, ratio'd against the page size for fractional margins. Applied uniformly across every page (assumes uniform margins, which holds for technical PDFs; user can toggle off if a doc has variable margins). `recompute_layout` shrinks page sizes by the crop factors; the snapshot path draws the full texture offset+clipped so content fills the cropped rect. `(page, frac)` anchor preservation across the layout change. Toggle: `F6`, primary menu, GSettings-backed. PDF (and all MuPDF-routed formats including EPUB/MOBI) supported; DjVu/CBR return FALSE from `get_content_bbox`; the toggle has no effect on those. (v0.25)
- [x] **Visual Ruler / Reading Mark (from Sioyek)**: Two semi-transparent black `gtk_snapshot_append_color` rects above and below a ~56-px clear band tracking mouse Y, gated by a `reading-ruler` GSettings boolean (default off). Toggleable via the **Reading Ruler** primary-menu entry or the **F8** keyboard shortcut. The shortcut is documented in the in-app Keyboard Shortcuts dialog and in `README.md`. Setting persists; menu checkmark and F8 stay in sync via `g_settings_create_action`. (v0.23)
- [x] **Interactive Loupe / Magnifying Glass (from YACReader)**: `gtk_snapshot_push_rounded_clip` (corner radius == half side = circle) + scale-around-cursor transform + re-append the cached page texture inside the clip + thin border. Toggleable via primary-menu "Magnifying Loupe" or **F7** shortcut, gated by the `loupe` GSettings boolean. 80 px radius, 2.5× zoom, both hardcoded for simplicity. Documented in README and the in-app Keyboard Shortcuts dialog. (v0.24)
- [x] **Fit-width page-size normalization** (v0.69.0). Fit-width keys off the median body-page width (cover and spreads excluded, via aspect ratio or the CBR filename signal) instead of the current or widest page, so an anomalous cover or a centerfold no longer shrinks the rest of the document. Computed for free in `recompute_layout`'s existing per-page loop. CBR (whose pages default to the cover's size at open, RAR being a sequential stream) learns real per-page dimensions via a one-shot background probe that emits the new `FwDocument::geometry-changed`, prompting a relayout and re-fit. Backend-agnostic (PDF / DjVu / comics / XPS).

### Explicitly NOT borrowing

- **Sumatra**: tile-as-default rendering (only as fallback per Tier 2); Win32-anything (`UpdateBitmapColors`, `CRITICAL_SECTION`, `HBITMAP`, GDI paint paths); `Func1<>` callback templates; `EngineEbook`/`EngineChm`/`EngineImages`/`EnginePs` (out of scope per spec §13).
- **Zathura**: girara UI; vim keybindings; per-page widget model (our single-canvas paint is a deliberate choice); `epub.css` user stylesheets.
- **Sioyek**: Qt5/QML stack; OpenGL textures (we use `GdkTexture` + `gtk_snapshot_append_texture`); PhD-research features (custom highlights, ruler mode, portal-style links).
- **Plato**: e-ink-specific UI; `framebuffer/` direct-to-fb rendering; single-threaded `Rc<Context>` model (loses our parallelism).
- **mupdf-gl**: single-threaded design; in-tree custom UI toolkit.

## Phase 16: Typography Pillars (parked, superseded)
*Native-engine typography refinements for the `FwReflowView` pipeline. Started, then superseded by the Phase 17 WebKit pivot, which gets most of this as CSS for free. Pillar 1 is preserved on a branch in case client-side hyphenation outside a browser engine is ever wanted again.*

- [~] **Pillar 1 (en_US hyphenation).** Knuth-Liang trie over the vendored hyph-en-us patterns. Built, ASan-clean, verified on real EPUB block text, then parked on `parking/phase-16-hyphenation` (commit `88d2e72`). The WebView path hyphenates via CSS `hyphens: auto`.
- Remaining pillars (OpenType features, themes, measure / column width) were not started on the native pipeline. On the WebKit foundation they become CSS the engine handles natively, and the reading-typography slice shipped there in v0.71.0 (see Phase 17 below).

## Phase 17: WebKit Reflow Renderer
*Replace the `FwReflowView` block-model renderer with a `WebKitWebView`, keeping the foliate-js-derived parsers. Incremental cutover: EPUB first, then MOBI / AZW3, then FB2, then TXT. Once all four are on WebKit, `FwReflowView` and the renderer halves of each backend get deleted. Rationale and the full step plan are in the v0.68.0 patchnote.*

- [x] **EPUB via WebKitGTK 6.0** (v0.68.0): `FwWebView` widget; `produce_html` on the EPUB backend (spine stitch + `framework-img://` scheme + reading CSS); per-format dispatch in `fw_window_open_reflow`; TOC / search / scroll routing; `webview_pos` reading-position persistence.
- [x] **EPUB reading typography + themes** (v0.71.0): `EPUB_READING_CSS` exposes `:root` custom properties; `fw_webview_set_reading_style` pushes font family / size / line-height and theme colors live via JS. Serif default (Crimson Pro); Light / Sepia / Kanagawa-Dragon Dark / Follow-System themes (`reading-theme` enum, AdwStyleManager-driven for system); bundled-font picker + theme dropdown in Reading Settings; Ctrl+ / Ctrl- size shortcuts routed to the WebView. This is the Phase 16 typography work realized as CSS.
- [x] **MOBI / AZW3 `produce_html`** (Phase 17.2, v0.72.0): the KF7/KF8 reconstructed HTML (with TOC markers) is stitched and handed to the WebView; MOBI/AZW3 inherit the v0.71 typography + themes. Shared `fw-reflow-html` module (reading CSS, find-body, script-strip, img-rewrite via a resolver callback); parser retains raw image bytes; img refs resolved for KF7 zero-padded `recindex` and KF8 base-32 `kindle:embed:`; EXTH-only cover emitted as a synthetic section.
- [x] **FB2 `produce_html`** (Phase 17.3, v0.73.0): a recursive FB2-XML-to-HTML emitter (sections with id anchors, titles/subtitles to headings by depth, paragraphs, inline emphasis/strong/code/sub/sup, poems/verses and citations to blockquotes, empty-line to `<hr>`, `<image>` to `framework-img:`). Parser retains the xmlDoc + raw `<binary>` bytes; reuses the shared `fw-reflow-html` reading CSS.
- [x] **TXT `produce_html`** (Phase 17.4, v0.74.0): reuses the blank-line paragraph split, emits a `<p>` per paragraph (hard newlines to `<br>`), wrapped with the shared reading CSS. Last reflow format on WebKit.
- [x] **Markdown (`.md`) via WebKit** (v0.75.0): net-new format. `FwReflowDocumentMd` runs the file through vendored md4c (MIT, GitHub dialect: tables, task lists, strikethrough, autolinks) to HTML, with `MD_FLAG_NOHTML` to block raw-HTML/script injection; shared reading CSS extended (theme-adaptive tables / code / task lists). Local images + code syntax highlighting are follow-ups.
- [x] **Delete `FwReflowView`** (Phase 17.5a, v0.76.0): the block-model GtkListView renderer is removed now that every format is on WebKit. `fw-reflow-view.{c,h}` deleted; `fw-window.c` unified on the single `"webview"` reflow path (dual stack pages, parallel nav/search/save branches, and the `reflow_hits` / `reflow_active` / `reflow_search_*` / `on_reflow_page_changed` machinery all gone). `FwReflowSidebar` retained.
- [x] **Strip the block-model machinery** (Phase 17.5b): drop the now-unused `get_block_model` / `get_image` / `find_block_by_anchor` vtable slots, `fw_reflow_document_search`, the `FwBlock` / `FwReflowHit` types, and each backend's block-building walk. Entangles with the live `produce_html` path in EPUB / MOBI (one parse loop feeds both), so it needs a careful per-backend separation and visual verification. `stress-reflow.c` (the only block-model API consumer) gets rewritten to assert on `produce_html` output instead.
- [x] **Security tightening** (Phase 17.x, v0.78.0): all three items closed. (1) The Landlock EXECUTE drop is restored behind path-beneath allows for the WebKit helper dir (pkg-config-derived at build, distro-layout fallbacks at runtime) plus the loader dirs; all-or-nothing ruleset build falls back to MAKE_*-only if the helper dir is missing, and `FW_NO_LANDLOCK=1` is the debugging escape hatch. (2) HTML emit now scrubs active content: `<iframe>`/`<object>`/`<embed>` stripped with `<script>`, all `on*` attributes removed, `javascript:`-scheme URL attributes removed (whitespace-tolerant scheme parse); `stress-reflow` asserts it with a synthetic hostile EPUB. (3) The bubblewrap sandbox question is settled, not deferred: a probe proved our own Landlock ruleset (which denies mount-topology changes to all children) is what breaks bwrap, so the two are mutually exclusive; decision is Landlock stays (it covers the in-process MuPDF/DjVuLibre/libarchive parsers), WebKit sandbox stays disabled, rationale documented in `main.c`.
- [x] **Publisher CSS + cross-chapter links** (Phase 17.x, v0.79.0): shipped, closing Phase 17. Publisher stylesheets are served by zip path through `framework-img://<doc-id>/res/<path>` (one scheme rather than the planned `framework-css:`; same-origin is required for `@font-face`, and hierarchical paths let relative `url()`/`@import` resolve natively with zero CSS rewriting), collected/deduped from chapter heads, emitted ahead of the reading CSS whose body rules now carry `!important` so theme/typography stay user-sovereign; gated by a live `publisher-styles` toggle (default on). EPUB font de-obfuscation shipped exactly as specced (both algorithms; keys from the now-tracked `package@unique-identifier` linkage and UUID identifier; verified on Gone Girl + a synthetic IDPF round-trip). Cross-chapter links: chapter ids namespaced `sN-*`, hrefs rewritten to in-doc fragments, TOC anchors translated to DOM ids (this fixed outright-broken EPUB TOC navigation), MOBI `filepos` and KF8 `kindle:pos` links repaired (fragment table exported from the parser), FB2 note links emitted as real anchors. A `decide-policy` hook keeps the stitched book from being navigated away (external links open in the browser) and a WebKit content filter blocks all remote subresource fetches. Deferred follow-ups (both shipped in v0.82.0, closing them out):
  - [x] **KF8 flow CSS** (v0.82.0). The MOBI parser now reads the FDST record (KF8 header offset 192) and slices the auxiliary flows out of the decompressed stream before the SKEL+FRAG splice (they used to be discarded). The MOBI backend serves each as `flow/<i>.css` through the existing `framework-img://<doc>/res/` scheme, hoists the per-section `<head>` `kindle:flow:<id>` stylesheet links (base-32 id → flow index) into the stitched shell as `class="fw-pub"` links ahead of the now-id-tagged reading CSS, and implements `get_resources`. Verified on real AZW3s (Spam Nation, ACOMAF: two real stylesheets each) and ASan-clean; KF7 `.mobi` unaffected (no flows). The reading CSS keeps its `!important` sovereignty and the `publisher-styles` toggle now works on KF8 too.
  - [x] **Dark-theme color transformation** (v0.82.0). `fw_webview_set_dark_transform` injects a Calibre-style pass (gated on a dark reading theme) that inverts the *lightness* in HSL (keeping hue and saturation) of author-set light backgrounds (→ dark) and dark text (→ light), leaving correct-for-dark colors untouched. Two-pass (read all computed colors, then apply) to avoid layout thrash; idempotent and reversible via a `data-fw-dark` tag; re-runs on theme change and the publisher toggle. Applies to every reflow format (EPUB + KF8).

## Phase 15: The 1.0 Release (Concrete)
*Getting it out the door. Moved to the end after the 0.x sprint outgrew its original landing slot; Brandon explicitly does not want flathub submission until the rest of the roadmap is closed out.*

- [x] **Application Assets** (2026-07-29). The `.desktop` file was already complete and passes `desktop-file-validate` clean; the gap was the artwork. The scalable app icon was still painted in Adwaita blue (`#3584e4`/`#1a5fb4`) three releases after v0.80.0 dropped libadwaita, so it was repainted in the app's own Kanagawa Dragon set (`dragonBlack0` base, `dragonBlue2` frame and heading rule, `dragonWhite` page) with a hairline accent edge so it still reads against a dark dock. `data/icons/hicolor/symbolic/apps/` was an empty directory: it now holds `io.github.virinvictus.framework-symbolic.svg` (the `-symbolic` suffix is what makes GTK recolour it), a single-colour folded page on the 16px grid inside the conventional 2px margin, whole-pixel rules, and no outer frame because the frame collapses into the page edge at that size. `data/icons/meson.build` installs the symbolic icon alongside the scalable one. `logo.svg` carried a copy of the same artwork and had drifted to the old blue; it now pulls the icon in through a nested `viewBox` so the two cannot diverge again.
- [x] **AppStream Metadata**: `data/io.github.virinvictus.framework.metainfo.xml.in` passes `appstreamcli validate --no-net` clean, with description, categories, launchable, content rating, and the recommends/supports blocks. The `<releases>` history was reconciled on 2026-08-08: it had run 0.6.0 through 0.12.0 while `meson.build` read 0.82.0, roughly seventy releases behind. The **curation policy is now recorded in a comment above the block**: milestones only, never every point release, and never a version that has not shipped. Seventeen entries now span 0.6.0 to 0.82.0, each one a change a reader would actually notice.
  - Two claims this line previously carried were wrong and are corrected here. There was **no phantom `1.0` entry** to delete (checked against the file's full git history; one was never written), and the file **does not carry three screenshots** (the `<screenshots>` block is still the original commented-out placeholder). Screenshots remain genuinely outstanding for the 1.0 push, and `data/screenshots/` does not exist yet.
  - *(Superseded 2026-09-04 by the Screenshots box below: the block is wired with four real captures and `data/screenshots/` exists.)*
- [x] **Screenshots**: Wired 2026-09-04: the `<screenshots>` block is uncommented with all four real captures (`reading.png` featured/default, `contents.png`, `search.png`, `reflow.png`) pointed at stable raw GitHub URLs on `main` with honest captions, and `appstreamcli validate --no-net` passes. The URLs resolve on GitHub's side as soon as the branch pushes (the captures themselves are already tracked); if a future recrop is wanted, Flathub prefers 16:9 and these are 1500x980; the note in the metainfo records the 1500x844 target. (v0.83.1)
- [x] **Flatpak Manifest**: Built, installed, and run end-to-end for the first time on 2026-09-04 (all modules from source under `org.gnome.Platform//50`, launched via `systemd-run --user --scope` per the memory note: no OOM events, no re-open-trigger trip; the 901-page Effective Java PDF rendered with state restore, verified by screenshot). Three manifest-level fixes came out of the first real build: (1) the skip-list staled in v0.39 was replaced (Stage 0) and a 128x128 PNG icon was added with the scalable/symbolic SVGs gated behind `-Dflatpak=false`, because both the appstream-compose step and flatpak's export icon-validator read icons via GdkPixbuf, and neither the Sdk nor a current Fedora host ships an SVG pixbuf loader; one unreadable icon failed the whole build ("file-read-error" at compose, "Format not recognized" at export); (2) a `glib-compile-schemas` post-install step, without which the app aborted at startup (schema present as XML, cache never compiled; `gnome.compile_schemas()` only serves in-tree dev runs); (3) `appstreamcli compose` in the Sdk validated cleanly once the icon was readable. Local install: `flatpak run io.github.virinvictus.framework`. The Flathub `type: git` + `tag:` swap still rides the 1.0.0 tag. (v0.83.1)
- [x] **Permissions Audit**: Verdict (2026-09-04): the manifest's `finish-args` are tight and complete; no changes. No network share (matching the offline-only reflow content filter), display via `--socket=wayland` + `--fallback-x11`, GPU via `--device=dri`, `--share=ipc` for the WebKit/GTK shared-memory path, and three read-only xdg shortcuts for CLI invocations; everything else reaches the app through portals (FileChooser/OpenURI/Print are auto-wired, and the theme reader goes through `org.freedesktop.portal.Settings`, which sandboxes can always reach; no `--talk-name=` flags). Per-app GSettings and `XDG_DATA_HOME` state land in the sandbox's own dirs; auto-reload's `GFileMonitor` rides the document-portal grant. The spec §9.1 prose and the manifest agree (both say the xdg shortcuts are read-only). (v0.83.1)
- [x] **Tag 1.0.0 & Release** *(Brandon-gated per AUDIT_THREE Stage 5 and the §5.10/§5.12 tag policy; the manifest's `type: git` + `tag:` swap rides the tag.)*
  *(DECIDED 2026-09-12 (Brandon): cut v1.0.0 now; forward-only anchor with an exemption note for the ~20 untagged releases (0.6.0-0.83.1); the manifest's git+tag swap rides the tag. SHIPPED 2026-09-13: v1.0.0 cut on the release commit it annotates (annotated tag, message = the 1.0.0 patchnotes entry verbatim), the manifest now sources that tag, and the stress suite ran 7/7 green on the release tree.)*

## Phase 18: Hyprland-Leaning Design
*Brandon moved his desktop from GNOME Shell to Hyprland (a Wayland tiling compositor). This phase is purely additive, filling gaps that were already latent under a floating window manager and only now visible under tiling. Nothing here removes a GNOME affordance or regresses floating-window behavior. Grounded in a source audit of `src/fw-window.c`, `src/fw-view.c`, `src/fw-application.c`, and `data/`.*

*Direction note (Brandon, 2026-07-09): the portfolio goal has since moved past "runs politely under Hyprland" to "fully belongs on Hyprland," which means leaving libadwaita behind. For Framework that lands as Phase 19, which starts with a decision gate (Brandon is also considering a Zig rewrite; see there). This phase's audit items stay valid on either path: they are toolkit-agnostic geometry, keyboard, and portal work, and they carry over as Phase 19's acceptance criteria. Only this phase's keep-adwaita framing is superseded.*

### Tiling-first geometry

- [x] **Live fit-width/fit-page recompute on resize (v0.81.0).** Both fit modes now track the viewport. A `fit_page_active` flag mirrors `fit_width_active` (both cleared in `set_zoom`, re-armed by their callers); the scroll's h/v adjustments' `"changed"` signal (page-size tracks the viewport extent) drives a 130 ms-debounced `refit_after_resize` that reapplies the active fit when the viewport dimensions actually changed. The dim-equality guard makes a zoom-triggered `"changed"` a no-op, so there's no feedback loop and no resize-storm on the render pool (the debounce coalesces the storm rather than querying `SCRUBBING`).
- [x] **`GDK_TOPLEVEL_STATE_TILED` awareness in the spread auto-grow path (v0.81.0).** `maybe_resize_for_spread` now checks `gdk_toplevel_get_state` (via `gtk_native_get_surface`) for `GDK_TOPLEVEL_STATE_TILED` alongside the existing maximized/fullscreen guard, so spread auto-grow is a no-op while tiled and no longer issues a size request the compositor owns.
- [x] **TOC sidebar never squeezes the page (obsolete after de-adwaita; verified Hyprland 0.55.4, 2026-07-17).** This item's premise (an `AdwOverlaySplitView` that squeezes the document side by side, wanting an `AdwBreakpoint` to collapse it on narrow tiles) went away with v0.80.0: the sidebar is now a *floating* `GtkRevealer` in a `GtkOverlay` (F9, click-outside dismiss) that overlays the page and never reallocates it, which is exactly the narrow-tile behavior the breakpoint would have provided. No breakpoint needed.
- [x] **Quarter-tile dialog audit (premise obsolete; verified Hyprland 0.55.4, 2026-07-17).** The `AdwDialog`-embedded-in-the-window / bottom-sheet-fallback concern went away with v0.80.0: the three dialogs (Reading Settings, Document Properties, Keyboard Shortcuts) are now modal transient `GtkWindow`s. Verified live that Hyprland floats all three as their own windows (491×560 / 480×560 / 520×640) with the main window still tiled, so a narrow tile never squeezes or clips them. No crash opening any of the three.
- [~] **Continuous-scroll short-height check (no-crash verified; pixel confirmation still Brandon's).** Launching and driving the fixed-layout and reflow views at short-height tiles is crash-clean, and the visible-range math (`fw_view_snapshot`, `fw-view.c:574-587`) is viewport-height-relative by construction. The remaining piece is a genuinely visual one I can't do headlessly (no pixel readback): eyeball the reading ruler (F8) and loupe (F7) overlays at a ~300 px-tall tile to confirm they don't assume a tall viewport. No code change expected.

### Keyboard-first operation

- [x] **Shortcut-table completeness audit (re-run 2026-07-17).** The accelerator table (`fw-application.c`) and the Keyboard Shortcuts dialog rows (`fw-window.c`) stay a 1:1 match: comic layout toggles, search navigation, reading overlays, rotation, and printing are all bound and documented, and the new F12 "Hide chrome" toggle (v0.81.0) was added to both in the same change. No gaps. Re-run after any future feature lands.
- [x] **Vim-style `j`/`k`/`gg`/`G` bindings: evaluated, not adopted (decision recorded).** Considered as part of this phase, since tiling-WM users skew toward keyboard-heavy workflows, but `CLAUDE.md`'s scope discipline explicitly excludes vim bindings, and Phase 14's own "Explicitly NOT borrowing" list already declines Zathura's vim keybindings by name. Recording the decision here rather than silently skipping it: Arrow keys, Page Up/Down, Home/End already cover the same navigation surface, and a second binding layer would cut against a stated non-goal. Not doing this.
- [x] **Distraction-free windowed mode (no-chrome toggle) (v0.81.0).** New `win.toggle-chrome` action (F12, mnemonic sibling of F11) hides the `GtkHeaderBar` titlebar and, if open, the floating TOC (remembering it was open so the same key restores both), without leaving the windowed/tiled state. Additive: F11 fullscreen is untouched. Listed in the Keyboard Shortcuts dialog under View.

### GNOME-session independence

- [x] **No `org.gnome.desktop.*` schema reads (re-verified 2026-07-17).** `grep` of `src/` confirms zero `g_settings_new("org.gnome...")` calls. Since v0.80.0 dark/light theming goes through `fw-theme.c`'s `org.freedesktop.portal.Settings` reader (`notify::dark`), not the retired `AdwStyleManager`; it is portal-backed and desktop-agnostic. The only GSettings schema Framework reads is its own (`io.github.virinvictus.framework`).
- [x] **Reflow CSS font fallback chain: safe under Hyprland (verified 2026-07-17).** The shared reading CSS chains `'Crimson Pro', Georgia, 'Times New Roman', serif`, and `fw-fonts.c` registers the bundled font dirs with FontConfig independent of any GNOME first-run provisioning. Reflow rendering exercised on real EPUB/AZW3/MOBI in this session's Hyprland runs (text laid out correctly, no missing-font fallback boxes). The bundle-registration path is desktop-agnostic; nothing GNOME-specific in it.

### Wayland/Hyprland integration

- [x] **App ID / `.desktop` basename match (verified live, Hyprland 0.55.4, 2026-07-17).** `hyprctl clients` reports the window `class` as exactly `io.github.virinvictus.framework`, matching `APP_ID` and the `.desktop` basename, so a Hyprland `windowrulev2 = ..., class:^(io.github.virinvictus.framework)$` rule targets it correctly.
- [ ] **Fractional-scaling re-verification under Hyprland (Brandon's bench; needs a scale change).** The render-scale-matches-surface-scale fix shipped in Phase 2 (`fw_cache_set_scale_factor`), validated under Mutter; the plumbing is scale-factor-driven and desktop-agnostic (unchanged since). Can't verify headlessly: the dev machine's `eDP-1` is at `scale: 1.00`, and confirming crisp rendering at 1.25×/1.5× means changing the display scale (a whole-session rescale) and eyeballing sharpness, which is a Brandon task. This is the one open Phase 18 item that genuinely needs a human at the display.
- [x] **Portal usage: conformant (verified 2026-07-17).** File open (`gtk_file_dialog_new`) and external-link launch (`gtk_uri_launcher_new`) are both portal-mediated GTK4 APIs; `grep` confirms no legacy `GtkFileChooserDialog` in the tree.
- [x] **`xdg-activation` smoke test (verified Hyprland 0.55.4, 2026-07-17).** Launched from a terminal; `hyprctl activewindow` reports the Framework window as active (`focusHistoryID: 0`) immediately on map, so it raises and focuses correctly rather than opening unfocused behind the launcher. GTK4/Wayland's activation-token handling works as expected under Hyprland.

### CSD posture

- [x] **`gtk-decoration-layout` / hidden-buttons sanity check (verified 2026-07-17; premise softened by de-adwaita).** The point is now moot by construction: since v0.80.0 the flat `GtkHeaderBar` sets `gtk_header_bar_set_show_title_buttons(FALSE)` unconditionally (the compositor owns window controls; Ctrl+Q quits), so Framework renders *no* title buttons regardless of what `gtk-decoration-layout` resolves to. It therefore can't be broken by a missing `org.gnome.desktop.wm.preferences`. Launched clean on Hyprland with no crash. (That schema does happen to be installed on this box via the GNOME-fallback session, so the truly-absent path isn't exercised here, but Framework reads neither it nor the decoration layout in any load-bearing way.)
- [x] **No SSD reliance (verified live, Hyprland 0.55.4, 2026-07-17).** Post-de-adwaita the window is a stock `GtkApplicationWindow` with a plain `GtkHeaderBar` (client-side decorations); no server-side-decoration assumption anywhere in `src/`. `hyprctl` confirms the window renders CSD with no crash and no missing controls.

---

## Phase 19: Hyprland-Native Shell (De-adwaita, or the Zig Rewrite; post-1.0, decision gate first)

*Portfolio direction change (Brandon, 2026-07-09): the goal is an app that fully belongs on Hyprland, which for the rest of the portfolio means dropping libadwaita while keeping GTK4, with Colophon as the pilot (its roadmap, Phase 6). Framework has an extra fork Brandon put on the table the same day: he was considering rewriting Framework in Zig.*

*Resolution (2026-07-16, shipped v0.80.0): the Zig rewrite is **deferred, not chosen**: Framework stays C17/GTK4 and Path A shipped. The original "nothing starts before Phase 15" sequencing was overridden: de-adwaita landed **before** the 1.0 release so 1.0 goes out already Hyprland-native rather than as a libadwaita app.*

- [x] **Decision gate: Zig rewrite go/no-go; verdict: no rewrite (deferred).** Keeping the working C17/GTK4 app (with its shipped Flatpak and WebKitGTK reflow path) beat a rewrite whose cost landed against a moving, feature-complete target. The Zig option stays on the table as a much-later possibility, not a near-term plan; it would need its own research pass and spec if ever revived.
- [x] **Path A (no rewrite): de-adwaita the C17 codebase (v0.80.0).** libadwaita dropped, plain GTK4 kept. New `fw-theme.c` owns a portal `org.freedesktop.portal.Settings` `color-scheme` reader (dark default, live `SettingChanged`) plus the two CSS providers; new `data/style.css` is the owned Kanagawa Dragon/Lotus stylesheet at `PRIORITY_USER + 1`. Every `Adw*` replaced: `AdwApplication`/`AdwApplicationWindow` → `Gtk*`; `AdwHeaderBar` → a flat `GtkHeaderBar` titlebar with hidden window buttons (Ctrl+Q quits); `AdwOverlaySplitView` → a **floating** `GtkOverlay`+`GtkRevealer` TOC (F9, click-outside dismiss) that never squeezes the page; `AdwToast` → an owned bottom-center revealer; the three `AdwDialog`s → modal `GtkWindow`s built from owned `GtkListBox` boxed-list rows (new `fw_dialog_new`/`fw_pref_group`/`fw_value_row` helpers); `AdwAlertDialog` → `GtkAlertDialog`; `AdwAboutDialog` → `GtkAboutDialog`; `AdwStatusPage` → an owned centered box. `grep -ri adw src/` is clean; the binary no longer links libadwaita. No behavior regression under GNOME; the look changed, not the function.
- [ ] **Path B (rewrite): fold this phase into the rewrite's spec.** Not taken (Path A shipped). Retained only as the shape a future Zig rewrite would follow.
- [x] **Either path: Phase 18's audit items are the verification tail.** Portal dark/light, hidden-button CSD, and the tiling-friendly floating sidebar are exercised by the v0.80.0 migration. The three Phase 18 code items (live fit-recompute on resize, `GDK_TOPLEVEL_STATE_TILED` spread guard, no-chrome toggle) all landed in v0.81.0, and the audit tail was closed out on real Hyprland 0.55.4 (2026-07-17): fit-recompute confirmed by watching the zoom track live width changes, the spread guard by a GTK probe showing `gdk_toplevel_get_state` reports `TILED` for a tiled window (Hyprland also flags it `MAXIMIZED`, so the pre-existing guard already covered it), floating dialogs, correct window class, and launch focus all verified. Only two Phase 18 items stay open, both needing a human at the display: the short-height overlay eyeball and fractional-scaling sharpness at 1.25×/1.5×.

## Audit Findings (code review, post-reflow-search)
*From the full-codebase audit after the reflow-search work. The codebase is in good shape; these are refinements, not rot. Items marked done were applied during the audit pass; the rest are tracked for when they're worth the change. None are blockers.*

### Remaining (lower priority; none are blockers)
- [ ] **Split `fw-window.c` (2,934 lines at the final-audit pass; 2,936 after the v0.83.0 dialog-helpers extraction; 2,551 when this box was written, 3,030 at the Phase 20 sweep)**: cleanly sectioned but large. The dialog/row helpers moved out in v0.83.0 (`fw-dialog-widgets.c`); remaining extraction candidates are the ~400-line `build_ui` constructor (→ `build_header_bar` / `build_search_bar` / … helpers) and the action handlers. Cohesive as-is, so this is polish. (Explicitly deferred in v0.67.0: high churn / low value, best done alongside the Phase 15 1.0 restructuring.)

### Done in v0.67.0 (the rest of the audit list + format/feature items)
- [x] **DjVu `get_text` rectangle filtering**: selection now copies only the words inside the rect (DjVu bottom-left pixel space, y-flipped) instead of the whole page. Coordinate convention is DjVu's documented one; precision worth an in-app confirm.
- [x] **FB2 body `<title>` metadata fallback**: fills the title when `<title-info>` is absent.
- [x] **EPUB NCX parent entries**: nested navPoints now flush at `<content>`, so parent (section) entries reach the TOC in reading order (the leaf-only gap is closed; the associated leak was fixed too).
- [x] **`.fb2.zip`** support (libarchive extract of the inner `.fb2`).
- [x] **AZW3 / KF8 NCX TOC** (see Phase 13.1 Phase 6).
- [x] **Coalesced redraw scheduling**, **lockless cache-field reads removed**, **`RENDER_BYTES_CAP` hoisted to file scope** (`fw-cache.c`).

### Done in the audit pass (carried by v0.67.0)
- [x] **Perf (tier 1): removed `set_priority` per-tick allocation churn** (`fw-cache.c`). Replaced the keep-set `GHashTable` (rebuilt on every scroll tick) with a linear membership scan over the ≤64-page priority window, and dropped the per-call `to_remove` array by stealing parsed entries during iteration. Only the conditional byte-cap `victims` array remains, allocated solely when over cap. Verified clean under ASan (`stress-scrub` exercises both eviction tiers under a tight cap).
- [x] **Perf (tier 2): search overlay is now zero-copy** (`fw-view.c::fw_view_snapshot`). Scans `fw_search_peek_hits` and filters by page inline instead of allocating a per-page GArray every frame; removed the now-dead `fw_search_hits_for_page`.
- [x] Added missing `#include <math.h>` to `fw-cache.c` (`sqrt`/`fabs` resolved only via transitive GTK includes).
- [x] Removed dead `last_priority_time` field + write + misleading comment from `fw-cache.c`.
- [x] Corrected the inaccurate `fw_search_peek_hits` doc comment.
- [x] **Security: hardened the MOBI record-offset table** (`fw-mobi-parser.c`). Offsets are read straight from the file and were unvalidated; a non-monotonic table made `roff[i+1] - roff[i]` underflow to a huge `gsize`, defeating the length-relative bounds checks (notably the HuffDic decoder) and allowing an out-of-bounds read on a crafted MOBI. Now rejects any non-monotonic or out-of-range table. Verified valid KF7/KF8 files still open unchanged via `stress-reflow`.
- [x] **Leak: fixed NCX `cur_src` overwrite leak** (`fw-reflow-document-epub.c`). Nested navPoints overwrote the content src without freeing the prior value, leaking once per nested entry (~28 KB on a deep TOC). Caught by the new ASan-capable `stress-reflow`, the reflow pipeline's first automated leak coverage.
- [x] Test suite: reproducible `.testfiles/` corpus + shared `corpus-root.h` / `stress-util.h`, new `stress-reflow` target, deduped helpers, trimmed unused includes.

### Reviewed
- `fw-document-pdf.c` is clean: threading model, `fz_try/catch` discipline, `fz_cookie` cancellation (real cache path), stext LRU cache, dispose/finalize ordering all sound.
- `fw-reflow-document-epub.c`: resource lifecycle otherwise correct; the one NCX leak `stress-reflow` surfaced is fixed (above), and the leaf-only-TOC behavior is noted under Remaining.

---

## Repo hygiene (workspace sweep, 2026-06-09)
*The whole tree compiles with zero warnings at `-Wall -Wextra`; these are repo-state items, not code findings. (The sweep also flagged "meson test reports no tests defined", but that was a default build: the stress suite is registered behind `-Dstress=true` and runs fine there. Not an issue.)*

- [x] **Commit the in-flight v0.77.0 work.** Committed as `02c8a44` (v0.77.0, 2026-06); verified clean working tree 2026-07-16.
- [x] **Clear the script litter at repo root.** `modify_*.py` helpers are gone from the tree (verified 2026-07-16).
- [x] Gitignore or remove the untracked `.antigravitycli/` directory. Gone from the tree (verified 2026-07-16).

---

## Deferred (v2.0+ / Strictly Out of Scope for 1.0)
*Listed so the architecture doesn't preclude them. 1.0 has shipped; these ranks now live in Phase 21 above (single-page is rank 8, thumbnail sidebar rank 7, presentation rank 16, configurable keybindings rank 15). This section records the original post-1.0 list.*

- [ ] Single page view mode
- [ ] Thumbnail sidebar (alternative to TOC)
- [ ] Annotations (highlight, underline; stored externally)
- [ ] Presentation mode (page-at-a-time, no chrome)
- [ ] Smooth pinch-to-zoom on touchscreens
- [ ] Configurable keybindings via GSettings

## Phase 20: Code Sweep & Stability Hardening (2026-08-23)
*Context: Identified permanent cancellation locks and memory leaks during sweep. (Numbered Phase 20 as of 2026-09-04: the section was originally written as a second "Phase 19", colliding with the de-adwaita decision record above. No box text changed, only the number and this note; patchnotes and older audit citations saying "Phase 19" for the sweep mean this section.)*

### Bugs to Fix
- [x] **Critical CBR Cancellation Lock:** Reset `cancel_flag` after cancellation in `fw-document-cbr.c`. Currently, cancelling one comic render breaks all future renders permanently. *(Fixed by removal, not reset: the binary flag is gone entirely; see the unification item below. Closed in v0.83.0.)*
- [x] **Stuck Search Indicator:** Clear `self->worker = NULL` after `search_worker` finishes so the UI doesn't permanently display "Searching...". *(The finished idle message drops the main thread's thread handle on the main thread, mirroring the existing detach pattern; pinned by `regress-phase20`. v0.83.0.)*
- [x] **NULL Pointer Dereference:** Guard trace logging in `fw_document_new_for_path` when `error == NULL`. *(v0.83.0.)*
- [x] **Theme Portal Logic & Leaks:** Fix inverted scheme check (portal 0 must default to dark) and unref the `GVariant` child in `query_dark()`. *(Both real and fixed in v0.83.0: the `scheme == 1` test meant "no preference" (0) flipped Framework light against its dark default; only an explicit 2 is light now, in `query_dark` and the live `SettingChanged` handler. The leak was verified under LeakSanitizer before fixing: `unwrap`'s `g_variant_ref_sink` adds a reference on a non-floating variant, so `query_dark` was leaking the wrapper and its child per portal query; it now unrefs both, the signal handler was already correct, and `unwrap` documents the ownership quirk.)*
- [x] **File Dialog Leak:** Unref `GtkFileDialog` in the application open action. *(v0.83.0.)*
- [x] **MOBI Error Leaks:** Free `huffcdic` tables on error paths in the MOBI parser. *(The one unfreed path was the `text_records` validation return, after `huffcdic_build` had already run for compression 17480. v0.83.0.)*

### Refactoring & Growth
- [x] **Unify Cancellation Pattern:** Switch the CBR backend from binary flags to the monotonic generation counter (`cancel_gen`) used by DjVu. *(Landed together with the critical bug above; the counter is the fix. Workers capture the generation at entry and bail wherever it moved; close bumps it to stop the background probe early. v0.83.0.)*
- [x] **Extract Dialog Rows:** Move custom GTK4 boxed list and row helpers out of `fw-window.c` (3,030 lines) into `fw-dialog-widgets.c`. *(Verbatim move; `fw_boxed_list` stays private; call sites pass `GTK_WINDOW (self)` since the module takes a plain `GtkWindow` parent. Window file down to ~2,905 lines. v0.83.0.)*
- [x] **ComicInfo.xml Parsing:** Extract embedded `ComicInfo.xml` metadata in CBR/CBZ files to populate the document properties dialog. *(New `fw-comicinfo.{c,h}`: libxml2 field walk + libarchive reader. CBR parses during its open-time enumeration walk (RAR is front-to-back; a dialog-time pass would stall); CBZ/CB7/CBT merge lazily in `pdf_get_metadata`, filling only keys MuPDF didn't supply. Dialog gains Series/Number/Volume/Penciller/Publisher/Genre rows; CBR gains a `get_metadata` implementation plus a "Comic (RAR)" format row. Pinned by `regress-phase20`. v0.83.0.)*
- [x] **Reflow Scroll Percentage:** Display fractional reading progress in the header bar during WebKit EPUB renders. *(Position messages carry a 0..1 fraction; the webview parses it (json-glib), emits `progress-changed`, and the window paints it into the previously-unused `reflow_page_label` header slot. Saved state unaffected (the save path treats the message as opaque). Verified live on Hyprland: tracks page turns. v0.83.0.)*

---

## AUDIT_THREE reconciliation (2026-09-04)

*Findings from the workspace audit (`~/.gitrepos/AUDIT_THREE.md` §3), filed
here before fixing per the audit's own rule. The hygiene box below is the
audit's Stage 0 work package for this repo; the Phase 20 sweep boxes above
are its Stage 5 packages. Two decisions this audit routes to Brandon are
recorded open at the end.*

- [x] **Stage 0 hygiene (docs/CI repair).** The CI workflow still installed
      and named `libadwaita-devel` and its comment claimed the app requires
      libadwaita (dropped at v0.80.0); CLAUDE.md's test-suite list omitted
      the registered `stress-reflow` and claimed the corpus default was
      `/home/bdkl/docs/Calibre Library/` when the registered tests default
      to the gitignored `.testfiles/`; `tests/README.md` still said
      pagination and highlight rendering live in the deleted
      `FwReflowView`; spec §1 said reflowables never reflow and always
      take the `fz_layout_document(600, 900, 11)` pass, contradicting
      spec §2.4's WebKit pipeline, while the header tracked v0.80.0; the
      metainfo screenshots placeholder named a nonexistent `main.png`
      (resolved with the real wiring under the 1.0 Screenshots item, not
      here); the Flatpak manifest skip-list named seven reference
      directories removed in v0.39.0 (now: the three live clones plus
      `.testfiles`, whose copyrighted documents must never enter a build
      context); the stale `pick-it-up.md` handoff doc (four releases old,
      self-marked "delete or refresh") deleted; the duplicate "Phase 19"
      renumbered to Phase 20. Spec §8.1's "tests/ not present yet" note
      and the symbolic-icon TODO were caught in the same pass; both long
      shipped. (v0.82.1)
- [x] **Parked branch backup (§5.10; Brandon's call).** The
      `parking/phase-16-hyphenation` branch (Phase 16 Pillar 1,
      commit `88d2e72`) used to exist only on this machine.
  *(DECIDED 2026-09-12 (Brandon): push the branch to origin as backup; pushed the same evening, so the single-disk risk is closed.)*
- [x] **Tag backlog (§5.10/§5.12; Brandon's call).** Framework has zero
      tags across ~20 shipped releases; the Flathub path hard-requires a
      tag, so at minimum 1.0.0 gets one. Whether to backfill the history
      or tag forward-only from 1.0.0 is the same workspace-wide policy
      question the audit raises; not decided here.
  *(DECIDED 2026-09-12 (Brandon): forward-only from v1.0.0; one exemption note covers the ~20 prior releases, no backfill. EXECUTED 2026-09-13: v1.0.0 is the first tag; the exemption lives in the 1.0.0 patchnotes intro, which is the tag message.)*

## New findings 2026-09-12 (six-lens full audit; detail: audit/FULL-AUDIT-2026-09-12.md, Wave 4)

- [x] **HIGH: DjVu search/text/links/TOC use the shared ddjvu context
      without render_lock**, racing the render workers (UB; search runs on
      a worker thread, get_links on mouse motion). Take render_lock around
      every ddjvu_document_get_* call in the four functions. *(Fixed
      v1.0.1, commit e4ee1ab 2026-09-14: the lock covers fetch, walk, and
      release across outline/pagetext/pageanno and the links walk's
      pageinfo, and the miniexps return to the pool; re-verified call by
      call during the 2026-11-13 ring audit.)*
- [x] **HIGH: MOBI INDX parser infinite loop + unbounded memory on
      crafted input** *(Half fixed v1.0.1 (6e8493b): the while loop's
      break. The remaining half -- the fixed-count loop's zero-length
      skip and the uncapped total -- moved to the tracker 2026-11-13 as
      issue #3. SHIPPED v1.0.3 (2026-11-17): the fixed-count loop
      breaks on a zero-length varlen (the sibling loop's guard), which
      also bounds its work and memory to the record's readable bytes;
      the issue's billion-iteration premise was corrected -- value_count
      and num_values are both guint8, so the product caps at 65,025.
      Pinned by regress-final-audit /mobi-indx-fixed-count, verified
      failing against the unfixed parser and passing with the guard,
      suite clean under ASan+UBSan.)*
- [x] **Thread/lifetime fixes** (FwCache UAF window, CBR fz_try locals,
      DjVu miniexp leaks, ExtractCtx raw FwWindow, MOBI get_resources
      over-refs) *(Moved to the tracker 2026-11-13 as issue #4; five
      memory-safety defects, one backend pass. CLOSED 2026-11-17 as
      already shipped: the migration carried the stale 2026-09-12
      wave-4 text, but the final-audit pass had fixed all five the same
      week -- cache in-flight count, CBR volatile locals, ExtractCtx
      owned refs, and the MOBI get_resources fix in 1bf4a00; the DjVu
      miniexp releases in e4ee1ab, the very commit whose
      release-on-all-paths behavior the ring audit itself re-verified
      call by call. The 2026-11-17 code read confirmed every fix
      present at every site (fw-cache.c in_flight, fw-document-cbr.c
      volatile fz_try locals, fw-document-djvu.c releases on all four
      callers, fw-window.c ExtractCtx owned refs,
      fw-reflow-document-mobi.c transfer-none get_resources), and all
      fix commits are ancestors of v1.0.1. Issue #4 closed with that
      evidence; no code change.)*
- [x] **Dead surface:** the reading-two-column toggle has zero consumers
      (the FwReflowView it drove was deleted in v0.76) - remove key +
      switch + F10 branch or reimplement as CSS columns.
      *(Removed 2026-09-13, the recorded lean: the `reading-two-column`
      schema key (whose description still named the deleted widget), the
      Reading Settings "Layout" switch, and the reflow F10 branch are
      gone. F10 stays on Facing Pages, which is what the shortcuts dialog
      already documented.)*
- [x] **Docs sweep before the tag (spec 6.2 GSettings table is fiction;
      roadmap's kinetic default claim is backwards; menu/shortcut tables
      stale; README "planned" labels on shipped parsers; format lists
      disagree across four docs).** The full list is in the audit ledger.
      *(Done 2026-09-13: spec 6.2 rewritten from the shipped schema (the
      ten fictional keys are gone); spec 3.4 menu rebuilt from the real
      one; spec 3.3 marks single-page as deferred; spec 4 rebuilt from the
      accel table + shortcuts dialog (j/k and Ctrl+A removed, F4-F12 added);
      the nonexistent `sidebar-width` claim and the stale "planned"
      symmetric-±10 line removed; spec 13 no longer claims publisher CSS is
      missing; kinetic-default correction note added to the v0.14 box;
      README lede/metadata format lists gain CB7/CBT/TXT, both "(planned)"
      labels replaced with the shipped versions, F12 + shortcuts-dialog rows
      added, publisher styles/progress/ComicInfo/F12 features documented;
      tests/README gains regress-phase20; CLAUDE.md gains TXT, fw-comicinfo
      and fw-dialog-widgets; metainfo gains TXT; *.fb2.zip added to the
      file-dialog filter to match the shipped support.)*
- [ ] **Blitz candidates:** the 1.0.0 maintenance pass (meson/spec/CLAUDE/
      metainfo 1.0.0 entry/README sweep - agent-ready); the announcement
      retrospective (becomes the tag message verbatim); vir-gtk-capi
      adoption in the same stage as the tag (dependency-ordered with
      vir-gtk's capi lane; if that slips, this is 1.0.1 work). Post-1.0
      ranks: reflow auto-reload parity; thumbnail sidebar; presentation
      mode; single-page view; the S-bundle (pinch zoom, stext pre-warm,
      MD images, recolor keys); fw-window.c split on go.
      *(2026-09-13: the maintenance pass and the retrospective are DONE in
      the v1.0.0 release commits; vir-gtk-capi stays dependency-ordered on
      vir-gtk's capi lane, 1.0.1 fallback per the recorded decision; the
      post-1.0 ranks are untouched. Box stays open on the capi rider.)*
- [ ] **GitHub presentation (workspace batch):** description rewrite
      (265 chars, leads with C17+GTK4); topics drop cpp (zero C++ files),
      add pdf/xps/mobi/cbz/flatpak/wayland; the v1.0.0 GitHub Release body
      is drafted in the audit ledger, ready when the tag lands; wiki off /
      discussions on at the 1.0 push. Awaiting Brandon's go.


## Phase 21: Post-1.0 Feature Lane (final audit, ranked)
*The audit's lens-4 proposals, slotted in recorded rank order (2026-09-15). Boxes are the lane, not a schedule: work starts top-down when the blitz closes. §13 was amended the same day (see spec): continue-reading recents and navigation bookmarks are ruled viewer state, unblocking ranks 12-13.*

- [ ] **Reflow auto-reload parity (rank 1)**: the fixed-layout monitor/debounce/toast machinery shipped v0.21; the reflow branch skips it (`fw-window.c`). Completing a shipped feature: attach the monitor on the WebView path and re-open with position restore. The README auto-reload claim is already qualified until this lands.
- [ ] **PDF page labels (rank 2)**: `fz_page_label` exists in the linked MuPDF; the header shows bare "%d / %d" (`fw-window.c`). Real books carry front-matter numbering; surface labels in the page entry, Go-to-page, and the sidebar where present.
- [ ] **Window geometry persistence (rank 3)**: 900x700 hardcoded every launch (`fw-window.c`); store last geometry in state/GSettings and restore maximized/fullscreen state. The most frequent daily papercut a viewer can have.
- [ ] **Recolor light/dark keys (rank 4)**: `recolor-light` / `recolor-dark` GSettings keys plumbed into the existing color-matrix constants (the recorded v0.22 follow-up; the full zathura-style customization).
- [ ] **Reading measure control (rank 5)**: `--measure: 38em` hardcoded in the reading CSS (`fw-reflow-html.c`); one schema key + one Reading Settings row benefits every reflow format.
- [ ] **Reflow print parity or honest disable (rank 6)**: Ctrl+P is a silent no-op on reflow formats (`act_print` early-returns; reflow never sets `self->document`). Either `WebKitPrintOperation` (already linked) or a visible "not printable" message; decide at implementation time.
- [ ] **Thumbnail sidebar (rank 7)**: the expensive half (persistent thumbnail tier) shipped Phase 2; a GtkGridView rail alongside the TOC fixes comics and scanned PDFs. Rotation rendering stays at 0 per the polish note below.
- [ ] **Single-page view mode (rank 8)**: the state schema already persists an unconsumed `view_mode` key; prerequisite for presentation mode. Lives in Deferred below until this box opens.
- [ ] **stext render-time pre-warm (rank 9)**: the recorded Sumatra `RenderCache.cpp:790` follow-up (Phase 11 Tier 1 box): extract stext during render-worker success. Touches the render hot loop; stress suite after.
- [ ] **Markdown local images + syntax highlighting (rank 10)**: local images ride the existing `framework-img://` scheme; highlighting is decided (2026-09-15, Brandon): hand-rolled fenced-code tokenizer, no new dependency and no second vendored surface.
- [ ] **Pinch-to-zoom (rank 11)**: `GtkGestureZoom` into the existing fit machinery; gesture-arbitration risk noted at audit time.
- [ ] **Continue-reading recents (rank 12)**: UNBLOCKED by the 2026-09-15 §13 amendment: a short continue-reading list on the empty window sourced from state.json's timestamped entries. No library UI.
- [ ] **Navigation bookmarks (rank 13)**: UNBLOCKED by the same ruling: named page marks stored only in state.json. Anything writing into the document stays banned.
- [ ] **DjVu margin-crop support (rank 14)**: F6 silently does nothing on DjVu (`get_content_bbox` returns FALSE), precisely the scanned-document format crop exists for.
- [ ] **Configurable keybindings (rank 15)**: a centralized accel table makes it bounded; brushes the recorded Phase 18 vim-binding rejection (that rejection was about vim-style bindings, not user config).
- [ ] **Presentation mode (rank 16)**: page-at-a-time, no chrome; sequenced behind single-page (rank 8).
- [ ] **External annotations (rank 17)**: the §14-sanctioned formulation (stored externally, never modifying the document); three subprojects, and the storage decision (sidecar format/location) is Brandon's when this box opens.
- [ ] **Idle cursor hide + auto-scroll (rank 18)**: small reader-comfort pair.
- [x] **MuPDF manifest bump (rank 19)**: DONE 2026-09-15 (Brandon's go): the manifest bundles 1.28.2 matching dev/CI, with x-checker-data; see the build commit. The vir-gtk-capi adoption rider stays dependency-ordered on vir-gtk's capi lane (1.0.1 fallback per the recorded decision).
- [ ] **Test-harness leftovers (rank 20)**: bench JSON output + regression diff, `tests/lsan.supp` for the leak-sanitizer pass, the FwCache pretty-printer placeholder.
- [ ] **Split `fw-window.c` (rank 21; on explicit go)**: kept tracked (2026-09-15, Brandon): no reader value; the named candidates are the ~400-line `build_ui` constructor and the action handlers. See the Remaining box above.

### Final audit 2026-09-13 (THE FINAL AUDIT: NEW findings, one line each; full detail in audit-final/Framework/FINAL-REPORT.md)
- [x] **HIGH (NEW): PDF metadata stack out-of-bounds
  *(DONE 2026-09-15: one-line clamp of n to sizeof buf - 1 in metadata_lookup; ASan-verified on a crafted 1024-byte-title PDF; pinned by regress-final-audit /pdf-metadata-clamp + /pdf-metadata-roundtrip.)* (fw-document-pdf.c:1258-1262): metadata_lookup treats fz_lookup_metadata's return as a buffer length; MuPDF documents it as the UNTRUNCATED size, so a PDF with Title/Author/Keywords > 1023 bytes overruns the 1024-byte stack buffer via Document Properties.** One-line clamp of n to sizeof buf - 1.
- [x] **HIGH (CONFIRMED): DjVu ddjvu_document_get_* calls run unlocked
  *(DONE 2026-09-15: render_lock covers the fetch, the miniexp walk, and the pageinfo probes in all four queries; ddjvu_miniexp_release added on every path (the leak fixed in the same commit); the lock-discipline/miniexp-ownership header paragraph written. Pinned by regress-final-audit /djvu-locked-queries.)* against the shared context, racing render workers** (fw-document-djvu.c:409,496,521,549,565,597,640). Take render_lock around all of them; add the lock-discipline header paragraph.
- [x] **HIGH (CONFIRMED): MOBI INDX second-pass infinite loop on read_var_len length 0**
  *(DONE 2026-09-15: the CNCX vl.length == 0 guard ported; pinned by regress-final-audit /mobi-indx-zero-len with a hand-built AZW3 whose INDX claims 127 varlen bytes from the record's last byte; verified it hangs hot without the guard.)* (fw-mobi-parser.c:604-610; the CNCX loop has the guard, this pass does not).
- [x] MED: Memory-safety family:
  *(DONE 2026-09-15: all seven, one commit; cache in-flight count, ExtractCtx owned refs + document capture, MOBI bare get_resources, EPUB/FB2 256 MB entry caps, MOBI </style guard, hdr_length in gsize, CBR volatile fz_try locals + the CRITICAL RULES header block. ASan+UBSan pass: 7/8 with the documented corpus-soak RSS exception.)* cache rendering-bool reset defeats the eviction guard (fw-cache.c:681 vs 796-808, replace with in-flight count); ExtractCtx raw window* across the portal async (fw-window.c:886-897; the "weak: not refed" comment manufactures a lifetime guarantee that does not exist); MOBI get_resources extra ref never dropped (transfer-none contract); EPUB/FB2 archive entries uncapped; MOBI inline <style> breakout missing the EPUB "</style" guard; MOBI hdr_length 32-bit overflow; CBR non-volatile fz_try locals.
- [x] MED: Dead-code sweep:
  *(DONE 2026-09-15: all six removals approved via prompts and executed, one hygiene commit per interface: cache dead API, webview PositionRequest machinery, MOBI eager GdkTexture decode, cmp comparators, fw_document_close wrapper + slot, reflow close chain.)* fw_cache_get_page + fw_cache_page_ready (zero callers); webview PositionRequest machinery (~55 lines, duplicated by the live user-script path); MOBI eager GdkTexture decode (never read); fw_document_close wrapper + reflow close chain (both dead lifecycles); cmp_uint/cmp_guint32 duplicates.
- [x] MED: Docs residue:
  *(DONE 2026-09-15: text/plain in the desktop MimeType; the DnD decision recorded in spec 5.3; section 2 renumbered sequentially with real state keys; fallback claim qualified for TXT/MD; all named CLAUDE/README/roadmap/tests-README stale bits fixed; the gschema descriptions moved to the WebKit vocabulary.)* desktop MimeType missing text/plain (TXT claimed by spec + shipped in the file dialog); spec drag-and-drop still "TBD" (decided in code v0.10); two sections numbered 2.4 + state-sketch keys zoom/scroll_y (code: zoom_level/scroll_position); fallback-to-MuPDF claim false for TXT/MD under fixed-pages mode; CLAUDE.md stale bits ("three stress tests" → seven, 6/7 ASan posture, Phase 6 open → shipped, get_resources "EPUB-only" → EPUB+MOBI, reflow gate missing Markdown, scope list missing TXT, Calibre-Library-as-default-corpus); roadmap corpus-root box + screenshots box + fw-window line count; README HiDPI shipped-claim + Phase 13.1 parenthetical + "5-figure" textbook; spec search debounce 300ms → GtkSearchEntry 150ms default; tests/README FW_TEST_CORPUS_ROOT is runtime, not configure-time.
- [x] MED: Em-dash ban:
  *(DONE 2026-09-15: zero rendered em-dashes across roadmap, README (entities included), CLAUDE, spec, tests/README, foliate-rewrite, and the patchnotes title + newest entries; all listed slop kills applied except the AGPL sentence trio, deliberately kept verbatim-per-document for licensing clarity.)* 348 rendered violations (roadmap 152 bold-label separators, README 68 including mdash entities, CLAUDE.md 47, foliate-rewrite 47, spec 29); plus slop kills: "Best-in-Class UX" Phase-14 tagline, "Leveraging", "Seamless Auto-Reload", "marquee delivery", "design north star", "utilizing", "seamless" duplicated across README/roadmap, "core performance differentiator" duplicated spec/CLAUDE.
- [x] MED: GitHub:
  *(DONE 2026-09-15: manifest bumped to MuPDF 1.28.2 + x-checker-data on both sources; CI hardened (SHA pin, concurrency, weekly schedule probe, stress harness compiles, regress targets run); release.yml publishes the tag annotation verbatim; dependabot (actions-only) + a bug template added; the no-force-push rulesets are active on main and v* tags per Brandon's go. Flathub: submission prep done (docs/flathub-submission.md), the submission itself rides the blitz release tag per decision.)* manifest bundles MuPDF 1.27.1 while dev/CI link 1.28.2 (bump + stress soak before the next Flatpak build); Flathub gate now open (type:git+tag verified); submission prep + x-checker-data on Brandon's go; no tag-triggered release automation; CI hardening (SHA pin, concurrency, schedule probe, compile the stress harness); optional no-force-push ruleset for the v1.0.0 anchor; issue template + actions-only dependabot.
- [x] LOW: Robustness:
  *(DONE 2026-09-15: coords zero-init, fz_try-wrapped handler registration at both sites, 64-level recursion caps on the three miniexp walkers, guint32 MOBI record index, CBR cross-thread read documented as deliberate.)* DjVu coords[4] uninitialized on short rect annotations; fz_register_document_handlers outside fz_try (pdf:331, cbr:588); miniexp walker recursion unbounded; MOBI guint16 truncation; CBR width/height cross-thread reads formally UB.
- [x] LOW: Comment truth batch (19 items, FINAL-REPORT L5):
  *(DONE 2026-09-15: all items corrected; O1 fw-window.c module header and O3 the no-source-globs comment landed in the same pass; O2 the CBR setjmp block rode the memory-safety commit; the fw-webview.h registry wording verified accurate as-is.)* window reflow-search fields that live in fw-webview, kinetic-scrolling ownership parenthetical, MOBI block-model ghosts, "FB2/TXT to come", residual FwReflowView refs, epub_encryption_is_drm cross-ref, cache header strategy/window numbers, "display lists", unreachable thumb_worker branch, CBR header threading paragraph, DjVu stale search comment pair, fw-state.h reflow_block dead field, fw-sandbox Phase-15 wording, zoom-storm header, fw-webview registry mechanism.
- [x] LOW: Housekeeping:
  *(DONE 2026-09-15: .claude/settings.local.json deleted and /.claude/ + /.cache/ ignored by the repo; both .gitignore tombstones pruned; compile_commands.json now a relative symlink with the recreate step documented in CLAUDE.md; i18n scaffold left as boilerplate per the audit.)* delete .claude/ + add /.claude/ and /.cache/ to repo .gitignore; relative compile_commands.json symlink + document the recreate step; prune framework-spec.md and claude.run .gitignore tombstones; i18n scaffold implies translatability that does not exist (localization = full string-marking pass).
- [ ] Feature candidates logged (FINAL-REPORT L4, ranked):
  *(SLOTTED 2026-09-15 as Phase 21 above, in rank order. The two gated items were ruled the same day: both §13 amendments granted (continue-reading recents and state.json bookmarks are viewer state); the Markdown highlighter rides a hand-rolled tokenizer, no new dependency; the fw-window split stays tracked on explicit go.)* reflow auto-reload parity (#1); PDF page labels; window geometry persistence; recolor light/dark keys; reading measure control; reflow print parity-or-disable; thumbnail sidebar; single-page mode; stext pre-warm; Markdown local images (syntax highlighting = the one dependency-flagged item); pinch-zoom; DjVu margin-crop; idle cursor hide. §13-GATED on Brandon's ruling: Open Recent, navigation bookmarks.

**CONFIRMED-prior (final-audit verification):** the entire Wave-4 BUGS set verified still open and unchanged (DjVu lock race, MOBI INDX loop, cache UAF, CBR volatile, miniexp leak, ExtractCtx, MOBI over-ref + three polish records); the 1.0.0 lane fixed none of them. SUPERSEDED (verified fixed): all 19 Wave-4 DOCS findings and the full Wave-4 GITHUB set (description/topics/homepage, Release, tag). Slop-reader verdict: genuinely human voice; the roadmap bullet-separator em-dash pattern is the one systemic vector.

## Post-blitz verification (2026-09-16)

*Findings from the post-blitz verification day (launch every app, exercise every surface against real data; audit-final/POST-BLITZ-VERIFICATION.md). Fixed-and-shipped items land as their own patch release per the repo cadence; the rest are recorded boxes.*

- [x] **Reflow position restore always restored to the top of the book** *(FIXED, v1.0.2, 2026-09-16: the reporter's anchor pick matched the injected non-rendered `<style id=fw-reading-css>` in head (rect.top 0, wins every pick) and restore prefers the anchor over scroll_y; the pick now requires a rendered box (`r.height > 0`). Live-verified on a real EPUB: scroll into chapter one, close, reopen lands in the chapter. Pinned by tests/stress/regress-webview-anchor.c.)* found by the verification day's live walk: state.json held a deep scroll_y with the poisoned anchor and every reopen opened the cover at 0%.
- [ ] Diagnostic honesty, polish class: a reflow open of a MISSING file reports "Unsupported file type: .txt" (the extension, from the MuPDF fallback factory) because the reflow refusal's real error (ENOENT) is discarded at the quiet fall-through in `fw_window_open_file`; the dialog misleads for missing-file cases. Recorded 2026-09-16, cosmetic.
