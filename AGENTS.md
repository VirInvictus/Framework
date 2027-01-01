# AGENTS.md

Guidance for any coding agent working with code in this repository.

Framework is a native Linux (Hyprland-first, GNOME-compatible) multi-format document viewer (PDF, DjVu, CBZ, CB7, CBT, CBR, XPS, EPUB, FB2, MOBI, AZW3, TXT, Markdown) in C17, plain GTK4 under an owned Kanagawa Dragon stylesheet (libadwaita dropped in v0.80.0), Meson. It has **two render pipelines**: a velocity-driven pre-cache engine for fixed-layout formats (PDF/DjVu/comics/XPS), and a WebKitGTK reflow stack for ebook formats (EPUB/FB2/MOBI/AZW3/TXT/Markdown) that bypasses MuPDF's fixed layout. Project version lives in `meson.build`. `spec.md` is the authoritative design doc; `roadmap.md` tracks phase status; `patchnotes.md` is per-release notes.

## Build & run

Standardize on `builddir` (not `build`; see README §"Building"). Configure once, then compile:

```sh
meson setup builddir
meson compile -C builddir          # or: ninja -C builddir
./builddir/src/framework path/to/doc.pdf
./builddir/src/framework --version
```

For a single-file rebuild during iteration: `ninja -C builddir src/libframework-core.a.p/<file>.c.o` (all `fw-*.c` objects live there; only `main.c` builds into `src/framework.p/`). The default build has no test target; the stress/bench suite is gated behind `-Dstress=true` (see below). Day-to-day verification is by running the binary against real documents.

**GSettings in dev runs.** As of v0.14.0 the binary calls `g_settings_new(APP_ID)`, which looks up the schema from the system schema dir by default. The dev build's compiled schema lives at `builddir/data/gschemas.compiled`; either set `GSETTINGS_SCHEMA_DIR=builddir/data` per invocation or use `meson devenv -C builddir` to open a subshell where the right env vars are set. Without one of these the binary aborts on launch with `Settings schema 'io.github.virinvictus.framework' is not installed`. The Flatpak build is unaffected; the schema gets installed and compiled into `/app/share/glib-2.0/schemas/`.

**Stress harness and sanitizers (v0.15+).** The `tests/` tree is gated by `-Dstress=true` and built off by default. To enable:

```sh
meson setup builddir -Dstress=true
meson compile -C builddir
GSETTINGS_SCHEMA_DIR=builddir/data ./builddir/tests/stress/stress-scrub <pdf>
```

Sanitizer builds use the `-Dsanitize=` array option (choices: `address`, `undefined`, `leak`, `thread`). `address` and `undefined` are the standard dev combo; the recorded posture is every test clean natively, and all but `stress-corpus-soak` under ASan+UBSan (its RSS cap trips on sanitizer memory overhead alone: `failures=0`), `liblsan` and `libtsan` are not installed on Brandon's Fedora and would need `sudo dnf install` first if you want them.

```sh
meson configure builddir -Dsanitize=address,undefined
meson compile -C builddir
GSETTINGS_SCHEMA_DIR=builddir/data \
  UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
  ./builddir/tests/stress/stress-scrub <pdf>
# revert: meson configure builddir -Dsanitize=
```

The src layer is now a `framework-core` static library plus a thin `framework` executable. Tests link against `framework_lib_dep` to reach internal symbols. `meson test -C builddir` runs registered targets; the registered names are `stress-scrub-effective-java`, `stress-zoom-storm-effective-java`, `stress-search-cache-effective-java`, `stress-multidoc`, `stress-corpus-soak`, `stress-reflow`, `regress-phase20`, `regress-final-audit`, `regress-webview-anchor`, `regress-window-seams`, `regress-selftest` (30–300 s timeouts). The registered tests resolve the repo's gitignored `.testfiles/` corpus at runtime; populate it per `tests/README.md`, or point `FW_TEST_CORPUS_ROOT` at a directory holding the same canonical filenames. The benchmarks are built but not registered (latency measurements, not pass/fail): `bench-render` (`--pages` / `--stride` / `--zoom`), `bench-startup`, and `bench-cache-hit-rate`.

## Runtime debug tracing

Set `FW_DEBUG=1` to enable timestamped tracing across all subsystems (initialized in `main.c` via `fw_debug_init`). Use the domain macros in `src/fw-debug.h`: `FW_TRACE_DOC`, `FW_TRACE_PDF`, `FW_TRACE_DJVU`, `FW_TRACE_CACHE`, `FW_TRACE_VIEW`, `FW_TRACE_WINDOW`, `FW_TRACE_MEM`. The check is a single atomic load (zero overhead when disabled), so leave traces in.

```sh
FW_DEBUG=1 ./builddir/src/framework file.pdf
```

For crash analysis, `coredumpctl debug` and `gdb -batch -ex run -ex 'thread apply all bt' --args ./builddir/src/framework <file>` are the patterns used in this repo.

## Test corpus

The registered suite's corpus is the repo's gitignored **`.testfiles/`** (canonical filenames in `tests/README.md`; `FW_TEST_CORPUS_ROOT` overrides at runtime). For ad-hoc debugging and benchmarking beyond those samples, Brandon's PDF/DjVu library at **`/home/bdkl/docs/Calibre Library/`** is the default source; it is read-only. Mind the spaces in the path (quote it). Example:

```sh
FW_DEBUG=1 ./builddir/src/framework "/home/bdkl/docs/Calibre Library/Joshua Bloch/Effective Java (5)/Effective Java - Joshua Bloch.pdf"
```

Pick samples that cover the failure modes you care about: large textbooks (font/JPEG2000-heavy, stresses the 8x context model from `fw-document-pdf.c` (see `MAX_RENDER_INSTANCES` and the comment block above it)), comics/scanned books (cheap to render but bytes-heavy under fit-width), `.djvu` files (single-mutex render path), poster-format PDFs (high-zoom memory pressure). For "find me a random sample," `find "/home/bdkl/docs/Calibre Library" -name '*.pdf' | shuf -n 10` is the pattern in use.

## Architecture

Single-document-per-window design. `g_application_open` spawns one `FwWindow` per file argument; multi-doc UX (tabs, recents) is explicitly out of scope (`spec.md` §13).

**Layered around an abstract document interface:**

- `FwDocument` (interface, `src/fw-document.h`): vtable with `open`, `get_page_count`, `get_page_size`, `render_page`, `get_toc`, `search`, `get_text`, `get_links`, the page-handle API (`open_page`/`close_page`/`render_page_from_handle`) that lets the cache separate parsing from rendering, `cancel_render` for scrubbing aborts, `get_attachments`/`save_attachment` (PDF /EmbeddedFiles), `get_metadata` (Document Properties dialog), `select_at` + `get_selection_quads` (smart text selection, backed by the per-page cached `fz_stext_page`).
- `FwDocumentPdf` (`fw-document-pdf.c`): the MuPDF backend. Despite the name, this handles **every** MuPDF-supported format: PDF, CBZ, CB7, CBT, XPS, and (as a fallback) EPUB, FB2, MOBI, AZW3. **Comic DPI normalization (v0.70):** MuPDF's image document sizes comic pages by each image's embedded DPI, so a CBZ with inconsistent DPI metadata (some scanlations) would report same-pixel pages at very different point sizes and render them at different scales. `pdf_open` detects comic formats (CBZ/CB7/CBT by extension) and normalizes every page to the median page height (aspect ratio is DPI-invariant), storing a per-page `norm_scale` that `pdf_render_page` folds into the render zoom so the texture matches the normalized layout size. PDFs/XPS are untouched. (`fw-view.c` also carries a fit-width variance guard as a backstop for any residual size noise.) The `pdf_open` path calls `fz_register_document_handlers` + `fz_open_document`, which dispatch internally by content. **Note (v0.40+):** the ebook formats (EPUB/FB2/MOBI/AZW3) no longer reach this backend by default: the window routes them to the reflow pipeline first (see below) and only falls back to MuPDF when reflow open fails. The reflowable-format code path here (`fz_layout_document(600, 900, 11)` per render-instance open) is therefore now the fallback, not the default. Type name stayed `FwDocumentPdf` to avoid a churn-only rename; treat it as "the MuPDF backend." Carries two backend-internal caches: `active_cookies[]` for in-flight `fz_cookie` cancellation (Phase 11 Tier 1, v0.17), and `stext_cache` for per-page structured text reused by selection and search, LRU-evicted to a cap (default 512 pages, `FW_STEXT_CACHE_CAP` override) since v0.65 (Phase 11 Tier 1, v0.18).
- `FwDocumentDjvu` (`fw-document-djvu.c`): the DjVuLibre backend.
- `FwDocumentCbr` (`fw-document-cbr.c`): `.cbr` (RAR) comics via libarchive. (ZIP/7z/tar comics go to the MuPDF backend for its fast random page access; RAR has no central directory, so it needs this sequential-walk backend.) Single-mutex per archive (libarchive isn't thread-safe per-reader). Render path: extract entry bytes → `fz_new_image_from_buffer` → `fz_fill_image` into a draw device wrapping the cairo surface buffer (zero-copy). Page sizes are **pixel** dimensions (`img->w/h`), so DPI metadata can't distort scale. Sizes default to page 0's dimensions at open and are corrected two ways: per-page on first render, and by a one-shot background dimension probe (v0.69) that decompresses the archive once, reads real per-page pixel sizes, and emits `FwDocument::geometry-changed` so fit-width can normalize off the typical body page.
- `fw_document_new_for_path` (`fw-document.c`) is the **fixed-layout** factory; `fw_format_classify` (`fw-format.c`) is the one format table it and the file chooser read. Backend by suffix: PDF + ZIP-comic archives (CBZ/CB7/CBT) + XPS + (fallback) reflowable formats → MuPDF backend; `.djvu`/`.djv` → DjVu backend; `.cbr` → libarchive backend.
- **Open dispatch lives in `fw-window.c::fw_window_open_file`, not the factory.** For each path it first calls `fw_reflow_path_is_supported` (TXT, Markdown incl. `.markdown`, FB2 incl. `.fb2.zip`, EPUB, MOBI, PRC, AZW, AZW3); if true it tries `fw_window_open_reflow` (the WebKit reflow pipeline) and only on failure falls through to `fw_document_new_for_path` (MuPDF). So the *effective* default for ebook formats is reflow; the MuPDF fixed-layout path is the automatic fallback (TXT, Markdown, and `.fb2.zip` have none: they are reflow-only). The window holds either a `document` + `FwView` **or** a `reflow_doc` + `FwWebView`, swapped via a `GtkStack` with `"empty" | "document" | "webview"` pages (the old `"reflow"` block-model page went away with `FwReflowView` in v0.76).

**The Reflow Pipeline (`fw-reflow-*.c` + `fw-webview.c`)** is the second render path: ebook formats rendered in a `WebKitWebView`, not rasterized pages and not (as of v0.76) native block widgets. Each `FwReflowDocument` backend parses its format and emits a single stitched HTML document via `produce_html`; `FwWebView` loads it, with images served through the `framework-img://` URI scheme and typography/themes pushed live as CSS custom properties. The original (now-superseded) block-model design lives only in git history; Phase 17 in `roadmap.md` records the WebKit pivot.

**Reference model (2026-07): the EPUB reader design reference is shifting from Foliate to Calibre's viewer** (the WebKit-engine EPUB approach that Phase 17 already borrowed from Calibre, per the `c05d3f9` commit). Calibre's viewer is the preferred model going forward for reader/presentation decisions: resource serving, publisher CSS, font handling, DRM/obfuscation semantics. The `.foliate-js/` parsers stay canonical for byte-format *parsing* (PalmDB/KF8, OPF/spine walking, FB2), and `.komikku/` for the comics pager; only the reader/presentation philosophy moves to Calibre. The README "Influences" section carries the same attribution publicly.

- `FwReflowDocument` (interface, `src/fw-reflow-document.h`): the live vtable surface is `open`, `produce_html` (the hot path: format → stitched HTML + image table), `get_toc`, `get_metadata`, and `get_resources` (v0.79: path-keyed table backing `framework-img://<doc-id>/res/<path>` URIs: publisher CSS, de-obfuscated fonts; EPUB and MOBI/KF8 flow CSS ship it, the other formats return NULL). `fw_reflow_document_new_for_path` is the reflow factory; `fw_reflow_path_is_supported` is the gate the window checks. The old block-model slots and `FwBlock` structures have been completely stripped as of v0.77.
- Reflow backends: `FwReflowDocumentTxt` (`fw-reflow-document-txt.c`, v0.40), `FwReflowDocumentFb2` (`fw-reflow-document-fb2.c`, libxml2 walker since v0.57), `FwReflowDocumentEpub` (`fw-reflow-document-epub.c`, libarchive ZIP → OPF/spine → `htmlReadMemory` per chapter, NCX + EPUB3 nav.xhtml TOC, since v0.42/v0.56), `FwReflowDocumentMobi` (`fw-reflow-document-mobi.c`, KF7 + KF8/AZW3, v0.52/v0.55), and `FwReflowDocumentMd` (`fw-reflow-document-md.c`, Markdown, v0.75). The low-level PalmDB/PalmDOC/HuffDic/EXTH/KF8 byte-format parsing lives in `fw-mobi-parser.c` (a standalone parser, ported line-by-line from `.foliate-js/mobi.js`). **Markdown** is converted to HTML by **md4c** (MIT, vendored in `src/md4c/`, built as a separate static lib; GitHub dialect with `MD_FLAG_NOHTML` to block raw-HTML/script injection). All reflow formats go through the WebView via `produce_html` + the shared `fw-reflow-html` module (reading CSS, `find_body`, script-strip, img-rewrite).
- `FwWebView` (`fw-webview.c`): wraps `WebKitWebView`; loads the stitched HTML, registers the `framework-img://` scheme handler against the per-load image table plus (v0.79) the path-keyed resource table behind the `/res/<zip-path>` namespace (publisher CSS, fonts; extension-first MIME, `.js` refused), pushes reading style (`fw_webview_set_reading_style`) and publisher-style toggling (`fw_webview_set_publisher_styles`, flips DOM `.disabled` live) and search (`WebKitFindController`-backed) onto the page, and caches the reading position for state save. Carries the navigation policy (v0.79): fragment jumps pass, external links open via `GtkUriLauncher`, all other link-click navigation is blocked; a compiled WebKit content filter denies every remote (`http(s)`/`ws(s)`) subresource fetch. This is the reflow renderer that replaced `FwReflowView` in v0.76. `FwReflowSidebar` (`fw-reflow-sidebar.c`) is the reflow TOC sidebar and is **retained**; it is independent of the deleted block-model renderer.

**The velocity-driven cache (`fw-cache.c`) is the heart of the render path; read it before changing anything in it.** Three tiers and a state machine:

- **Tier 0 (thumbnails):** persistent 150px-wide previews, lazy-rendered on a separate low-priority `GThreadPool`, never evicted. Always-available placeholders during fast scroll.
- **Tier 1 (parsed handles):** lightweight `fz_page`/`ddjvu_page` objects, populated lazily by render workers, evicted with the priority window. No pixels. Eliminates I/O on render.
- **Tier 2 (rendered surfaces):** `cairo_surface_t` + cached `GdkTexture` keyed by page. **Bytes-aware cap (v0.16)**: `total_cached_bytes` is tracked live; eviction fires only when over `byte_cap` (default 512 MB, override via `FW_CACHE_BYTES_CAP_MB`). Outside-priority pages stay cached for fast scroll-back when there's headroom; visible/priority pages are never evicted.
- **Render states** driven by `dy/dt` from `gtk_widget_add_tick_callback`: `STATIC` and `CRUISING` use a symmetric ±10 priority window (v0.14); `SCRUBBING` aborts the queue via `cancel_gen` bump and triggers `fz_cookie`-based mid-render abort on PDF (v0.17), painting thumbnail placeholders. View invalidation (zoom/rotation/scale) bumps `render_gen` so stale jobs become no-ops.
- **Pool dispatch (v0.14):** `g_thread_pool_set_sort_function` reorders queued jobs by `last_view_time` so the most-recently-prioritized page runs next, regardless of when its job was pushed. Newly-visible pages skip ahead of stale queued jobs.

**Threading rules (load-bearing, do not violate):**

- **MuPDF** is NOT thread-safe per-document. The PDF backend opens the file `MAX_RENDER_INSTANCES` (8) times, each with its own `fz_context` + `fz_document` + per-instance mutex; render threads round-robin across them. Cloned contexts share font/image stores but `fz_page`/`fz_image` lazy-read from streams owned by the document; concurrent reads on a shared document corrupt state even via display lists. Don't "simplify" this back to a single document.
- **MuPDF exception handling uses `setjmp`/`longjmp`** via `fz_try`/`fz_catch`. NEVER `return`/`goto`/`longjmp` from inside those blocks. Variables modified in `fz_try` and read in `fz_catch` must be `volatile`. Use `fz_always` for cleanup.
- **DjVuLibre** requires serialized access (single worker / mutex). The async-decode + abort queue exists specifically to keep `ddjvuapi` from CPU-locking under high-velocity scrubbing.
- The cache uses `cancel_gen` (abort scope) and `render_gen` (param-change scope); both are `guint` counters checked inside worker jobs, not pthread cancellation. Preserve this pattern.

**View pipeline (`fw-view.c`, custom `GtkWidget`):** determines visible pages from scroll position, asks `FwCache` for surfaces, paints via `gtk_snapshot_append_texture` (cache hit) or grey placeholder + thumbnail (miss). Search highlights and selection rectangles are overlay layers, not re-renders. Wayland fractional scaling: render resolution is multiplied by widget scale factor (`fw_cache_set_scale_factor`); don't paint upscaled bitmaps.

**Other modules:** `fw-application.c` (single-instance `GtkApplication`, file-open dispatch), `fw-format.c` (the one format table: suffix + MIME classification feeding the factory, the file chooser, and the open dispatch; `fw_format_classify_file` adds a 4 KB content-sniffing fallback for extensionless/misnamed files, with `fw_format_has_fixed` gating prefer-fixed-layout), `fw-toc-filter.c` (the shared TOC filter predicate behind both sidebars), `fw-theme.c` (owned `data/style.css` stylesheet provider + portal `color-scheme` reader driving dark/light; replaced `AdwStyleManager` in v0.80.0), `fw-window.c` (header bar, actions, keybindings, search-bar UI, navigation history with two `GArray<NavEntry>` stacks pushed only on explicit jumps; print operation; embedded-file extraction with sanitized output paths; Document Properties + Keyboard Shortcuts dialogs; an owned bottom-center `GtkRevealer` toast; `GFileMonitor`-backed auto-reload that reacts to `CHANGES_DONE_HINT` and `CREATED` (atomic-rename editors), saves state, re-opens the document, and on a failed reload keeps the watch armed and toasts so the next valid save recovers; the reflow-vs-fixed open dispatch above; comic-layout toggles: manga/webtoon/facing-pages), `fw-sidebar.c` (`GtkListView` + `GtkTreeListModel` + `FwTocItem` GObject; `fw_sidebar_set_current_page` walks the underlying `FwTocItem` tree, expands ancestor `GtkTreeListRow`s, then selects the row in the flat model), `fw-search.c` (async find controller: runs the page-by-page scan on a worker thread, posts hits back via `g_idle_add_full`, emits `hits-changed` / `current-changed` / `search-finished` signals; the view subscribes to repaint highlights and reveal the active hit; detached-worker model since v0.65 so cancel never blocks the main loop), `fw-state.c` (per-document JSON state in `$XDG_DATA_HOME/framework/state.json`, LRU-pruned to 500 entries; stores page/scroll/zoom/zoom_mode/rotation for fixed-layout and the WebView `webview_pos` JSON for reflow), `fw-sandbox.c` (Landlock LSM hardening: `fw_sandbox_drop_execute` drops filesystem EXECUTE + mknod rights at startup so a document-parser RCE can't escalate, and on Landlock ABI 4+ (Linux 6.7+) also denies TCP bind/connect; from ABI 8+ `LANDLOCK_RESTRICT_SELF_TSYNC` makes GLib worker threads that predate the ruleset inherit the restrictions too, with a flags=0 retry when thread state resists sync; UDP deny (ABI 10+) and signal scoping (ABI 6+) joined in v1.2.0; abstract-Unix-socket scoping is deliberately omitted (live-verified: it breaks the Xwayland display connection); encrypted PDFs open through `fw_document_new_for_path_with_password` (`FW_DOCUMENT_ERROR_PASSWORD_REQUIRED` drives the window's session-only prompt; the password is never persisted); `FW_NO_LANDLOCK=1` disables the whole sandbox; no-op on old kernels; v0.38, TCP v1.0.11, UDP+signal v1.2.0), `fw-fonts.c` (`fw_fonts_register` registers bundled font dirs with FontConfig so reflow text renders without depending on system fonts), `fw-comicinfo.c` (ComicInfo.xml metadata extraction for CBZ/CB7/CBT/CBR archives, feeding Document Properties; CBR parses at open, ZIP comics lazily at dialog time; v0.83.0), `fw-dialog-widgets.c` (owned dialog shell + boxed-list row helpers: `fw_dialog_new`/`fw_pref_group`/`fw_value_row`, extracted from `fw-window.c`; v0.83.0), `fw-debug.c` (the `FW_DEBUG` trace machinery).

**`FwView` signals:** `page-jumped(int dest_page)` fires only on explicit navigation (currently just internal link clicks). Plain scroll, search-hit reveal, and `fw_view_go_to_page` from the window do *not* emit it. The window subscribes to push the previous viewport onto its history stack.

## Conventions

- **GObject prefix `Fw`**, function prefix `fw_`, file prefix `fw-`, GType macros `FW_TYPE_*`. New source files go in `src/` and must be added to the `framework_lib_sources` list in `src/meson.build` (`main.c` rides the separate `framework_main_sources`; there is no glob).
- C17, `warning_level=2`. Match existing style (4-space C indent in this tree, GNU-flavored function-name-on-its-own-line for definitions). No new dependencies without asking; the dep set in `src/meson.build` is deliberate.
- **MuPDF pkg-config is broken** (often emits an empty `-I`). The build uses `cc.find_library('mupdf')` + optional `mupdf-third` directly via `declare_dependency`. Don't switch to `dependency('mupdf')`.
- App ID is `io.github.virinvictus.framework`; the GSettings schema, desktop file, and metainfo all live under that ID in `data/`. Schema must be installed/compiled (`gnome.compile_schemas`) before settings reads work; `meson compile` handles this in-tree.
- This project is GPL-3.0-or-later. Every source file carries an `SPDX-License-Identifier` header; keep it on new files.

## Scope discipline

Framework is strictly a viewer (spec §13). Don't add: annotations, export/save-as, recent-files UI, tabs, formats beyond the shipped set (PDF/DjVu/CBZ/CB7/CBT/CBR/XPS/EPUB/FB2/MOBI/AZW3/TXT/Markdown), vim bindings, modal interfaces. Phase status in `roadmap.md` is the source of truth for what's landed vs. deferred; check it before assuming a feature is missing on purpose.

## Reference repos (`.foliate/`, `.foliate-js/`, `.komikku/`)

Three vendored upstream sources kept locally for the Phase 13.1
reflow work (all six phases shipped through v0.67.0; the superseded
block-model design doc is gone, history keeps it). All are gitignored,
not part of the build, must never be modified; read-only canon.

The other seven reference repos that historically lived here
(zathura, zathura-mupdf, sumatrapdf, sioyek, plato, yacreader,
mcomix) were removed in v0.39.0 after their patterns were extracted
into Framework (see `roadmap.md` and the v0.39.0 patchnote for the
complete list of borrows). The "Influences and borrowed techniques"
section in `README.md` retains the per-pattern attribution.

All three retained repos are cloned shallow (`--depth 1`); refresh
with `git -C <dir> pull --depth 1`.

| Repo | Stack | Why it's here |
|---|---|---|
| `.foliate/` | JavaScript / GJS | Native GNOME ebook reader. Reference for the overall reader UX, pagination cadence, font preferences and reading-position model. |
| `.foliate-js/` | JavaScript (browser) | Foliate's parser library. **The canonical implementation reference for EPUB / MOBI / AZW3 / FB2 / PDB-based formats.** Specifically `.foliate-js/mobi.js` for the PalmDB / PalmDOC / KF7 / KF8 chain, `.foliate-js/epub.js` for OPF + spine + NCX walking, `.foliate-js/fb2.js` for the FictionBook XML walker, `.foliate-js/paginator.js` for pagination math. MIT-licensed (compatible with our GPL-3-or-later). |
| `.komikku/` | Python / GTK4 | GNOME manga/webtoon reader. Reference for the reader pager logic and chapter handling. (See `.komikku/komikku/reader/pager/`) |

The Phase 13.1 architectural pattern (GListModel of structurally-typed
blocks → GtkSignalListItemFactory → native widget per row) is named
"Fractal-style" in earlier patchnotes (v0.40.0 onward); that was a
slip; the actual reference Brandon meant was **Foliate** all along.
Patchnotes are historical record and stay as-is; new docs use
"Foliate-style".

### License compatibility matrix

Framework is **GPL-3.0-or-later**. All borrowed-code attributions go in `README.md` "Influences and borrowed techniques"; the SPDX identifier on every Framework source file stays `GPL-3.0-or-later` regardless of source.

| Source | License | Code copy allowed? | Notes |
|---|---|---|---|
| zathura | Zlib | yes | Permissive. Must not misrepresent origin (Zlib §1); attribution preserves required notice. |
| zathura-pdf-mupdf | Zlib | yes | Same. |
| SumatraPDF | GPL-3.0 (source headers say `License: GPLv3`; readme's "(A)GPLv3" wording reflects that the *binary* link with AGPL'd MuPDF is effectively AGPL; the source itself is GPL-3) | yes | Combined work distributable under GPL-3 (the common denominator with GPL-3-or-later). |
| Sioyek | GPL-3.0 | yes | Same as Sumatra. |
| Foliate | GPL-3.0+ | yes | Compatible. |
| foliate-js | MIT | yes | MIT is GPL-compatible; attribution preserved per OFL/MIT conventions. |
| md4c (vendored, `src/md4c/`) | MIT | yes | Markdown→HTML library bundled into the build (v0.75). MIT is GPL-compatible; the original `LICENSE.md` is kept in `src/md4c/` and the files retain their MIT headers (not relicensed). Credited in the README dependency table. |
| Komikku | GPL-3.0-or-later | yes | Fully compatible with Framework's license. |
| Calibre | GPL-3.0 | yes | Design/technique reference for the web-engine-EPUB approach (the Phase 17 WebKit pivot, per the `c05d3f9` commit). No code copied (Calibre's viewer is Python/JS-on-Qt; ours is C-on-WebKitGTK). GPL-3 is the common denominator with GPL-3-or-later anyway. |
| MComix | GPL-2.0+ | yes | Compatible; combined work distributed as GPL-3.0-or-later. |
| YACReader | GPL-3.0 | yes | Same as Sumatra. |
| Plato | **AGPL-3.0** | **NO source copies** | Technique reference only. Copying code would force Framework to AGPL. |
| MuPDF (system dep) | AGPL-3.0 | **NO source copies** | We link the system library, which is fine; The shipping binary is effectively AGPL because of this link, even though Framework's source stays GPL-3-or-later. |
| DjVuLibre (system dep) | GPL-2-or-later | linking only | Already credited in README dependency table. |

**Implications for distributors:**
- Framework source: GPL-3-or-later (recipient can choose GPL-3 or any later GPL).
- Framework binary as shipped: effectively AGPL-3 due to MuPDF link (corresponding source must be made available).
- If you cherry-pick GPL-3 code from Sumatra or Sioyek into Framework, that *file* should still carry our SPDX header; the original copyright notice goes in `README.md` attribution, not duplicated per-file.

**Do not** copy code from Plato: AGPL is incompatible with Framework's GPL-3-or-later. Pattern-borrow only.

## Release flow

Commit and push verified work (the standing push grant in the global file;
force-pushes still need approval), wait for CI to go green, then tag:
annotated `vX.Y.Z` at the release commit, message = that release's
patchnotes entry verbatim (`--cleanup=verbatim`; the full tag procedure
lives in `~/.zcode/AGENTS.md`). Version carrier: `meson.build`; there is
no VERSION file. The Flatpak manifest and metainfo ride the same release
commit.
