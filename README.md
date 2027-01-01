<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

<p align="center">
  <img src="logo.svg" alt="Framework" width="420">
</p>

<p align="center">
  <a href="https://www.gtk.org/"><img src="https://img.shields.io/badge/GTK4-Wayland-4a86cf" alt="GTK4"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-GPL--3.0-blue.svg" alt="License: GPL-3.0"></a>
</p>

---

# Framework

A fast, native Linux document viewer built on MuPDF, DjVuLibre, and libarchive. Framework opens **PDF**, **DjVu**, **CBZ**, **CB7**, **CBT**, **CBR**, **XPS**, **EPUB**, **FB2**, **MOBI**, **AZW3**, **TXT**, and **Markdown** documents, built for speed with aggressive pre-caching and a tiling-first plain-GTK4 UI (an owned Kanagawa Dragon stylesheet, portal-driven dark/light), aiming at a "SumatraPDF-like" experience for Linux.

## Why this exists

Linux document viewers often fall into two categories: feature-heavy clients (like Okular) that bring extensive dependencies, or minimal MuPDF wrappers that lack a functional UI. Framework fills the gap by providing a native, high-performance GTK4 solution that prioritizes rendering speed and kinetic scrolling without the bloat of an editor.

I'm not pretending I came up with the architecture. Framework is a deliberate synthesis: the cache + threading idioms of **SumatraPDF**, the zero-copy MuPDF→cairo pipeline and `GThreadPool` priority dispatch from **zathura-pdf-mupdf** / **zathura**, the magnifying loupe and double-spread detection from **YACReader**, and the WebKitGTK reflow architecture from **Foliate** (and its parser library **foliate-js**), all glued into a minimalist plain-GTK4 UI under an owned stylesheet. Patterns are also borrowed from Sioyek, Plato, MComix, and Komikku where they had something specific to teach. Per-pattern attribution lives in the [Influences](#influences-and-borrowed-techniques) section below: every borrow is named with its upstream file:line and the Framework version it shipped in.

## Features

| Feature | Description |
|---------|-------------|
| **Velocity Engine** | Render queue dispatch driven by scroll velocity, with mid-render `fz_cookie` abort on PDFs so workers can bail in milliseconds when the user has already moved on. |
| **Three-Tier Cache** | Persistent thumbnails, parsed page handles, and rendered surfaces with bytes-aware eviction (default 512 MB cap, tunable via `FW_CACHE_BYTES_CAP_MB`). |
| **Priority Dispatch** | The render queue reorders itself continuously so the most recently viewed page renders next. The viewport always wins. |
| **Parallel Rendering** | Eight independent MuPDF instances render pages across multiple CPU cores with zero shared state. |
| **Zero-Copy Render** | MuPDF and DjVuLibre both write rendered pixels straight into the cairo surface buffer: no intermediate pixmap, no channel shuffle. |
| **HiDPI Scaling** | Renders at the native device pixel ratio, so text stays sharp under Wayland fractional scaling. |
| **Filterable TOC Sidebar** | Both TOC sidebars carry a live filter: type a few letters and the outline narrows to matching chapters, Enter jumps to the top match. |
| **TCP Deny at the Syscall Boundary** | Landlock ABI 4+ denies TCP bind and connect in the calling thread and its descendants. On ABI 8+ Framework tries thread synchronization first to cover threads already running. If thread synchronization fails, Framework retries for the calling thread. Wayland, D-Bus, and other Unix sockets still work. Set `FW_NO_LANDLOCK=1` to use TCP print queues. |
| **Async Search with Cached Stext** | Page-by-page scan on a worker thread, surface hits as found. A 900-page textbook warms once (~330 ms) and serves every subsequent search from cached structured text in tens of ms. |
| **Smart Text Selection** | Double-click selects a word, triple-click selects a line. Drag selection follows reading order across line wraps with per-line highlight rectangles. |
| **Auto-Reload** | `GFileMonitor` watches the open fixed-layout document: recompile your LaTeX or Typst doc and Framework refreshes automatically, restoring exact scroll position. A write that momentarily leaves the file unreadable does not end the watching: Framework waits quietly and reopens on the next valid write. Reload can also be run by hand from the menu (Ctrl+Shift+O) in either reading mode. Print is available where a fixed-layout document is open; reflow windows show it disabled. (The reflow/WebKit path does not auto-re-watch yet.) |
| **Document Properties** | Per-document metadata dialog (title, author, dates, format, page count, file size) backed by a `get_metadata` interface method. |
| **Comic Layouts** | Manga mode (RTL nav), Webtoon mode (zero-gap continuous strip), and Facing Pages (two-up with cover standalone), composable, layout-anchor-preserving, and live-toggleable from the menu or F4/F5/F10. |
| **Reflowable formats via WebKitGTK** | EPUB, MOBI/AZW3, FB2, TXT, and Markdown render through WebKitGTK real text reflow with reading fonts (three families bundled, including two accessibility-oriented ones), light/sepia/dark themes, and a reading-settings dialog with one-tap presets. The foliate-js-derived parsers (EPUB/MOBI/AZW3/FB2) and md4c (Markdown) feed stitched HTML to the WebView. EPUB, MOBI/AZW3, and FB2 fall back to MuPDF fixed layout if they won't parse; TXT and Markdown are reflow-only. |
| **Publisher styles, kept in their place** | EPUB and KF8/AZW3 books render with their own stylesheets and de-obfuscated embedded fonts, toggleable live; when a dark theme is active, author-set light backgrounds and dark text get a lightness transform so publisher CSS never glares. Your reading theme and typography always win. |
| **Reading progress for ebooks** | The header shows a live percentage while you read any reflow format, in the slot where fixed-layout documents show the page number. |
| **Comic metadata (ComicInfo.xml)** | Comics carrying a `ComicInfo.xml` sidecar fill Document Properties: series, number, volume, writer, penciller, publisher, genre. |
| **Distraction-free mode** | F12 hides the titlebar (and the TOC if open) without leaving the window; F11 fullscreen remains separate. |

## Screenshots

<p align="center">
  <img src="data/screenshots/reading.png" alt="A technical PDF open in Framework, showing a colour figure and mathematics" width="900">
</p>

<p align="center"><em>A 1,677-page textbook at fit-page zoom. Continuous scroll, no page-turn seams.</em></p>

<p align="center">
  <img src="data/screenshots/contents.png" alt="The table-of-contents sidebar expanded to the section currently on screen" width="900">
</p>

<p align="center"><em>The table-of-contents sidebar (F9) follows the page you are on: it expands the ancestors and highlights the current section as you scroll. It floats over the page rather than squeezing it, so the reading column never reflows when you open it.</em></p>

<p align="center">
  <img src="data/screenshots/search.png" alt="Search results highlighted across two pages with a live match counter" width="900">
</p>

<p align="center"><em>Search runs on a worker thread and surfaces hits as it finds them, so the counter climbs while you read. The active hit is orange, the rest are yellow.</em></p>

<p align="center">
  <img src="data/screenshots/reflow.png" alt="An EPUB rendered as reflowed serif prose in a dark reading theme" width="900">
</p>

<p align="center"><em>EPUB, MOBI, AZW3, FB2, and Markdown go through the WebKitGTK reflow pipeline instead of being laid out as fixed pages: real reflowed text, a serif reading font, and light, sepia, or dark themes.</em></p>

## Keyboard shortcuts

### Navigation

| Action | Shortcut |
|--------|----------|
| Next page | Page Down |
| Previous page | Page Up |
| First page | Home, Ctrl+Home |
| Last page | End, Ctrl+End |
| Go to page | Ctrl+G |
| Back (history) | Alt+Left |
| Forward (history) | Alt+Right |

### File

| Action | Shortcut |
|--------|----------|
| Open | Ctrl+O |
| Reload document | Ctrl+Shift+O |
| Print | Ctrl+P |

### Zoom

| Action | Shortcut |
|--------|----------|
| Zoom in | Ctrl+Plus, Ctrl+=, Ctrl+Scroll Up |
| Zoom out | Ctrl+Minus, Ctrl+Scroll Down |
| Fit width | Ctrl+1 |
| Fit page | Ctrl+2 |
| Actual size (100%) | Ctrl+0 |

### View

| Action | Shortcut |
|--------|----------|
| Toggle sidebar | F9 |
| Fullscreen | F11 (Escape also exits, unless the search bar is open) |
| Hide chrome | F12 |
| Invert colors | Ctrl+I |
| Rotate clockwise | Ctrl+R |
| Rotate counterclockwise | Ctrl+Shift+R |
| Reading ruler | F8 |
| Magnifying loupe | F7 |
| Crop margins | F6 |

### Comic Layout

| Action | Shortcut |
|--------|----------|
| Manga mode (RTL) | F4 |
| Webtoon mode | F5 |
| Facing pages | F10 |

### Search

| Action | Shortcut |
|--------|----------|
| Find | Ctrl+F |
| Next match | F3 |
| Previous match | Shift+F3 |
| Next match (search bar) | Enter |
| Previous match (search bar) | Shift+Enter |
| Close search | Escape |

### General

| Action | Shortcut |
|--------|----------|
| Copy selected text | Ctrl+C |
| Close window | Ctrl+W |
| Quit | Ctrl+Q |
| Keyboard shortcuts dialog | Ctrl+?, F1 |

### Reading (reflow formats)

| Action | Shortcut |
|--------|----------|
| Turn page forward | Right, Page Down, End |
| Turn page back | Left, Page Up, Home |
| Larger text | Ctrl+Plus, Ctrl+= |
| Smaller text | Ctrl+Minus |
| Reset text size | Ctrl+0 |

You can also drop a file directly onto the window to open it.

## Requirements

**Build dependencies:**

| Dependency | Purpose |
|------------|---------|
| gtk4 (4.16+) | UI toolkit (plain GTK4; the app owns its stylesheet) |
| mupdf (1.24+) | PDF / CBZ / CB7 / CBT / XPS rendering (and fallback ebook layout) |
| djvulibre (3.5.28+) | DjVu rendering |
| libarchive (3.6+) | CBR (RAR) decompression and EPUB (ZIP) reading |
| libxml-2.0 (2.9+) | XHTML / FB2 / OPF parsing for the reflow parsers |
| webkitgtk-6.0 (2.46+) | Reflow rendering for EPUB / MOBI / AZW3 / FB2 / TXT / Markdown. Fixed-layout formats (PDF / DjVu / comics / XPS) are unchanged. |
| md4c (vendored, MIT) | Markdown to HTML (GitHub dialect). Bundled in `src/md4c/`; no system dependency. |
| fontconfig | Bundled-font registration for reflow text |
| cairo (1.18+) | Surface management |
| glib (2.82+) | Data structures, threading |
| json-glib (1.10+) | State persistence |
| meson (1.4+) | Build system |

On Fedora:

```bash
sudo dnf install gtk4-devel mupdf-devel djvulibre-devel \
                 libarchive-devel libxml2-devel webkitgtk6.0-devel \
                 fontconfig-devel cairo-devel glib2-devel json-glib-devel \
                 meson gcc
```

## Building

We standardize on `builddir` as the output directory. Do not use `build` to avoid confusion.

```bash
meson setup builddir
meson compile -C builddir
```

Dev runs need the schema compiled in-tree, which the build does for you: run the binary with `GSETTINGS_SCHEMA_DIR=builddir/data`, or `meson devenv -C builddir` for a subshell with it set. A native install (`meson install`) compiles the schema cache into the prefix itself via a post-install step, so an installed binary launches with no environment overrides; DESTDIR-staged installs (distro packaging) skip post-install scripts by design and compile their own cache.

### Flatpak (sandboxed)

A Flatpak manifest at the project root builds Framework against `org.gnome.Platform//50` with bundled MuPDF and DjVuLibre. Install locally with:

```bash
flatpak install flathub org.gnome.Platform//50 org.gnome.Sdk//50
flatpak-builder --user --install --force-clean build-flatpak io.github.virinvictus.framework.yml
flatpak run io.github.virinvictus.framework
```

The Flatpak sandbox (a separate permission boundary from the native Landlock deny described above) has no network permission, no broad filesystem access, and uses the Document portal for arbitrary file picks; `xdg-documents`, `xdg-download`, and `xdg-desktop` are reachable directly for command-line invocations.

## Usage

```bash
# Open a PDF
framework document.pdf

# Open a DjVu file
framework book.djvu

# Open a CBZ comic-book archive
framework volume.cbz
```

CBR archives are handled via `libarchive` (BSD-licensed), so RAR-compressed comics open natively without the libunrar licensing trap. The reflowable formats (EPUB, MOBI, AZW3, FB2, TXT, and Markdown) all render through WebKitGTK, the same engine Foliate uses: real text reflow with a serif reading font, light / sepia / dark themes, and live typography. The foliate-js-derived parsers (EPUB / MOBI / AZW3 / FB2) and the vendored md4c (Markdown) produce stitched HTML that the WebView renders; EPUB, MOBI/AZW3, and FB2 fall back to MuPDF's fixed layout if they won't parse, while TXT and Markdown are reflow-only. [Foliate](https://johnfactotum.github.io/foliate/) remains the more complete dedicated ebook reader.

One document per window. Multiple files open multiple windows.

## What Framework is not

- **Not an editor.** No annotations, no form filling, no signatures
- **Not a converter.** No export, no save-as, no format conversion
- **Not a file manager.** No recent files, no library, no collections
- **Not a browser.** No tabs, no multi-document within a single window
- **Not an image viewer.** No JPEG, PNG, TIFF, SVG support

## Influences and borrowed techniques

Every concrete pattern below names the upstream project, the file:line we studied, the Framework version it shipped in, and the source file where the borrow lives; the full chain of attribution, so anyone can audit the lineage. Per-source-file SPDX headers stay `GPL-3.0-or-later` regardless of source.

The four projects in the opening "what this is" line (**SumatraPDF**, **zathura-pdf-mupdf** / **Zathura**, **YACReader**, and **Foliate**, with its parser library **foliate-js**) are the explicit foundations: I picked the parts I liked most and glued them into one viewer. **Sioyek**, **Plato**, **MComix**, **Komikku**, and **Calibre** contributed targeted patterns or design references on top of that. The reflow renderer is built on **md4c** (vendored) for Markdown.

### [SumatraPDF](https://www.sumatrapdfreader.org/): *spiritual foundation, cache & threading*
Copyright © 2006–2024 the SumatraPDF project authors. Licensed [GPL-3.0](https://github.com/sumatrapdfreader/sumatrapdf/blob/master/COPYING) (compatible).

Framework follows Sumatra's "just a viewer" philosophy: performance first, no editor features, no library manager, and every action visible. Specific borrows:

- **Engine abstraction layer** (`src/EngineBase.h`, `src/EngineMupdf.cpp`): the shape of our `FwDocument` interface follows the same pattern. Conceptual reference, not a code copy.
- **Render-cache state machine** (`src/RenderCache.cpp`): per-thread `curReqs[]` with abort cookies, semaphore-driven worker dispatch, and the "promote duplicate request to head of queue" trick informed `fw-cache.c`.
- **Bytes-aware cache cap** (v0.16; `src/fw-cache.c`): `total_cached_bytes` tracking + 512 MB default `byte_cap` with `FW_CACHE_BYTES_CAP_MB` override, replacing the page-count window. Pattern from `RenderCache.cpp:178` (`FreeIfFull`).
- **In-flight render cancellation via `fz_cookie`** (v0.17; `src/fw-document-pdf.c:pdf_cancel_render`): per-render `fz_cookie` published under a separate `cookies_lock` mutex so cancel never blocks on the worker; `fz_run_page` sees `cookie->abort = 1` and bails at its next checkpoint. Pattern from `EngineMupdf.cpp:3178`.
- **Auto-reload on file change** (v0.21; `src/fw-window.c`): `GFileMonitor`-driven swap with state-restore, the LaTeX/Typst killer feature. Conceptual pattern from Sumatra's `FileWatcher.cpp` reimagined in GIO idioms.
- **Smart text selection** (v0.19; `src/fw-document-pdf.c:pdf_select_at` + `pdf_get_selection_quads`): double-click word, triple-click line, per-line drag highlights. Pattern adapted from `TextSelection.cpp` `FindClosestGlyph` / `SelectWordAt`, implemented via MuPDF's `fz_snap_selection` + `fz_highlight_selection` (which do the same thing the canonical way).

### [zathura-pdf-mupdf](https://github.com/pwmt/zathura-pdf-mupdf) and [Zathura](https://pwmt.org/projects/zathura/): *render pipeline & sandboxing*
Copyright © 2009–2024 pwmt.org. Licensed [Zlib](https://github.com/pwmt/zathura/blob/develop/LICENSE) (compatible).

zathura-pdf-mupdf's zero-copy `MuPDF`→`cairo` pipeline is the textbook minimalist implementation; the parent zathura project's render scheduler is the GLib-native blueprint Framework's cache mirrors.

- **Zero-copy MuPDF render** (pre-1.0; `src/fw-document-pdf.c`): constructs the MuPDF pixmap *around* the cairo surface buffer via `fz_new_pixmap_with_bbox_and_data` + `fz_device_bgr`, eliminating the channel-shuffle loop entirely. Pattern from `zathura-pdf-mupdf/render.c`.
- **Cached `fz_stext_page` per page** (v0.18; `src/fw-document-pdf.c:pdf_get_or_extract_stext`): lazy per-document cache populated on first text-related call. Search across 901 pages: 332 ms cold → 48 ms warm (6.85× speedup). Pattern from `zathura-pdf-mupdf/page.c`.
- **`g_thread_pool_set_sort_function` priority dispatch** (v0.14; `src/fw-cache.c:render_job_compare`): the pool reorders queued jobs by `last_view_time` so the most recently prioritized page runs next. Pattern from `zathura/render.c:94`.
- **Hue-preserving recolor** (v0.22; `src/fw-view.c` snapshot path): luminance-aware affine that flips the lightness axis while preserving each pixel's chromatic offset. Red diagrams stay red on a dark background. Conceptually similar to `zathura/render.c`'s `colorumax` HSL recolor, reduced to a 4×4 GSK matrix.
- **Landlock LSM hardening** (v0.38, EXECUTE restored v0.78; `src/fw-sandbox.c`): drops filesystem `EXECUTE` + `MAKE_*` rights at startup so a malicious document exploiting MuPDF / DjVuLibre / libarchive into RCE can't escalate to spawning a shell or planting a backdoor. `EXECUTE` is allowed only beneath the WebKitGTK helper-process and loader directories so the reflow WebView can still spawn its processes. Pattern from `zathura/landlock.c`.

### [YACReader](https://www.yacreader.com/): *comic-reading polish*
Copyright © Luis Ángel San Martín. Licensed [GPL-3.0](https://github.com/YACReader/yacreader/blob/master/COPYING) (compatible).

YACReader is the comic reader I keep going back to on Linux; its loupe and double-spread detection are the parts I wanted in Framework.

- **Magnifying loupe** (v0.24; `src/fw-view.c` snapshot path): circular zoom-around-cursor viewport, pure GPU work via `gtk_snapshot_push_rounded_clip` + scale transform + texture re-append. F7 toggle. Pattern from `YACReader/magnifying_glass.cpp`.
- **Aspect-ratio double-spread detection** (v0.27.1; `src/fw-view.c::view_page_is_spread`): pages with `w/h > 1.0` are treated as pre-rendered spreads and stand alone in facing-pages mode, with the page that would have been their natural partner orphaning so alternation resumes after.
- **Filename-based double-spread detection** (v0.37; `src/fw-document-cbr.c::cbr_is_spread_filename`): complements the aspect-ratio test by catching scanlation rips where the spread image has portrait dimensions but the filename concatenates two consecutive page numbers (`chapter01_034035.jpg`). Direct port of YACReader's algorithm at `common/comic.cpp:925-1028`.

### [Foliate](https://johnfactotum.github.io/foliate/) and [foliate-js](https://github.com/johnfactotum/foliate-js): *reflow architecture and format-parsing canon (Phase 13.1)*
Copyright © John Factotum. Foliate licensed [GPL-3.0-or-later](https://github.com/johnfactotum/foliate/blob/master/LICENSE) (compatible). foliate-js licensed [MIT](https://github.com/johnfactotum/foliate-js/blob/main/LICENSE) (compatible).

Foliate is the serious GNOME ebook reader; foliate-js is its parser library. The Phase 13.1 reflow rewrite is built on Foliate's architecture and ports format parsers from foliate-js into C. (Earlier patchnotes from v0.40.0 onward call this work "Fractal-style"; that was a slip, since the actual reference Brandon meant was always Foliate. The architectural pattern is correct; the name was wrong.)

- **Native-GTK block-model reflow** (v0.40.0–v0.75.0; **removed in v0.76.0**): structurally-typed items (paragraph, heading, image, blockquote, list, code) rendered into native widgets that wrap text natively, instead of pre-rendered to pixmaps. Pattern equivalent to Foliate's reader.js row-rendering chain. Superseded by the WebKitGTK renderer (see below) once every reflow format moved to it; the block-model widget was deleted in Phase 17.5.
- **MOBI / KF7 / KF8 / AZW3 parser** (v0.52.0 KF7, v0.55.0 KF8/AZW3; `src/fw-mobi-parser.c` + `src/fw-reflow-document-mobi.c`): PalmDB envelope walk, PalmDOC LZ77 decompressor, EXTH metadata extraction, KF7 HTML stream / KF8 part-table dispatch. C port of Foliate's mobi.js parser.
- **EPUB OPF spine walker** (v0.42.0; `src/fw-reflow-document-epub.c`): container.xml → OPF → manifest + spine + metadata; per-chapter XHTML through libxml2's HTML parser. C port of Foliate's epub.js structural walk.
- **FB2 walker** (v0.41.0; `src/fw-reflow-document-fb2.c`): FictionBook XML through libxml2; section nesting + inline styles + `<binary>` base64 images. C port of Foliate's fb2.js structural walk.
- **Block-level pagination math** (v0.48.0–v0.75.0; **removed in v0.76.0**): viewport-driven block-level pagination. Pattern conceptually from Foliate's paginator.js. Removed with the block-model renderer in Phase 17.5; the WebKitGTK path delegates pagination to the web engine (CSS).
- **WebKitGTK renderer for EPUB** (v0.68.0, Phase 17; `src/fw-webview.c`): Foliate renders EPUB by handing its content to a web engine rather than reconstructing layout itself, because EPUB is HTML and CSS underneath. Framework follows the same approach for EPUB, keeping the foliate-js-derived spine / manifest / NCX parsers and feeding their stitched-HTML output to a `WebKitWebView`. Every reflow format (EPUB, MOBI/AZW3, FB2, TXT, Markdown) renders through this path.
- **Reading-position persistence** (v0.50.0; `src/fw-state.c`): the saved reading position (anchor + scroll fraction, stored as `webview_pos` JSON for reflow documents) survives across sessions. Pattern from Foliate's reader.js.

### [Calibre](https://calibre-ebook.com/): *web-engine-for-ebooks design (Phase 17)*
Copyright © Kovid Goyal et al. Licensed [GPL-3.0](https://github.com/kovidgoyal/calibre/blob/master/LICENSE.rst) (compatible).

Calibre's e-book viewer renders EPUB by handing its (HTML+CSS) content to a web engine (QtWebEngine) rather than reconstructing layout itself. That is the design Framework adopted in the Phase 17 pivot; the commit that started it is literally titled "moving from foliate to calibre as an epub base." Design/technique reference, not a code copy: Calibre's viewer is Python/JS on Qt, Framework's is C on WebKitGTK.

- **WebKitGTK reflow renderer** (v0.68.0+; `src/fw-webview.c`, `src/fw-reflow-html.c`): every reflowable format (EPUB / MOBI / AZW3 / FB2 / TXT / Markdown) is converted to one stitched HTML document and rendered in a `WebKitWebView`, the same web-engine strategy Calibre's viewer and Foliate both use. Framework keeps the foliate-js-derived parsers and md4c, and feeds their HTML to the engine; typography and themes are CSS.

### [Sioyek](https://sioyek.info/): *zoom transitions, async search, threading hybrid*
Copyright © Ali Mostafavi. Licensed [GPL-3.0](https://github.com/ahrm/sioyek/blob/main/LICENSE) (compatible).

Sioyek's `pdf_renderer.cpp` is the most carefully tuned single-document Linux MuPDF reader I found.

- **`try_closest_rendered_page` zoom transition** (v0.28; `src/fw-cache.c::fw_cache_get_texture`): each `CacheEntry` retains up to 3 prior-zoom snapshots; nearest-zoom slot returned for GTK to auto-scale, so continuous Ctrl+scroll zoom shows a sharp preview instead of a blurry one-zoom-back fallback. Pattern from `pdf_renderer.cpp:236`.
- **TTL+LRU hybrid eviction** (v0.26; `src/fw-cache.c`): `last_access_us` per `CacheEntry` bumped on every hit; bytes-cap eviction sorts outside-priority candidates oldest-first. Pattern from `pdf_renderer.cpp:269` `delete_old_pages`.
- **Async, progressive search worker** (v0.7; `src/fw-search.c`): dedicated worker thread scans page-by-page and posts hits back to the main loop via signals as they're found, with generation-counter cancellation. Pattern from `pdf_renderer.cpp::run_search`.
- **Hybrid threading model** (validated as not currently needed in v0.36; tracked as fallback): one parent `fz_context`, per-thread `fz_clone_context`, per-(thread, path) `fz_document`. Sits between Sumatra's full-clone and Framework's 8-independent-document model on the memory/parallelism curve. Stays as a roadmap option if a memory-constrained deployment target ever shows up.

### [Plato](https://github.com/baskerville/plato): *memory-pressure reference*
Copyright © 2017 Bastien Dejean. Licensed AGPL-3.0.

Plato runs MuPDF on Kobo e-readers (single-core ARM, ~256 MB RAM). **Technique reference only**: AGPL-3.0 is not source-compatible with our GPL-3-or-later, so no code is copied.

- **Per-instance MuPDF store size scaling** (v0.26; `src/fw-document-pdf.c:pdf_pick_store_size`): Plato uses a 32 MB MuPDF store cap (`crates/core/src/document/mupdf_sys.rs:37`), half of what Sumatra's `FZ_STORE_DEFAULT` and Framework's biggest tier pick. The discrepancy seeded Framework's file-size-aware ladder (16/32/64/128 MB) so novels don't pay textbook overhead and textbooks aren't pinched. Sioyek (lets MuPDF pick) and Sumatra (uses default) were the other two reference points.

### [MComix](https://sourceforge.net/projects/mcomix/): *manga RTL navigation*
Copyright © Pontus Ekberg et al. Licensed [GPL-2.0-or-later](https://sourceforge.net/projects/mcomix/) (compatible; combined work distributable under GPL-3-or-later).

- **Manga mode RTL navigation** (v0.27; `src/fw-window.c::on_key_pressed`): F4 toggle that swaps Left/Right arrow page-nav semantics: Left advances, Right goes back, following the reading order of Japanese manga. Conceptual pattern from MComix's `event.py`. Combined with facing-pages, also flips left/right within each pair so the lower-numbered page sits on the right.

### [Komikku](https://gitlab.com/valos/Komikku/): *manga / webtoon reader UX*
Copyright © Valéry Febvre et al. Licensed [GPL-3.0-or-later](https://gitlab.com/valos/Komikku/-/blob/main/COPYING) (compatible).

Native GNOME manga / webtoon reader. Reference for the comic-mode UX work.

- **Webtoon mode (zero-gap continuous strip)** (v0.27; `src/fw-view.c::recompute_layout`): F5 toggle drops `PAGE_GAP` to zero so vertically-laid-out long-strip comics stitch into one continuous canvas. Conceptual pattern from Komikku's reader pager.
- **Facing pages with cover-standalone** (v0.27; `src/fw-view.c::view_page_is_paired`): F10 toggle pairs pages 1+2, 3+4, etc., with page 0 as the standalone cover. Mirrors how a physical book opens.
- **Reader-pager pattern reference**: secondary reference for the reflow rewrite, alongside Foliate itself.

### Bundled libraries (vendored source)

- **[md4c](https://github.com/mity/md4c)** (0.5.2): Markdown-to-HTML, GitHub dialect (tables, task lists, strikethrough, autolinks). Copyright © Martin Mitáš. Licensed [MIT](https://github.com/mity/md4c/blob/master/LICENSE.md) (compatible). Vendored in `src/md4c/` (parser + HTML renderer + entity table), built as a separate static library; the upstream `LICENSE.md` and the per-file MIT headers are preserved unchanged. Drives the Markdown reflow backend; `MD_FLAG_NOHTML` disables raw-HTML passthrough so an untrusted `.md` can't inject script into the WebView.

### Rendering engines (system libraries, no source vendored)

- **[MuPDF](https://mupdf.com/)**: PDF / XPS / EPUB / MOBI / FB2 / CBZ rendering, structured-text extraction, font/image stores. Copyright © Artifex Software. Licensed [AGPL-3.0](https://www.gnu.org/licenses/agpl-3.0.html). The shipping binary is effectively AGPL because of this link; see the [License](#license) section.
- **[DjVuLibre](http://djvu.sourceforge.net/)**: DjVu rendering. Copyright © Léon Bottou et al. Licensed [GPL-2.0-or-later](https://djvu.sourceforge.net/COPYRIGHT.html).
- **[libarchive](https://www.libarchive.org/)**: RAR / 7-Zip / tar / ZIP enumeration for the CBR backend (so we can ship CBR support without the libunrar licensing trap). Copyright © Tim Kientzle et al. Licensed [BSD-2-Clause](https://github.com/libarchive/libarchive/blob/master/COPYING).

### Platform (system libraries, no source vendored)

- **[GTK](https://www.gtk.org/)** (4.16+): UI toolkit (plain GTK4; the app owns its stylesheet, libadwaita was dropped in v0.80.0). LGPL-2.1-or-later.
- **[WebKitGTK](https://webkitgtk.org/)** (6.0, 2.46+): the web engine that renders the reflow formats (EPUB / MOBI / AZW3 / FB2 / TXT / Markdown). LGPL-2.1 / BSD.
- **[Cairo](https://www.cairographics.org/)** (1.18+): image surface management, the buffer MuPDF and DjVuLibre render directly into. LGPL-2.1-or-later / MPL-1.1.
- **[GLib](https://docs.gtk.org/glib/)** (2.82+): data structures, threading (`GThreadPool`), GObject, async I/O via GIO (file monitoring, archives, portals). LGPL-2.1-or-later.
- **[JSON-GLib](https://gnome.pages.gitlab.gnome.org/json-glib/)** (1.10+): per-document state persistence at `$XDG_DATA_HOME/framework/state.json`. LGPL-2.1-or-later.
- **[Pango](https://docs.gtk.org/Pango/)** (via GTK): text layout for the search bar and dialogs. LGPL-2.1-or-later.
- **[Linux kernel Landlock LSM](https://landlock.io/)** (kernel 5.13+, ABI 1+): process-scoped filesystem sandboxing applied at startup. Optional at runtime; the binary degrades to a no-op on older kernels.

### Tooling

- **[Meson](https://mesonbuild.com/)** (1.4+) and **[Ninja](https://ninja-build.org/)**: build system.
- **[gettext](https://www.gnu.org/software/gettext/)**: i18n scaffolding (active translations are TBD; the infrastructure is wired).
- **[gcc](https://gcc.gnu.org/)** / **[clang](https://clang.llvm.org/)** + **[AddressSanitizer / UndefinedBehaviorSanitizer](https://github.com/google/sanitizers)**: used during development; not shipping deps.

Thanks to the [GTK](https://www.gtk.org/) project for the platform that makes this kind of single-purpose viewer possible at all.

## On the site

The [Framework entry](https://virinvictus.github.io/codex/framework/) in the Vir Invictus software catalogue.

## License

Framework's source code is licensed under the [GNU General Public License, version 3 or later](LICENSE).

Because Framework links against [MuPDF](https://mupdf.com/) (AGPL-3.0), the **shipping binary** is effectively AGPL-3.0: redistributors must make corresponding source available. Framework's *source* remains GPL-3-or-later: when distributing source, recipients may choose any GPL version 3 or later.

When techniques from GPL-3 sources (SumatraPDF, Sioyek, YACReader, Foliate, Komikku, Calibre) are incorporated, the resulting combined work is distributable under GPL-3 (the common denominator). Zlib techniques (Zathura, zathura-pdf-mupdf), MIT code (foliate-js techniques; the vendored md4c library), and GPL-2-or-later techniques (MComix) are also cleanly compatible. Plato (AGPL-3.0) is technique-reference only; no code is copied. The original authors are credited in the [Influences](#influences-and-borrowed-techniques) section above and our SPDX headers stay `GPL-3.0-or-later` regardless of source.

## Support

If Framework's useful to you and you'd like to chip in:

- liberapay · [liberapay.com/bdkl](https://liberapay.com/bdkl/)
- bitcoin
  ```
  bc1qkge6zr45tzqfwfmvma2ylumt6mg7wlwmhr05yv
  ```
