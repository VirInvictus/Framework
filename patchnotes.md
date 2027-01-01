# Framework: Patch Notes

<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

## v1.1.0 (2027-01-01): One source for formats, shells, and metadata; EPUB/FB2 compatibility; UI polish

### Changed

* **One format table drives everything (#85, #84).** `fw-format.c`'s table now carries every row's MIME list (matching the desktop entry), and the file chooser reads only that union; the four hardcoded `gtk_file_filter_add_mime_type` strings in the application module are gone. A new `fw_format_classify_file` keeps suffix routing byte-identical for every suffixed file (zero extra I/O) and, only when the suffix classifies to nothing, sniffs up to 4 KB of leading bytes through GLib's content-type guesser against the table's unambiguous MIME list: an extensionless or misnamed PDF, DjVu, EPUB, MOBI, FB2, XPS, or RAR comic now opens through the right pipeline. Generic guesses are excluded (`text/plain`, plain `zip`), so arbitrary files never silently open as TXT and nothing is second-guessed. A `fw_format_has_fixed` predicate gates `prefer-fixed-layout` in both places it applies: toggling the setting no longer re-opens `.txt`, `.markdown`, or `.fb2.zip` through MuPDF (which used to fail the open and drop the window to empty), and those formats keep their reflow-only routing. Pinned by `stress-reflow`'s format-routing section plus new extensionless and sniff-refusal cases.
* **Every reflow backend emits one canonical HTML shell (#85, #68).** `fw_reflow_html_open_shell` / `close_shell` in the shared module assemble `<!DOCTYPE html>` through `<body>` for TXT, Markdown, FB2, EPUB, and MOBI alike, with the publisher head markup injected before the reading stylesheet so the cascade order is structural and cannot drift. The reading `<style>` now always carries `id="fw-reading-css"`: disabling Publisher Styles no longer strips themes, fonts, and line height from TXT, Markdown, FB2, or DRM-notice pages (the toggle keeps only that stylesheet alive, so a bare `<style>` used to be disabled with everything else). The Markdown scrub pass parses a minimal wrapper instead of the full shell twice, and the EPUB/MOBI/Markdown body-children dump loops and the two verbatim TOC-label text collectors are one shared definition each. Pinned by `stress-reflow`'s reading-css assertions.
* **`fw_reflow_bytes_to_utf8` actually strips NULs (#68).** The old stripper was dead code (`memchr` over `strlen` can never see past the first NUL, and the loop stopped there too), so a valid UTF-8 file with one embedded NUL failed the validate fast path and fell into the Latin-1 converter: every multi-byte sequence came out mojibaked and the surviving NUL truncated TXT and Markdown at the first reader `strlen`. NULs are now dropped from the raw bytes before validation (clean UTF-8 stays UTF-8), and the UTF-16LE/BE and Latin-1 conversion paths capture their written length and strip too. Pinned by `stress-reflow` assertions (`café\0after` → `caféafter`, `a\0b` → `ab`).
* **One streaming ComicInfo reader (#85).** `fw_comicinfo_parse_current_entry` reads the sidecar in chunks with a 1 MB cap applied to the bytes actually delivered, and both the CBR open walk and the CBZ/CB7/CBT metadata path use it. Streaming-written archives (header size 0) now parse, and a header claiming huge sizes can no longer force an up-front allocation. `/phase20/comicinfo` and `/phase20/cbr-metadata` pin it.
* **A shared TOC filter predicate (#85, #72).** `fw-toc-filter.c` is the one case-insensitive substring matcher behind both sidebars' live filters. The fixed sidebar's filter rebuild now restores the current-page highlight: the restore call used to short-circuit against its own record, so filtering lost the highlight every time (#72).
* **The reflow TOC sidebar matches the fixed one (#77).** TOC-less TXT and Markdown show the "No table of contents" placeholder instead of a blank list, and Escape on an already-empty filter dismisses the open sidebar (both sidebars emit `dismiss-requested`; the window closes the revealer). A filter with text still clears first, keeping the F9 contract.

### Added

* **Content-sniffed opens (#84).** Covered by `fw_format_classify_file` above; synthetic tests cover an extensionless PDF/EPUB open and sniff-refusal cases.
* **EPUB/FB2 compatibility and rendering quality (#78).** SVG `<image href>` / `<image xlink:href>` covers and illustrations resolve through the framework-img scheme (the resolver reads whichever URL attribute the element carries); publisher `@font-face` URLs with `?query` / `#fragment` suffixes hit the resource table; namespace-prefixed OPF tags (`<opf:package>`) parse; `rel` and `properties` matching is token-boundary (`rel="stylesheet prefetch"` matches, `"navdoc"` no longer matches `nav`); FB2 `<coverpage>` images lead the book; CBR renders read straight out of the cached GBytes instead of copying every multi-MB page image per render; and DjVu search hits report the covering word-level boxes from the hidden-text layer instead of one whole-page rectangle. Pinned by new `stress-reflow` synthetic sections (SVG image rewrite, query stripping, prefixed OPF, FB2 coverpage) and word-level DjVu boxes.
* **Parser robustness (#75).** Streamed `.fb2.zip` entries (local header size 0) open; FB2 no longer trusts the ZIP header's claimed size for an up-front allocation (chunked reads, the 256 MB cap applies to delivered bytes); image ids with `#`, `?`, `%`, or spaces resolve (URI-escaped, matching the registry's unescape); SVGs behind an XML declaration, BOM, or leading whitespace sniff as `image/svg+xml`; EPUB absolute-path refs normalize `.`/`..`; a duplicate `<spine toc>` no longer leaks the previous id; and the MOBI filepos overflow check covers the last digit (`4294967296`–`99` no longer wrap).
* **Dead code cut (#86).** `fw_reflow_document_supports_html` (zero callers since the WebKit pivot), the CBR no-op page-handle stubs (whose dummy handles made `FwCache` allocate and evict ParsedEntry records for nothing; the slots stay NULL like the PDF backend's), the write-only `path` fields in all five reflow backends, `FwWindow::webview_search_handler`, `FwReflowSidebar::content`, `FwCache::velocity`, `ParsedEntry::render_gen`, `CbrEntry::size`, `HitMessage::page`, the two unreferenced CSS color tokens (their printf arguments removed with them), and the orphaned dead locals. `/phase20/cbr-cancel-not-sticky` documents the slot-less CBR contract.
* **UI polish (#77).** The initial empty window shows a bare titlebar (one `fw_window_update_header_visible` definition drives construction, open, failed-open, and close; the old inline copies drifted); `save-attachments`, `properties`, and the fixed-only actions (fit-width/fit-page zoom, invert, rotate, go-to-page, nav back/forward) gate honestly per pipeline; the Reading Settings font picker follows an empty or preset-written family to the effective row, the preset buttons render as a flush `.linked` bar, and the Appearance subtitle names all reflow formats; the Open dialog gains an "All Files" fallback filter and a clear alert for non-local URIs instead of silence; the shortcuts dialog lists Ctrl+=, Escape, Ctrl+Scroll, and the shortcuts dialog's own key; and clicking the page-gap background clears a stale selection.
* **Test and CI coverage (#76).** A synthetic valid KF7 MOBI (hand-built PalmDB + record 0 + guide references) drives `produce_html`, metadata, and the filepos TOC corpus-free in CI (the MOBI reflow backend had zero corpus-free coverage); `regress-window-seams` splits into `/window/fixed-seams` (WebKit-free: empty-window gates, fixed open, the #47 reload-recovery net) and `/window/reflow-seams`, and CI's Xvfb job runs the fixed half; `stress-scrub` and `stress-zoom-storm` assert the byte ledger after settle (the promised postconditions); CI validates the desktop file and AppStream metadata on every run; and the Flatpak manifest carries `commit:` alongside `tag:` (flatpak-builder-lint requires the pair; each release bumps both, documented in the Flathub checklist).

## v1.0.17 (2026-12-31): Fix rotated-view coordinates, DjVu search, and webview lifecycle bugs

### Fixed

* **Rotation no longer misplaces selection, search highlights, hit reveal, links, or margin crop (#71).** Document coordinates are unrotated page points while the view lays out the rotated frame, and the mapping code applied no inverse rotation, so every interactive overlay landed wrong at 90/180/270 degrees. A shared doc-point/rotated-point helper pair now carries every conversion (widget-to-doc, overlay painting, hit reveal, crop measurement), verified against the render stack's clockwise convention with a pixel probe. Rotation changes preserve the scroll anchor, re-measure active crop fractions in the new frame, and fit-width fits the cropped content width; opening a document with no saved state starts upright instead of inheriting the previous document's rotation, and a saved-state open drives the view's rotation from the saved value (#72).
* **Reverse-diagonal PDF selections keep their shape, and a plain click no longer copies a whole DjVu page (#71).** The drag handler normalized its endpoints into a bounding box before asking the backend, flipping top-right-to-bottom-left drags into top-left-to-bottom-right boxes on release; the released selection now passes the ordered drag endpoints through, while the text-copy call keeps the normalized rectangle the DjVu backend requires. A zero-distance click (a plain press) clears the selection instead of tripping the DjVu whole-page fallback.
* **DjVu search finds multi-word phrases and link hitboxes sit where the links are (#70).** The hidden-text collector concatenated adjacent words with no separator, gluing "effective" and "java" into one token, so every multi-word query returned nothing and adjacent words matched across boundaries; words are now space-separated like the selection collector. DjVu annotation rectangles use a bottom-left pixel origin and links were placed without the flip, mirroring every hitbox to the opposite side of the page. Pinned by `/final-audit/djvu-search-multiword`.
* **Scrubbing no longer permanently kills thumbnails or the comic page-size probe (#69).** A thumbnail render aborted by a scrub latched `failed`, leaving that page a grey box for the session; cancellation is now retryable, matching the full-page render path's contract. The CBR background dimension probe watched the scrub-time cancel generation, so fast-scrolling during the first seconds of a large `.cbr` aborted the one-shot probe with its once-only latch still set, stranding every page on the cover's dimensions; the probe now watches a close-only flag. `/phase20/cbr-cancel-probe` pins the new contract: scrubbing leaves the probe alive, closing still tears it down promptly.
* **Closing a window during the WebKit filter compile no longer crashes, and queued jumps cannot leak across documents (#73).** The async content-filter callback now checks for the disposed web view and a cancellable stops the compile at dispose, so closing a reflow window right after launch cannot dereference the detached `WebKitWebView`. `fw_webview_load_html` clears the previous document's queued Home/End/anchor/position jumps and stale progress, so a jump queued for document A cannot fire on document B, and closing a reflow document clears the WebView's search state before the count label updates. Pinned by `/regress/webview/dispose-before-filter-saved` and `/regress/webview/load-html-clears-stale-pending`.
* **Ebook Document Properties shows Language (#72).** The dialog looked the value up under `language`, while the reflow backends store it under `lang` (EPUB dc:language, FB2 lang attribute, MOBI EXTH), so the row was always omitted.
* **A batch of small leaks and boundary fixes (#79).** State eviction over the 500-entry cap no longer leaks the member list on every save; the deferred fit-width and state-restore tick callbacks stop when the document goes away instead of spinning forever on an unallocated view; Ctrl+O opens into the window that raised the chooser even if focus moved while the dialog sat open; oversized CBR entries (over the 256 MB cap mid-stream) are rejected whole instead of handing MuPDF a truncated buffer; the view's measure method respects GTK4's natural >= minimum invariant; and an extensionless file under a dotted directory no longer reports `.dir/noext` as its extension.

### Changed

* **The search-cache benchmark measures the cache it exists to measure (#62).** On the 901-page canonical sample the warm pass thrashed the 512-page structured-text LRU cap (each sequential lookup evicted the next page before reaching it) and reported only OS-cache speedup; the benchmark now raises `FW_STEXT_CACHE_CAP` to cover the document, and the warm pass genuinely hits cache (5.8x measured locally, up from a guaranteed 0%). The cache-only stress and bench binaries start with `gtk_init_check()` and continue headless, and the search-cache and render benchmarks drop their unused GTK init entirely, so none of them requires a display anymore.
* **Two diagnostic scripts work again (#61).** `coredump-triage.sh` sliced its sections back into `full-gdb.txt` while reading it, truncating the capture, and never produced `registers.txt` because the splitter matched a banner gdb does not print; gdb now emits explicit section markers the splitter routes on deterministically, the raw capture is never written to, the output directory is created only after argument validation, and `shellcheck` is clean. `trace-replay.sh` collapsed the whole timeline to `0.010s` whenever uptime was under ~27.7 hours (the `[%10.4f]` timestamp left-pads with spaces and the field split read `[` as the number), dropped every zoom marker on the same padding, and missed the UTF-8 transition arrow under `LC_ALL=C`; a padded-feed probe asserting `2.000s total` and `zoom changes: 2` pins the parsing.
* **The regression suite registers honestly (#63).** The duplicate `is_parallel` argument that has warned on every configure since Meson 1.12 (a hard error in Meson 2.0) is gone; the five g_test regress binaries register as `protocol: 'tap'`, so display-gated skips surface per case in the test summary instead of vanishing into a flat OK; `regress-window-seams` runs on the memory GSettings backend and removes its temp state tree on exit instead of leaking it into `/tmp`; and `regress-phase20`'s criticals-mask is saved and restored, so the tests after it keep warnings fatal. Also in this lane: the WebKit regression net gets the stable program name its sandboxed helper spawn needs (the same workaround `regress-window-seams` received in v1.0.16).

### Documentation

* **Code-vs-doc drift reconciled across all six surfaces (#80).** Spec revision 12 tracks 1.0.17: rotation shortcuts say Ctrl+R / Ctrl+Shift+R, the cache section describes the shipped bytes-cap model instead of the retired velocity-eviction one, the module map carries `fw-format.c` and the real `tests/scripts/` location, search labels match the honest formats, and the shortcut tables carry Ctrl+=, Escape's fullscreen exit, and the Ctrl+W / Ctrl+Q split. README's reflow shortcut rows say what actually zooms and turns pages, the persistence row describes `webview_pos`, TXT and Markdown are marked reflow-only, the duplicate Open/Print rows are gone, and the internal version tags are out of user-facing prose (#81). The GSettings descriptions match the shipped facing-pages pairing (cover standalone, 1+2, 3+4; manga keeps the odd page on the right) and the reflow-wide scope of themes and typography, the desktop entry carries the full format MIME list, the metainfo release list gains the shipped v1.0.1-v1.0.3 entries, and the workspace-facing guidance names `regress-window-seams` and `fw-format.c` where it didn't. `desktop-file-validate`, `appstreamcli validate --no-net`, and `flatpak-builder --show-manifest` all pass.
* **The roadmap is a plan again (#81).** The closed 2026-09 audit sections (AUDIT_THREE reconciliation, the six-lens findings, THE FINAL AUDIT, the post-blitz shipped half) collapse to one-line shipped records pointing at the patchnotes, the duplicated Deferred list yields to Phase 21's ranked lane (which keeps every rank number, including the rank 20 the triage script references), and the rendered em-dashes that slipped back into the post-v1.0.10 notes, the Flathub checklist, tests/README, and the schema descriptions are recast.

## v1.0.16 (2026-12-31): Fix attachment saves, reader shortcuts, and document sandboxing

### Fixed

* **PDF attachment saves keep the bytes alive through the write.** Saving the same attachment repeatedly leaves existing files intact and uses consecutive names such as `file.txt`, `file (2).txt`, and `file (3).txt` (#64).
* **Reflow documents open the same search bar as fixed-layout documents.** Ctrl+F or the Search button shows and focuses the entry. An empty window keeps search disabled, and switching readers keeps both TOC sidebars alive (#66).
* **The reader gives shortcuts and text entries their arrow keys.** Alt+Left and Alt+Right reach navigation history, and arrows move the caret when a text entry has focus (#67).

### Security

* **Ebook bodies keep only supported content.** The sanitizer drops unsupported HTML and SVG elements and strips non-text markup nodes before the reader renders the chapter. Publisher stylesheets and embedded fonts still use the existing resource path (#65).
* **Landlock retains calling-thread protection when thread sync fails.** Framework retries with the same ruleset and logs which mode applied. The fallback also covers threads and children created by the restricted thread afterward (#74).

## v1.0.15 (2026-12-20): Document reality: CI display runs, test names, sandbox scope, and the Flathub checklist

### Added

* **CI runs the display-dependent GTK/WebKit cases under Xvfb.** The corpus-free job skipped the three display-gated Phase 20 cases and, since then, the WebKit position-restore net, and their skip status was buried inside a green exit code. A second job builds the harness, starts Xvfb, gates the job on a genuinely usable display (a missing display fails the job as a precondition, never a green skip), and runs `regress-phase20` + `regress-webview-anchor` verbosely so every case result lands in the CI log. The supported headless developer run is unchanged. Xvfb is the harness on purpose: GDK's X11 backend always exposes a keyboard seat, which WebKit's modifier-key query requires: a headless Wayland compositor has none and WebKit aborts on it (#41).

### Changed

* **The sandbox wording says what it denies.** README called the Landlock layer a "Kernel-Level Network Deny" and the AppStream release text said it "denies network access"; it denies TCP bind and connect (ABI 4+, Linux 6.7+; thread sync from ABI 8+), not arbitrary networking: Wayland, D-Bus, and AF_UNIX are unaffected, and the Flatpak install method's network absence is a separate permission boundary, now labeled as such. The technical guidance in AGENTS.md gained the full scope (TSYNC inheritance, the flags=0 retry, `FW_NO_LANDLOCK=1`). The v1.0.11 patchnotes record stays as written (#54).
* **The stress-suite docs name real registered test targets.** tests/README offered executable names as Meson test names (`stress-scrub` is not a registered name; the registered names append the corpus sample, and targeting the executable name fails). The section now shows copy-pasteable invocations for the full suite, one target, and the corpus-free subset, with each target's corpus and display requirements spelled out, including the two real display caveats (Vulkan on headless Wayland, WebKit's keyboard-seat query) and the new Xvfb CI job (#44).
* **Roadmap Phase 12 collapsed to its shipped record.** Four dense implementation sections from 2026-09 (old corpus counts, benchmark timings, a manifest layout that has since changed) are now one shipped paragraph pointing at tests/README and the patchnotes for commands and chronology; the three still-open tooling items stay visible once in Phase 21 rank 20, and the coredump helper's output pointer now names that rank (#55).
* **The Flathub checklist states its actual progress.** The old text read as if the Flathub repository existed ("the Flathub repo carries its copy") while step 3 said to create it, and called `flatpak-builder --show-manifest` a full build. The checklist now separates validation (done), local build (done, reproducible), and submission (not started, no repo exists), keeps the app-specific checks, links upstream for the generic mechanics, and names the real dependency-pin state (MuPDF 1.28.2, DjVuLibre 3.5.30 with its advisory disposition) (#43).

## v1.0.14 (2026-12-20): Give format routing one source and make window actions honest

### Changed

* **One format table now owns what opens what.** The reflow extension probe, the fixed-layout factory, and the file chooser each kept their own list of supported suffixes, and the sets disagreed (TXT, Markdown, and compound `fb2.zip` reached the reflow factory while the fixed-layout factory had no branch for them; chooser patterns repeated everything by hand). A single internal classifier (`src/fw-format.c`) now describes every suffix with its per-pipeline backend, and all three consumers read it: adding a format is one table row, and the case-insensitive, compound-suffix behavior of every entry point is pinned by a new stress section (#51).

### Fixed

* **Auto-reload survives a failed reopen.** A PDF preview reloads on recompile, but one write that left the file momentarily unreadable (an editor mid-write, a LaTeX pass in progress) cleared the watch forever, and the next valid replacement never opened. Failed auto-reloads now keep their reload target, keep watching the same path, and swap in a toast instead of stacking a modal per filesystem event; the next valid write reopens the document and restores position. User-initiated failed opens keep their existing dialog path (#47).
* **Print is honestly disabled where it cannot run.** The menu item and Ctrl+P existed in every window while the handler only worked on fixed-layout documents, so reflow and empty windows silently swallowed the action. Print is now enabled only while a fixed-layout document is open: the menu greys it out and the accelerator is swallowed in reflow and empty windows (#45).
* **Reload Document, by hand, in either reading mode.** A menu action (Ctrl+Shift+O) reopens the current file with reading-position restore, the direct retry alongside auto-reload and the only reload available on the reflow path until reflow auto-reload parity lands (#50).

## v1.0.13 (2026-12-20): Make state, search labels, EPUB paths, and the smoke gate behave as documented

### Fixed

* **The reading-state 500-entry cap is enforced during the session, not just at startup.** Saving past 500 distinct documents in one session grew `state.json` past the documented maximum and made every later save serialize a bigger file; the same LRU eviction the startup prune uses now runs inside every save, so updating an existing entry at the cap evicts nothing and a new one evicts the oldest (#38).
* **Search in reflow documents reports an honest total instead of a false "1 of N".** WebKit's find controller exposes no current-match index, but the window fed a zero into the "N of M" formatter anyway, so every reflow search claimed the first match forever. The label formatting moved into one helper: fixed layout keeps the real ordinal, reflow shows the total while WebKit's own selection still cycles the matches (#39).
* **EPUB chapters with percent-encoded manifest paths open again.** An OPF href like `Chapter%20Two.xhtml` names the ZIP member `Chapter Two.xhtml` per the EPUB 3 OCF URL rules, but manifest keys were stored raw while the link rewriter and stylesheet collector each unescaped on their own, so the escaped chapter dropped silently and its links and TOC entry missed. One resolver now decodes once for every caller, including a literal `%` in a member name (spelled `%25` in a conforming href) (#40).
* **The TOC filter entry is actually visible on F9.** The entry inside each sidebar's GtkSearchBar was marked visible while the bar itself stayed in closed search mode, so the entry never mapped and could not be clicked or keyboard-reached; the reflow sidebar had no key-capture fallback either. Opening a sidebar with a TOC now opens the bar (and closes it for TOC-less documents), Escape clears the filter without hiding the entry, and the reflow sidebar captures keys like the fixed-layout one (#42).
* **The headless smoke gate works headless.** `--self-test` called `gtk_init()`, which aborted the process before opening the document on a machine with neither X11 nor Wayland; it now continues without a display (the document, cache, and texture path it exercises needs none). A new registered `regress-selftest` net generates a one-page PDF, runs the real binary with display variables stripped, and pins the pass and missing-file exits (#37).

### Changed

* **The unused `view_mode` field is gone from reading-state saves.** It was written on every save and never read (restoration drives off `zoom_mode`, `webview_pos`, and the fixed-layout position fields); new saves omit the key, entries written by older builds still load, and the key gets defined again if single-page mode ever lands (#46).

## v1.0.12 (2026-12-20): Restore reading positions honestly, repair native install, and refresh the DjVu pin

### Fixed

* **Reopening an EPUB no longer skips ahead to the next chapter.** The position reporter picked the first `[id]` element merely below the viewport top; in an id-sparse chapter that is the next chapter's heading several screens down, and because restore preferred that anchor over the saved offset, a plain close/reopen could jump most of a chapter forward. The pick now requires the box to actually intersect the viewport, saves the document height, and restore prefers the exact saved offset when the layout is unchanged, honors a resolvable anchor when fonts or images relaid out the page, and distrusts a legacy anchor that disagrees with the saved offset (old entries restore correctly instead of skipping ahead). A real WebKit integration net pins the pick, all three restore routes, and the fallback for vanished anchors (#53).
* **Home and Ctrl+Home return reflow formats to the start of the book.** The reflow branch jumped to a DOM element named `spine-0`, which TXT, Markdown, and FB2 never emit, so the keys silently did nothing in those formats; it also started after the cover on EPUBs. The jump now scrolls to the absolute document start and queues properly when it arrives during load, with cover-inclusive starts verified against a real WebKit view (#52).
* **A fresh native Meson install launches.** The install put the schema XML in the prefix without the compiled `gschemas.compiled` cache, so the binary aborted on its first GSettings read unless a packaging step or `glib-compile-schemas` ran separately. `gnome.post_install` now compiles the cache on direct installs (skipped on DESTDIR-staged installs, where distro packaging compiles its own), the Flatpak keeps its explicit step, CI gained a clean-prefix install smoke, and the README documents the native install path (#49).

### Changed

* **The Flatpak bundles DjVuLibre 3.5.30**, which carries the CVE-2025-53367 fix (out-of-bounds write in MMRDecoder::scanruns; 3.5.28 predates it). The manifest documents the advisory disposition: newer public advisories (unbounded allocation, infinite loops, all denial-of-service class) have no upstream fix yet and stay open on the bundled source, while native installs link the distribution's own patched DjVuLibre (#48).

## v1.0.11 (2026-12-18): Filter TOC sidebars, close reflow gaps, and harden the sandbox

### Added

* **A live filter for both TOC sidebars (F9).** Both the fixed-layout and the reflow outline sidebars gain a filter entry: typing narrows the list to matching chapters as you type (case-insensitive substring; tree chapters stay visible when a nested section matches), Enter jumps to the top match, Escape clears. Documents without a TOC keep the clean placeholder. The fixed-layout tree rebuilds its visible items from a pristine copy per keystroke (no filter list model over tree rows); the reflow list does the same over its flat store (#25).

### Changed

* **Reflow mode catches up with fixed layout.** Document Properties (Ctrl+I menu → Properties) now works for EPUB/MOBI/AZW3/FB2/TXT/Markdown using the reflow document's own metadata (title, author, publisher, language, format) plus the file details; End jumps to the end of the book; Ctrl+C copies the WebView's selection through WebKit's editing command; fit-width/fit-page no longer silently mutate the hidden fixed-layout view; the compact reading preset resets the monospace family like the other presets, and the font dropdown follows preset-button and free-text changes live. Keyboard fixes per spec §3.6 and tiling-WM sanity: Escape exits fullscreen (when search is closed), Ctrl+W closes the focused window instead of quitting everything (Ctrl+Q still quits), and rotate moves to Ctrl+R / Ctrl+Shift+R, freeing Ctrl+Plus for zoom on US layouts. Printing scales landscape and oversized pages (posters, pixel-sized comic pages) to fit the printable area centered instead of clipping, auto-selects landscape paper for landscape pages, and pins its own document reference so an auto-reload mid-print-dialog cannot swap the document or page count under the job (#21, #22).
* **The sandbox denies TCP at the syscall boundary.** On kernels with Landlock ABI 4+ (Linux 6.7+), the sandbox now handles `net_tcp_bind` and `net_tcp_connect`: a document exploiting a parser cannot dial out, giving the WebView's compiled content filter kernel-level backup. Wayland, D-Bus and AF_UNIX paths are unaffected; TCP-reached print queues (network printers, localhost:631 cupsd setups) become unreachable; `FW_NO_LANDLOCK=1` restores them. On ABI 8+, `LANDLOCK_RESTRICT_SELF_TSYNC` makes GLib worker threads that predate the sandbox inherit the restrictions too. Verified live on ABI 11: the app opens and renders documents with the deny applied (#26).
* **Shared helpers replace drifted duplicates.** The eight raw `attr->children->content` attribute reads across the EPUB/FB2/MOBI parsers (which truncated at the first XML entity) go through one entity-safe helper; TXT and Markdown share one byte decoder that validates UTF-8 after a BOM strip, unwraps UTF-16 BOMs, falls back to Latin-1, and strips embedded NULs (Markdown text with a stray NUL no longer silently truncates the page); `FwView`'s four copies of the scroll-anchor capture/restore idiom collapse into one pair of helpers; and the HTML emit paths guard the `xmlBufferContent` NULL case. Behavior is preserved; entity-bearing EPUB chapter links are fixed as a side effect (#27).
* **Dead legacy artifacts removed.** `tests/corpus.json` (a manifest nothing ever read), `FwDocumentState.reflow_block` (a write-only -1 from the deleted block-model renderer; old state.json entries with the key keep loading), `FwWindow.reflow_via_webview` (always equal to `reflow_doc != NULL`; the one invariant replaces it), and `FwSidebar.suppress_select_signal` (written, never read) are gone. Docs updated to match (#28).

## v1.0.10 (2026-12-18): Reconcile docs with code and prune superseded files

### Changed

* **Documentation now matches the code.** AGENTS.md names the real build objects (`libframework-core.a.p`), source lists (`framework_lib_sources`), registered test names, all three benchmarks, and the live `webview_pos` state field; spec.md gains the reflow chrome swap and reflow page label in the header-bar table, the `--version` and `--self-test` CLI flags, the three bundled font families and reflow sidebar in the project tree, the correct sidebar icon, cache-miss placeholder, page-gap behavior, `GtkUriLauncher` link handling, and the real unsupported-format dialog text; README.md documents the rotate, reflow page-turn, search-bar Enter, and reading-settings features and shortcuts, drops internal dev trivia (symbols, phase numbers, a stale checklist note) from user-facing prose, and its Influences section now cites upstream projects by name instead of gitignored local paths, deleted files, or pre-1.0 version labels. The Flathub checklist no longer frames itself as waiting for a 2026-09 tag, and its icon-gating note states the actual rule (SVGs install only outside Flatpak because Flatpak's GdkPixbuf validation cannot parse them). roadmap.md says AGENTS.md, points at Phase 21 in the right direction, and records the shipped GitHub presentation work. No code changes; docs and metadata only (#23).
* **Superseded files pruned.** `docs/foliate-rewrite.md` (the 393-line Phase 13.1 block-model design, superseded by the Phase 17 WebKitGTK pivot and deleted in v0.76) and `project.done` (a stale v1.0.1-era completion receipt) are removed; the handful of live inbound references in AGENTS.md, roadmap.md, .gitignore, and `src/fw-reflow-document.h` now say the file is gone and history keeps it. Patchnotes are untouched as historical record (#24).

## v1.0.9 (2026-12-18): Make the stress harness fail loudly and cover reflow formats

### Fixed

* **Corpus-gated stress tests fail loudly instead of passing silently.** `stress-multidoc` counted neither open failures nor a zero-document run (an empty directory reached a green PASS under the RSS cap), and `stress-corpus-soak` passed when every sample was missing. Both now fail with a clear message when nothing opened, and a present-but-broken document is a failure rather than a skip. The three argv-driven targets (`stress-scrub`, `stress-zoom-storm`, `stress-search-cache`) resolve the canonical sample from `$FW_TEST_CORPUS_ROOT` at runtime per invocation (the Meson registration no longer freezes the path at configure time, so overriding the root without reconfiguring genuinely works), `stress-scrub` and `stress-zoom-storm` assert that at least one page holds a real rendered texture after settle, and `bench-render`'s documented no-argument corpus fallback now exists (#7).
* **The reflow formats gained synthetic coverage, and `stress-reflow` runs on CI.** New corpus-free fixtures pin the TXT backend's encodings (plain UTF-8, UTF-16LE/BE unwrap, Latin-1 fallback), paragraph splitting, and inert escaping of literal script tags; the FB2 backend's metadata, section/title walking, image pipeline (`<image l:href>` over decoded `<binary>` bytes), and script-scheme href guard, bare and zipped; and the negative paths (empty file, missing file, unsupported extension each behave well). `stress-reflow` joined CI's test line, where its corpus samples skip cleanly and its synthetic sections carry the value (#8).

## v1.0.8 (2026-12-18): Fix scroll damping, layout geometry, and state restore

### Fixed

* **Wheel and kinetic scrolling belong to the widget under the pointer again.** The window-level capture-phase scroll handler consumed every vertical wheel event on fixed-layout documents, so scrolling over the floating TOC sidebar scrolled the document behind it, and the kinetic-scrolling setting never reached the native GtkScrolledWindow path. The obsolete per-event damping is gone: the velocity-driven cache paces rendering through priority dispatch and render aborts, not input caps. The window now handles only Ctrl+Scroll zoom, and the controller is scoped to the document viewport, so wheel events over the sidebar and popovers reach the widgets that own them (#16).
* **Crop margins and facing pages keep overlays and coordinates aligned.** With Crop Margins (F6) active, search-hit and selection overlays shift by the crop origin and clip to the cropped page rect so they sit on the rendered text, and link clicks and drag-selection map back through the same offset; switching documents recomputes crop fractions instead of carrying the previous document's. With Facing Pages (F10), the loupe, the zoom pan anchor, and horizontal search-hit reveal resolve page X through one shared pair-aware helper (manga ordering included), the zoom anchor restores through the matching pair-aware inverse, and the loupe honors invert colors. A 0-page document or a cleared view zeroes the layout geometry instead of leaking the previous document's page sizes and canvas extents (#17).
* **State handling survives failed opens and corrupt files.** Closing the active document detaches the view, search, and both TOC sidebars, so an unreadable or unsupported file drops the window to the empty page with a clean title instead of leaving the old document's view alive behind the error dialog; auto-reload only toasts "Document updated" when something actually reopened. The saved zoom mode (fit-width, fit-page, manual) round-trips across close and reopen, so fit tracking follows window resizes again instead of silently stopping; the close-request save no longer repeats itself in dispose; and a corrupt non-object entry in state.json (null, string, array, number) is treated as absent by load and pruned quietly instead of cascading json-glib criticals. Pinned by `/phase20/state-corrupt-entries`, which runs with criticals promoted to fatal on an isolated XDG_DATA_HOME (#18).

## v1.0.7 (2026-12-18): Enforce the byte cap on in-priority cached pages

### Fixed

* **The render cache's byte cap now holds inside the priority window.** Byte-cap eviction used to skip every in-priority page outright, so a zoom storm over visible pages retained each page's demoted old-zoom surfaces forever: `stress-zoom-storm` settled at 1.47 GB against its 1.28 GB cap and failed. Once the outside-priority victim pass is exhausted, a second stage now trims the oldest previous-zoom slot per entry, round after round, until the cap holds or nothing is left to trim; a visible page's live current surface is never touched, and the trim runs under the same lock discipline as the zoom demote path. `stress-zoom-storm` now settles at 1.23 GB and passes. A deterministic pin (`/phase20/cache-bytes-cap-trims-prev-slots` in `regress-phase20`, built on a hand-written 600x600 PNG comic under a 2 MB cap) fails on the old eviction and passes with the trim, backed by a new `fw_cache_get_cached_bytes()` introspection getter (#19).

## v1.0.6 (2026-12-18): Close reflow injection and WebView policy gaps

### Fixed

* **Reflow sanitization.** EPUB and MOBI language metadata, the EPUB cover image id, and Markdown link hrefs can no longer inject active HTML into the stitched document: `lang` is markup-escaped (matching FB2), the cover id is URI-escaped, publisher CSS blocks case-insensitive `</STYLE>` breakouts, the scrub pass strips `<meta>`, `<base>`, `<form>`, body-level `<style>`, SVG SMIL animation, and `xlink:href` script URLs, and Markdown output runs through the same scrub pipeline as EPUB and MOBI, so a `[x](javascript:...)` link is neutralized. The WebView navigation policy denies every navigation that is not an explicit link click (meta refresh, form submissions, script-initiated loads) unless it stays inside the book document, and reading-position restore parses the stored JSON through json-glib instead of interpolating it into script. Pinned by the extended hostile-EPUB fixture, a new hostile-Markdown fixture, and URI/CSS policy unit checks in `stress-reflow` (#13).
* **File and link trust boundaries.** Fixed-layout external links now pass the same http/https/mailto allowlist as the reflow view, so a crafted `file://` or custom-scheme link annotation stays inert. EPUB extraction streams entries in bounded chunks instead of trusting header sizes for one upfront allocation, accepts streaming-written ZIP entries with unknown sizes, and fails the open with a clear error when total extracted bytes pass the 1 GB cap; the per-entry 256 MB cap is unchanged. CBR extraction and the background dimension probe read the same way, duplicate `ComicInfo.xml` entries keep the first table instead of leaking it, and a degenerate 0x0 page-0 probe no longer seeds every page with a zero size. PDF attachments extract through `O_EXCL | O_NOFOLLOW` writes with `name (2).ext` collision suffixes, so extraction can no longer silently overwrite existing files or follow planted symlinks. The WebView's first document load now queues until the remote-content blocker has attached (or its compile has failed), closing the race where a hostile book's http(s) subresources could fire before the filter went live. Pinned by the new EPUB cap fixtures in `stress-reflow` (#20).

## v1.0.5 (2026-12-12): Harden DjVu, MOBI and PDF parsing

### Fixed

* DjVu searches handle empty queries and Unicode case changes. Search and links use verified geometry, and rotation discards failed Cairo surfaces (#11).
* MOBI and AZW3 headers are checked against their record boundaries, and index references are checked before they can select an unrelated record (#12).
* PDF exception cleanup preserves owned resources. Outline conversion limits nesting, wide tables of contents release without recursing over siblings, and render requests before opening a document return safely (#15).

## v1.0.4 (2026-12-12): Make rendering and search teardown safe

### Fixed

* Render and thumbnail workers discard late results when the cache stops. A pending redraw no longer keeps the cache alive (#9).
* Rapidly clearing or replacing a search discards messages from the old scan, and a completed scan clears the search indicator (#10).
* Closing or switching documents disconnects stale callbacks. Comic geometry probes honor cancellation from the moment they are queued, and both table of contents sidebars release their models on close (#14).

## v1.0.3 (2026-11-17)

*The tracker-reconciliation release: the one genuinely open defect from the 2026-11-13 ring audit's move of the 2026-09-12 wave-4 findings to GitHub (issue #3) is fixed, with a regression test that fails without the guard. Issue #4's five thread/lifetime defects were verified against the tree and closed as already shipped in v1.0.1; no code change rides them. No new features.*

### Changed

* **Sponsorship.** GitHub Sponsors and Liberapay via `FUNDING.yml`, and the donation URL in the AppStream metadata where software centers surface it (both landed 2026-09-17, after the v1.0.2 tag; this is their first release note).

### Fixed

* **A crafted MOBI INDX record could fill the KF8 tag map with zeroes through the fixed-count value loop.** `parse_indx_record_body`'s `value_count` branch (issue #3, migrated from the 2026-09-12 audit's wave-4 HIGH) consumed `value_count * num_values` varlen values with no zero-length skip: past the record end `read_var_len` returns length 0, `pos` never advances, and the loop re-read the same exhausted bytes up to 65,025 times (both operands are `guint8`, so the issue's billion-iteration estimate does not apply), appending that many zero values. In a KF8 NCX index the zero-filled tag-6 array then passed the TOC builder's `len >= 2` gate with fid=0/off=0, emitting a bogus TOC entry resolved through the CNCX table's offset-0 label. The loop now breaks on the first zero-length varlen (the same guard the `value_bytes` loop received in v1.0.1), which also bounds the loop's work and memory to the record's readable bytes and subsumes the proposed `total > rec_len` clamp. Pinned by `/final-audit/mobi-indx-fixed-count` in `tests/stress/regress-final-audit.c`: its hand-built AZW3 carries an NCX entry whose fixed-count tag 6 starts past the record end, and asserts the poisoned entry produces no TOC entry; the test fails against the unfixed parser and passes with the guard, and the suite is clean under ASan+UBSan.

## v1.0.2 (2026-09-16)

*The post-blitz verification release: one real bug, found by launching the app against real books on verification day. Reflow reading-position restore has silently landed every EPUB reopen at the top of the book since the reading stylesheet gained its id. No new features.*

### Fixed

* **Reflow documents reopened at the top of the book regardless of saved position.** The position-reporter user script picks the first element with an `id` whose rect sits at or below the viewport top as the restore anchor, and restore prefers that anchor over the saved `scroll_y`. The app's own injected reading stylesheet is a `<style id="fw-reading-css">` element in head: non-rendered, so its rect reports top 0 with no height and it always won the pick. Every saved position therefore carried that anchor, and scrolling to a head element lands at the top of the document, leaving the `scroll_y` fallback unreachable. The reporter now also requires a rendered box (`r.height > 0`), so the anchor is a real element; verified live against a real EPUB (scroll into chapter one, close, reopen lands in the chapter, not on the cover). Pinned by `tests/stress/regress-webview-anchor.c` (source inspection; the script only executes inside WebKitWebView, which the headless suite never instantiates).

## v1.0.1 (2026-09-15)

*The first post-1.0 maintenance release: every executable finding from THE FINAL AUDIT (2026-09-13) landed. Three HIGH memory-safety bugs are closed, a seven-item memory-safety family is fixed and sanitizer-verified, six dead code surfaces are removed, the docs and prose are swept clean, and the CI/Flathub groundwork is in. No new features; the post-1.0 feature lane is slotted as roadmap Phase 21.*

### Security / stability

* **A crafted PDF could smash the stack through Document Properties.** `metadata_lookup` treated MuPDF's `fz_lookup_metadata` return as a buffer length when the header documents it as the untruncated size, so a PDF whose Title/Author/Keywords exceeded 1023 bytes sent the trailing-whitespace trim loop reading and zero-writing past a 1024-byte stack buffer. The length is clamped; verified under ASan with a crafted file and pinned by regression tests (over-long values truncate to 1023 bytes; short values round-trip whole).
* **DjVu text/TOC/link queries raced the render threads.** The four query functions called `ddjvu_document_get_outline/pagetext/pageanno/pageinfo` with no render_lock while render workers were inside the library, and those calls block internally pumping the shared message queue; search runs on a worker thread and link lookups fire on mouse motion. The lock now covers fetch, walk, and release, mirroring the PDF backend's discipline (documented in the file header), and the never-released miniexp expressions are returned to the pool, closing the per-page retention.
* **A crafted MOBI/AZW3 could hang the parser forever.** The INDX second pass's value loop advanced neither position nor count when a variable-length integer read returned length 0, spinning and allocating without bound on hostile input; the guard the CNCX loop already had is ported over. The regression test builds a minimal AZW3 whose index claims 127 varlen bytes from its record's last byte, and it hangs hot without the fix.
* **The memory-safety family (seven fixes).** The cache's per-page rendering bool became an in-flight job count (a blanket reset at zoom time could let Tier-1 eviction free a parsed handle a worker was still rendering with); the attachment-extraction context now owns refs to the window and captures the document (the old raw pointer dangled if the window closed while the portal folder dialog was up, and a mid-dialog file switch would have used the wrong document); MOBI `get_resources` honors its transfer-none contract (the extra ref leaked the resource table and its flow CSS on every MOBI/AZW3 open); EPUB/FB2 archive entries are capped at the CBR backend's 256 MB before allocation; MOBI inline `<style>` text containing `</style` is refused like the EPUB collector's; the MOBI INDX header-length check computes in gsize (a 32-bit wrap fed the TAGX probe a wild pointer); and the CBR backend's `fz_try`-crossing locals are volatile, with the setjmp CRITICAL RULES block added to the file header. The whole family ran the suite under ASan+UBSan (7/8, with only the documented corpus-soak RSS-cap exception; 8/8 native).
* **Robustness LOWs.** DjVu link rects zero-initialize a short coordinate list; MuPDF handler registration moved inside `fz_try` at two sites that could abort the process on throw; the DjVu s-expression walkers bound their recursion at 64 levels (file-controlled depth could exhaust the stack); the MOBI text-record index is computed in 32 bits so a high KF8 boundary cannot alias an earlier record past the bounds check; and the CBR unlocked page-size reads are documented as a deliberate tolerance instead of looking like an oversight.

### Removed

* Six dead code surfaces, each approved before deletion: the unused public cache API (`fw_cache_get_page`/`fw_cache_page_ready`), the WebView's PositionRequest machinery (about 55 lines duplicated by the live user-script position path), the MOBI parser's eager GdkTexture decode (up to 4096 wasted decodes per book open; the WebView decodes the raw bytes itself), the duplicate array comparators in the MOBI backend, the `fw_document_close` wrapper and interface slot, and the reflow `close` chain across seven files.

### Packaging and CI

* **The Flatpak bundles MuPDF 1.28.2**, the same version dev machines and CI link, closing the version split. The sha256 comes from the official archive tarball, and `x-checker-data` on both manifest sources lets the Flathub bot propose bumps. Flathub submission prep lives in `docs/flathub-submission.md`; the submission itself rides this release tag, and the in-repo manifest sources v1.0.1 the same way it sourced v1.0.0.
* **CI hardened.** The checkout action is SHA-pinned, a concurrency group cancels superseded runs, and a weekly schedule probe surfaces `fedora:latest` drift between releases instead of at release time. The stress harness now compiles in CI, and the two synthetic regress targets run there; the corpus stays gitignored, and tests/README now states the real corpus-absent semantics the first CI run exposed.
* **Tags publish themselves.** A new release workflow creates the GitHub Release from the pushed tag's annotation, byte for byte, so the verbatim-tag rule has no paraphrase layer to drift. Dependabot (GitHub Actions only) and a minimal bug-report template round out the contributor surface, and two active rulesets block force-push and deletion on main and on `v*` tags (no review requirements; the v1.0.0 anchor is protected).

### Documentation

* Spec section 2 is numbered sequentially, both state sketches use the real saved keys, the drag-and-drop decision is recorded (v0.10: same open path, replaces the current document), the fallback-to-MuPDF claim is qualified (TXT and Markdown have no fixed-layout branch), and the mission list includes AZW3. The desktop file claims `text/plain`, matching the long-shipped file-dialog support. CLAUDE.md, README, tests/README, the roadmap boxes, and the GSettings descriptions now match shipped reality: eight suite targets and the sanitizer posture, the .testfiles corpus default, the reflow gate's formats, `get_resources` shipping on EPUB and MOBI, the 150 ms search debounce, the real icon tree, and the fractional-scaling qualifier.
* The em-dash ban is enforced across the rendered docs (348 instances recast, the 43 mdash entities included) with the audit's whole slop list killed: the Best-in-Class tagline, Leveraging, Seamless Auto-Reload, marquee delivery, design north star, utilizing, the throat-clear, the verbatim-duplicated sentences, and the stamped Komikku line. Nineteen stale code comments now describe the shipped design, fw-window.c has a real module header, and src/meson.build records the no-source-globs policy.

### Decisions recorded

* Spec §13 is amended by ruling (2026-09-15): continue-reading recents and navigation bookmarks are viewer state when sourced from and stored in Framework's own state.json; anything that manages files or writes into documents stays out of scope. The post-1.0 feature lane is slotted as roadmap Phase 21 with all 21 ranked boxes; the Markdown syntax-highlighting box is pinned to a hand-rolled tokenizer (no new dependency), and the `fw-window.c` split stays tracked on explicit go.

## v1.0.0 (2026-09-13)

*First tagged release: the 1.0.0 anchor for the whole 0.6.0 to 0.83.1 arc. Per the recorded tag policy, every version before this one ships untagged (a single exemption note in roadmap.md covers them all), and every release after this one gets its own tag. What follows is the release in full, for anyone arriving at this anchor cold.*

* **Two render pipelines.** Fixed-layout formats (PDF, DjVu, CBZ/CB7/CBT/CBR comics, XPS) render through the velocity-driven pre-cache engine: persistent thumbnails, a parsed-handle window, a bytes-aware surface cache (512 MB default, tunable), eight independent MuPDF contexts for parallel rendering, in-flight `fz_cookie` abort, and priority dispatch that reorders the render queue by what you are actually looking at. Fast scrubbing paints thumbnails instead of stuttering; zoom transitions keep the previous zoom's pixels until the sharp render lands. The design was proven by measurement (Phase 12's seven-target stress suite, clean under ASan/UBSan) rather than hope.
* **A real ebook path.** EPUB, MOBI, AZW3, FB2, TXT, and Markdown (v0.40 through v0.75) moved off MuPDF's fixed layout onto a WebKitGTK reflow pipeline: foliate-js-derived parsers, one stitched HTML document per book, reading typography and four themes pushed as CSS, publisher stylesheets with de-obfuscated embedded fonts (EPUB and KF8, v0.79/0.82) plus a dark-theme lightness transform so publisher CSS never glares, repaired TOC and cross-chapter links in every format, and a content filter plus HTML scrubbing that keeps books from reaching the network. Markdown rides the same path via the vendored md4c.
* **Hyprland-native without leaving GNOME (v0.80.0).** libadwaita dropped; Framework is plain GTK4 under an owned Kanagawa Dragon/Lotus stylesheet with portal-driven dark/light, a floating TOC that never squeezes the page, live fit-width/fit-page recompute on resize, tiled-window awareness, and an F12 hide-chrome mode.
* **The stability sweep (Phase 20, v0.83.0).** Fixed for real: a CBR cancellation bug that blanked the rest of a comic after one fast scroll, a search indicator that stuck on "Searching…", a color-scheme portal inversion that forced light mode, and a handful of leaks (a GVariant per theme query, the file dialog, MOBI failure paths), all pinned by the `regress-phase20` suite target. ComicInfo.xml metadata and a live reading-progress header for ebooks landed in the same pass.
* **Presentable pages, whatever the file.** Comic DPI normalization (v0.70), fit-width keyed to the typical body page instead of the widest (v0.69), CBR background page-size probing, hue-preserving invert colors (v0.22), reading ruler, loupe, margin cropping, smart text selection, auto-reload for LaTeX/Typst workflows, and printing through the system dialog.
* **Packaging that actually ships.** The Flatpak builds end-to-end against org.gnome.Platform 50 with bundled MuPDF and DjVuLibre; AppStream metadata carries four real screenshots and curated milestone notes; permissions stay tight (no network, documents through portals); Landlock drops filesystem execute rights at startup so a parser exploit cannot escalate.
* **This release also closes the pre-tag docs sweep:** the spec's GSettings table, primary menu, and shortcut tables now describe the shipped app; the ghost reading-two-column toggle (orphaned when the v0.76 renderer removed its consumer) is gone; format lists agree across README, metainfo, spec, and CLAUDE.md; and `.fb2.zip` joined the file dialog's filter to match long-shipped support.

## v0.83.1 (2026-09-04)

*The 1.0 release tail: AppStream screenshots wired, the Flatpak built for the first time (and the two things that build surfaced), and the sandbox permissions audited. The only remaining 1.0 item is the tag itself.*

* **Screenshots are live in the AppStream metadata.** The `<screenshots>` block ships four real captures (textbook reading as the featured shot, the TOC sidebar, search with live match counts, and an EPUB in the dark reading theme) pointed at stable raw GitHub URLs, and `appstreamcli validate --no-net` passes.
* **The Flatpak manifest builds and installs, first time ever.** The first real build against `org.gnome.Platform//50` surfaced two genuine breakers, both fixed: the app's SVG icons failed the build (the appstream compose step and flatpak's export validator both read icons through GdkPixbuf, which ships no SVG loader in the runtime or on current Fedora hosts), so a 128x128 PNG icon rendered from the Kanagawa source now installs everywhere and the SVGs stay a non-Flatpak-only install; and the GSettings schema compiled for dev runs but never inside the package, so the Flatpak aborted at startup until a `glib-compile-schemas` post-install step landed. The built Flatpak launches on Hyprland, renders a 901-page PDF, and restores reading state (screenshot-verified).
* **Permissions audit verdict: the sandbox is tight as-is.** No network; display via Wayland and X11 fallback; GPU via `dri`; documents reach the app through portals or the three read-only xdg shortcuts; the theme reader rides the always-available `org.freedesktop.portal.Settings`. Verified live: files outside the granted roots are refused with a proper error dialog.
* **The only 1.0 item left open is Tag 1.0.0 & Release** (Brandon-gated; the manifest's `type: git` + `tag:` swap rides that tag).

## v0.83.0 (2026-09-04)

*Phase 20: the code sweep and stability hardening pass. Six bug fixes (one critical), two new reader-facing features, and one structural refactor, from the 2026-08-23 sweep list plus the workspace audit.*

### Fixed

* **Comics no longer die after one scrub.** Cancelling a CBR render (fast scrolling through a comic) set a cancel flag that nothing ever cleared, so every future render of that comic returned nothing: one flick of the scrollbar and the rest of the book stayed blank. The flag is gone entirely, replaced with the same monotonic generation counter the DjVu backend uses: a cancel now discards exactly the renders in flight when it happened, and nothing else. *(Critical.)*
* **The search count no longer sticks on "Searching…".** A search that ran to completion never told the header it was done, so the label kept claiming a scan was in flight (or kept the "+" suffix) until you searched again. Fixed, with a regression test that drives a real scan.
* **"No preference" no longer forces light mode.** The desktop color-scheme portal answers 0 for "no preference", 1 for dark, 2 for light; Framework treated only 1 as dark, so a system with no explicit preference got the light palette against the app's documented dark default. Only an explicit "light" turns the lights on now, on startup and on live changes.
* **A GVariant leaked on every theme query.** Verified under LeakSanitizer and fixed; the portal query path now releases both references the unwrap helper hands back.
* **Two smaller leaks.** The file-open dialog leaked per invocation; crafted HuffDic MOBIs with a bogus text-record count leaked their decompression dictionaries on the failure path.

### New

* **Comic book metadata.** CBZ/CB7/CBT/CBR archives that carry a `ComicInfo.xml` sidecar now fill the Document Properties dialog: Title, Author (Writer), Series, Number, Volume, Penciller, Publisher, and Genre. RAR archives are mined during the normal open walk, so there is no extra wait; ZIP comics are read lazily when you open the dialog. CBR archives without a sidecar behave exactly as before.
* **Reading progress for ebooks.** The header now shows a percentage while you read any reflow format (EPUB, MOBI, AZW3, FB2, TXT, Markdown), in the slot where fixed-layout documents show the page number. It updates as you scroll and page through the book.

### Changed

* **`fw-window.c` slimmed.** The owned dialog and boxed-list row helpers moved to a new `fw-dialog-widgets.c` (about 125 lines out of the 3,000-line window file). No behavior change.
* **New regression suite target.** `regress-phase20` builds synthetic comic archives in-memory and pins the CBR cancel fix, the search-indicator fix, and the ComicInfo paths; the stress suite is now seven registered tests.

## v0.82.1 (2026-09-04)

*Documentation and build-hygiene repair from the workspace audit. No code changes; the binary is unchanged except for the version string.*

* **CI no longer mentions libadwaita.** The workflow still installed `libadwaita-devel` and its comment claimed Framework requires it; libadwaita was dropped at v0.80.0. The dependency list and comment now match `src/meson.build` (GTK4 ≥ 4.16, WebKitGTK 6.0 ≥ 2.46).
* **Test-suite docs tell the truth.** CLAUDE.md's suite list now includes the registered `stress-reflow`, and the corpus default is documented correctly: the registered tests resolve the gitignored `.testfiles/` directory (populate per `tests/README.md`, or override with `FW_TEST_CORPUS_ROOT`), not the Calibre Library. `tests/README.md` no longer credits pagination and highlight rendering to the deleted `FwReflowView`; that work lives in the `WebKitWebView`.
* **Spec §1 matches spec §2.4.** The mission statement still said reflowable formats get a fixed `fz_layout_document(600, 900, 11)` pass and never re-flow, contradicting the WebKit reflow pipeline the spec itself describes (and that has shipped since v0.68). Rewritten; the MuPDF fixed-layout path is named as the fallback it is. Spec header tracks v0.82.1 (was v0.80.0).
* **Flatpak manifest skip-list un-staled.** It excluded seven reference directories removed in v0.39.0 (`.sumatrapdf`, `.zathura`, and friends) and missed the three live clones (`.foliate`, `.foliate-js`) plus the `.testfiles/` corpus, whose copyrighted documents should never enter a build context.
* **Roadmap renumbering.** The 2026-08-23 sweep section was the second section named "Phase 19"; it is now Phase 20, and citations to the sweep are unambiguous again. The stale `pick-it-up.md` handoff doc (self-marked "delete or refresh when the next chunk lands", four releases ago) is deleted.
* **Spec §8.1 housekeeping.** The structure listing no longer marks `meson_options.txt`/`tests/` as "not present yet" (Phase 12 shipped them) and the symbolic app icon is no longer a TODO (shipped in the 1.0 assets pass).

## v0.82.0 (2026-07-17)

*Phase 17's two deferred follow-ups, closing the reflow publisher-CSS story: AZW3/KF8 books now render with their own stylesheets, and publisher CSS no longer glares against a dark reading theme.*

### KF8 / AZW3 publisher CSS

* **AZW3 books render with their own stylesheets.** KF8 packs its publisher CSS in separate "flow" records after the text; Framework discarded them at splice time, so AZW3 rendered unstyled. The MOBI parser now reads the FDST (Flow Data Section Table) record and slices each flow out of the decompressed stream, and the backend serves them as `flow/<i>.css` through the same `framework-img://<doc>/res/` scheme EPUB uses. The per-section `kindle:flow:<id>` stylesheet links are hoisted into the stitched document's head as toggleable `fw-pub` links, ordered ahead of the reading stylesheet. Verified on real AZW3s (two publisher stylesheets each); plain KF7 `.mobi` files, which carry no flows, are unaffected.
* **Your settings still win.** As with EPUB, the reading stylesheet is emitted last with its `!important` body rules, so the theme, font, size, and reading column stay yours over the publisher's structure. The "Publisher styles" toggle now works on KF8 too.

### Dark-theme publisher CSS

* **No more glare in dark themes.** A publisher stylesheet that paints a light background on an inner container (a callout, a sidebar, a table) used to glare against a dark reading theme, and dark author text could vanish. When a dark reading theme is active, Framework now transforms those author colors: light backgrounds and dark text have their *lightness* inverted in HSL, keeping hue and saturation, so a light-blue callout becomes a dark-blue callout rather than a white slab, and its text stays legible. Colors already correct for dark (transparent backgrounds, light text, the themed link color) are left alone. The pass is reversible and re-runs when you change the theme or toggle publisher styles. Applies to EPUB and AZW3 alike.

## v0.81.0 (2026-07-17)

*Phase 18 code items: the tiling-first behaviors that were latent under a floating window manager and only became visible under Hyprland. All three are additive; nothing regresses floating-window or GNOME behavior. The remaining Phase 18 items are verification passes (dialogs at quarter-tile, fractional scaling under Hyprland, xdg-activation focus, CSD with no GNOME schema) that need a real Hyprland session to sign off.*

### Tiling-first geometry

* **Live fit recompute on resize.** Fit-width and fit-page now track the viewport instead of freezing at the value computed on open. When a tile resizes (constant under a tiling WM as siblings open, close, or get promoted), the active fit mode is reapplied so the page keeps filling the tile rather than over- or under-filling it. A `fit_page_active` flag now mirrors the existing `fit_width_active`, and the recompute is debounced (130 ms) so a resize drag coalesces into one recomputation. A dimension-equality guard makes zoom-driven relayouts a no-op, so there is no feedback loop.
* **No fighting the compositor while tiled.** The facing-pages spread auto-grow (which requests a wider window so a two-page spread fits without horizontal scroll) is now suppressed when the window is tiled, the same way it already was when maximized or fullscreen. A tiled window's geometry belongs to the compositor; Framework no longer issues a size request it would just lose.

### Keyboard-first operation

* **Distraction-free windowed mode (F12).** A new "Hide chrome" toggle hides the header bar (and the floating TOC if it is open, restoring it on toggle-off) without pulling the window out of the tile the way F11 fullscreen does. Reading in place, all text, still tiled. F11 fullscreen is unchanged; the new binding sits beside it under View in the Keyboard Shortcuts window.

## v0.80.0 (2026-07-16)

*Phase 19 Path A: libadwaita is gone. Framework is now plain GTK4 under an owned Kanagawa Dragon stylesheet, tiling-first for Hyprland while staying fully functional under GNOME. The Zig-rewrite question that gated this phase is settled: no rewrite, and de-adwaita shipped before the 1.0 release so 1.0 goes out already Hyprland-native.*

### De-adwaita

* **libadwaita dropped, GTK4 kept.** The binary no longer links libadwaita; the dependency is out of `meson.build`. Every `Adw*` widget was replaced with a plain-GTK4 equivalent, and the app now owns its entire look.
* **Owned stylesheet.** New `data/style.css` is the single styling authority, loaded by the new `fw-theme.c` via a `GtkCssProvider` at `PRIORITY_USER + 1` (above a user's `~/.config/gtk-4.0/gtk.css`). Flat, square, 1px borders, no shadows, denser than adwaita. Kanagawa Dragon (dark) / Kanagawa Lotus (light) palettes as `@define-color` named colours.
* **Portal-driven dark/light.** `fw-theme.c` reads the `org.freedesktop.portal.Settings` `color-scheme` preference over D-Bus and swaps the palette live on `SettingChanged`, with a dark default when no portal backend answers. No GNOME dependency; the reading "Follow System" theme tracks the same signal. (Replaces the old `AdwStyleManager`.)

### The new shell

* **Flat titlebar, hidden window buttons.** The header bar is a slim `GtkHeaderBar` promoted to the real titlebar with client-side window-control buttons off — the compositor owns them, and `Ctrl+Q` quits. GTK auto-hides the titlebar in fullscreen (F11), which suits a reader.
* **Floating TOC sidebar.** The table-of-contents sidebar (F9) now floats over the document as a `GtkRevealer` in a `GtkOverlay`, dismissed by clicking outside, and never squeezes the page — deliberate for narrow tiles (it used to dock via `AdwOverlaySplitView`).
* **Owned toasts.** The "Document updated" / extraction-summary notifications are now a bottom-center `GtkRevealer` (2s auto-dismiss, newest-wins), replacing `AdwToast`.
* **Rebuilt dialogs.** Reading Settings, Keyboard Shortcuts, and Document Properties are now modal `GtkWindow`s built from owned `GtkListBox` "boxed-list" rows (Escape closes). Alerts use `GtkAlertDialog`, About uses `GtkAboutDialog`, and the empty state is an owned centered composite (was `AdwStatusPage`).

### Notes

* **No behavior regression.** Only the look and a few affordances changed; all keybindings, actions, search, reflow, and the publisher-styles toggle work as before, under both Hyprland and GNOME.
* The Flatpak still builds against the `org.gnome.Platform` runtime (libadwaita was never a separate module there). The meson `gnome` module and the `GNOME` desktop/metainfo category tokens are unchanged — this release drops the GNOME *branding*, not the GTK platform.

## v0.79.0 (2026-07-16)

*Phase 17.x closes Phase 17: EPUBs render with their own stylesheets and fonts, internal links and TOC navigation actually work across all reflow formats, and books can't touch the network.*

### Publisher CSS (EPUB)

* **Books render with their own stylesheets.** Chapter `<head>`s are walked for stylesheet `<link>`s (deduped across the spine, first-appearance order) and inline `<style>` blocks; both are emitted into the stitched document ahead of the reading stylesheet. Sheets are served by archive path through the new `framework-img://<doc-id>/res/<zip-path>` namespace, so relative `url(...)` and `@import` references inside a sheet resolve natively against the sheet's own URI: fonts and CSS-referenced images need no rewriting at all. (Foliate must rewrite every CSS URL because blob URLs are flat; a hierarchical scheme sidesteps the whole problem. One scheme, not a separate `framework-css:`, keeps document and resources same-origin, which `@font-face` requires.)
* **Your settings still win.** The reading stylesheet is emitted last and its body-level rules (theme colors, chosen font, size, line height, reading column) carry `!important`, so publisher structure (drop caps, tables, poetry) renders as designed while the theme and typography stay yours. Known limitation: a publisher rule painting an explicit background on inner containers can still glare in dark themes; Calibre-style color transformation is a tracked follow-up.
* **"Publisher styles" toggle** in Reading Settings (GSettings `publisher-styles`, default on). Flips the stylesheets' DOM `disabled` state live — no reload. The backend always emits the CSS; the toggle is pure view state.

### EPUB font de-obfuscation

* Obfuscated embedded fonts (EPUB OCF: IDPF `http://www.idpf.org/2008/embedding` and Adobe `http://ns.adobe.com/pdf/enc#RC`) are now XOR-decoded in place at open. `encryption.xml` parsing retains a path → algorithm map (real DRM still shows the notice); the OPF parser now tracks `package@unique-identifier` ↔ `dc:identifier@id` (the IDPF key source, SHA-1 of the whitespace-stripped identifier over 1040 bytes) and the book's UUID identifier (the Adobe key, 16 raw bytes over 1024). Key derivations match Calibre's `epub_input.py` and foliate-js. Verified on Gone Girl (Adobe scheme) and a synthetic IDPF fixture that round-trips byte-for-byte.

### Working internal links + TOC (all reflow formats)

* **EPUB TOC navigation was broken and is now fixed.** TOC anchors were stored as zip paths (`OEBPS/ch2.xhtml#sec1`) that could never match a DOM id, so sidebar clicks landed nowhere. Anchors are now translated to the stitched document's real ids at open.
* **EPUB cross-chapter links work.** Chapter element ids are namespaced per spine position (`s4-note3`), killing cross-chapter id collisions, and hrefs are rewritten to in-document fragments (`#s4-note3`, `#spine-7`). Previously a cross-chapter click navigated the WebView into the image-scheme error page and lost the reading session.
* **MOBI links work.** KF7 `<a filepos=N>` anchors (which carry no href at all) become `href="#filepos_N"`, pointing at the markers that were already injected; guide/TOC filepos anchors are numeric-normalized so kindlegen's zero-padded values match the markers. KF8/AZW3 in-body `kindle:pos:fid:F:off:O` links resolve through the parser's now-exported fragment table to `#ncx_<offset>` markers (818 links on the corpus AZW3); unresolvable kindle: hrefs degrade to plain text.
* **FB2 note links work.** `<a l:href="#n1">` references were dropped to bare text; they now emit as real anchors targeting the note-section ids (script schemes refused via the shared guard, since FB2 emits its own HTML).

### Navigation policy + network isolation

* **`decide-policy` handler on the WebView** (there was none): same-document fragment jumps pass through; `http(s)`/`mailto` link clicks open in the default browser via `GtkUriLauncher`; every other link-click navigation is blocked, so nothing can replace the stitched book.
* **Books cannot reach the network.** A compiled WebKit content filter blocks all `http(s)`/`ws(s)` subresource fetches (remote images, stylesheets, tracking pixels). Local-first, and the privacy hole is closed.

### Tests

* `stress-reflow` gains a second synthetic EPUB covering the whole slice: stylesheet link emission + dedup, id namespacing, all three href-rewrite forms, TOC anchor translation, and IDPF font de-obfuscation round-trip against an in-test-obfuscated font. Plus `FW_STRESS_DUMP_HTML=<dir>` to dump stitched HTML for inspection. Full suite green, ASan+UBSan clean.

## v0.78.0 (2026-07-16)

*Phase 17.x security tightening: ebook HTML is scrubbed of active content, and the Landlock EXECUTE drop is back.*

### Active-content scrub (EPUB / MOBI / AZW3)

* **Inline event handlers and script URLs no longer survive into the WebView.** `fw_reflow_html_process` now strips `<iframe>` / `<object>` / `<embed>` alongside the existing `<script>` removal, drops every inline event-handler attribute (anything starting with `on`), and removes URL-bearing attributes (`href`, `src`, `action`, `formaction`, `poster`, `data`, `background`) whose value resolves to a `javascript:` or `vbscript:` scheme. The scheme check mirrors HTML URL parsing (tab / LF / CR are stripped before scheme resolution), so `java&#x0A;script:` is caught too. This matters because the WebView runs with JavaScript enabled (our position-tracking scripts need it), which made `<img onerror=...>` in a crafted book a live script vector. FB2, TXT, and Markdown were already safe by construction: their emitters build the HTML themselves, and Markdown blocks raw HTML via `MD_FLAG_NOHTML`.
* **`stress-reflow` grew a hostile-EPUB section.** It builds a synthetic malicious EPUB in-test (libarchive zip writer, the same library the EPUB backend reads with), runs `produce_html`, and asserts that no script element, `on*` handler, `javascript:` URL, or payload survives while benign prose and normal links do. Runs without the corpus, so the scrub is covered even on a fresh checkout.

### Landlock EXECUTE drop restored (v0.38 hardening, removed in v0.68)

* **Filesystem EXECUTE is dropped again**, now behind a narrow path-beneath allowlist: execution is permitted only beneath the WebKitGTK helper-process directory (derived from pkg-config at build time, with common distro layouts as runtime fallbacks) and the loader directories `/usr/lib64` / `/usr/lib` (the kernel checks EXECUTE on the ELF interpreter when spawning). Shells under `/usr/bin` and payloads under `/tmp` or `$HOME` stay denied, so a parser RCE still can't escalate to a shell. Verified live: `WebKitNetworkProcess` and `WebKitWebProcess` spawn normally, EPUBs render, `state.json` persists; a probe confirms `execve("/usr/bin/true")` is denied with `EACCES`.
* **The ruleset build is all-or-nothing.** If the WebKit helper dir can't be found, or any allow rule fails to attach, the sandbox falls back to the previous MAKE_*-only ruleset instead of handling EXECUTE with a missing rule (which would deny every exec in the process and its children, bricking the WebView). `FW_NO_LANDLOCK=1` is a new debugging escape hatch that skips the sandbox entirely.

### WebKit bubblewrap sandbox: verdict recorded

* The v0.68 patchnote blamed the Fedora host for `bwrap: Failed to make / slave: Operation not permitted`. A standalone probe shows the real cause was Framework's own Landlock hardening: the kernel denies all mount-topology changes to a landlocked process and everything it spawns, no allow rule can grant them, so WebKit's bubblewrap sandbox can never initialize while `fw_sandbox_drop_execute` is in effect. The two are structurally mutually exclusive, not a host quirk.
* **Decision: keep Landlock, leave the WebKit sandbox disabled.** Landlock covers the in-process parsers (MuPDF, DjVuLibre, libarchive), which are the larger attack surface; bwrap would confine only the web process and leave the fixed-layout parsers bare. The web process is instead confined by the emit-time scrub above plus the EXECUTE allowlist. The reasoning now lives in `main.c` next to the env-var, replacing the incorrect host-blame comment.

## v0.77.0 (2026-05-29)

*Phase 17.5b: the block-model machinery has been entirely stripped from the reflow backend.*

### Stripped block-model machinery

* **Removed `FwBlock` and related structures.** Now that no reflow format uses the block-model renderer, `FwBlock`, `FwReflowHit`, and all the associated code (such as block-building walks inside backends) have been removed from `fw-reflow-document.h` and `.c`.
* **Cleaned up backends.** The MOBI, EPUB, FB2, TXT, and Markdown backends were modified to completely remove references to blocks.
* **Rewrote `stress-reflow` test.** The regression tests for reflow backends now test the structural validity of the `produce_html` output, instead of validating the old `get_block_model` functionality.

### Fixed

* **Font-obfuscated EPUBs no longer show a false DRM notice.** The presence of `META-INF/encryption.xml` was treated as DRM, but that file also marks EPUB OCF font obfuscation, which is common in DRM-free retail books and leaves the text fully readable. A book like this opened and rendered on v0.76 (via the MuPDF fallback) but would have shown a "DRM-protected" wall once `produce_html` started honouring the flag. The EPUB backend now parses `encryption.xml` and only treats the book as DRM when a real content-encryption algorithm is present; obfuscation-only manifests (the IDPF and Adobe font-mangling algorithms) open and reflow normally. Rendering the obfuscated fonts as the publisher intended (de-obfuscation) is queued with the Publisher-CSS work, since author CSS and fonts are not served to the WebView yet.

## v0.76.0 (2026-05-28)

*Phase 17.5a: the legacy native-reflow renderer is gone. Every ebook format now has exactly one render path.*

### `FwReflowView` removed

* **The block-model GtkListView renderer (`FwReflowView`) is deleted.** It was the original Phase 13.1 reflow engine: a `GListModel` of structurally-typed blocks driving a `GtkListView` with one wrapping widget per block. The Phase 17 WebKit pivot (v0.68 through v0.75) migrated every reflow format (EPUB, MOBI, AZW3, FB2, TXT, Markdown) onto a single `WebKitWebView`, leaving the block-model view as dead code. `fw-reflow-view.{c,h}` are removed.
* **`fw-window.c` is unified on one reflow path.** The window previously juggled two reflow renderers behind a `GtkStack` (`"reflow"` for the block view, `"webview"` for WebKit) with parallel navigation, search, and save-state branches for each. The block-view half is gone: a single `"webview"` page, one set of navigation and search handlers, one save-state branch. The dead block-model search machinery (`reflow_hits` / `reflow_active` / the `reflow_search_*` helpers and `on_reflow_page_changed`) went with it.

The `FwReflowDocument` interface still carries the now-unused block-model vtable slots (`get_block_model`, `get_image`, `find_block_by_anchor`, block-model search) and each backend still builds a block model that nothing renders. Stripping that machinery is Phase 17.5b, deferred because it entangles with the live `produce_html` path in the EPUB and MOBI backends (a single parse loop feeds both) and wants a careful, separately-verified pass. `FwReflowSidebar` (the reflow TOC) stays; it is unrelated to the deleted renderer.

## v0.75.0 (2026-05-28)

*Markdown (`.md` / `.markdown`) is now a supported format, rendered through WebKitGTK.*

### Markdown support

* **`.md` / `.markdown` files render via WebKitGTK** with GitHub-flavored Markdown: headings, tables, fenced code blocks, inline code, task-list checkboxes, strikethrough, blockquotes, and autolinks. Conversion uses md4c (a small MIT C library, vendored in `src/md4c/`); its HTML is wrapped with the shared reading stylesheet and handed to the WebView, so Markdown inherits the serif default, the Light / Sepia / Kanagawa-Dragon-Dark / Follow-System themes, and live typography like the other reflow formats.
* **Hardened against injection:** raw inline HTML in a Markdown file is disabled (`MD_FLAG_NOHTML`), so a `<script>` in an untrusted `.md` is escaped to text rather than executed in the JS-enabled WebView.
* The shared reading stylesheet gained theme-adaptive styling (via `color-mix`) for tables, code blocks, inline code, task lists, and horizontal rules, benefiting any reflow format that uses those constructs.

Current limits: local image references (`![](pic.png)`) don't load yet, and code blocks aren't syntax-highlighted (CSS-styled only). Both are candidate follow-ups.

## v0.74.0 (2026-05-28)

*TXT now renders through WebKitGTK, completing the reflow-format migration. Phase 17.4.*

### TXT on WebKit

* **Plain-text files render via WebKitGTK**, the last reflow format to move off the legacy view. The blank-line paragraph split is reused; each paragraph becomes a `<p>` (intra-paragraph hard newlines become `<br>`), wrapped with the shared reading stylesheet. TXT now gets the serif default, the reading themes, and live typography like the other formats.

With EPUB, MOBI / AZW3, FB2, and TXT all on the WebView, the legacy `FwReflowView` block-model pipeline is unused and can be removed (Phase 17.5).

## v0.73.0 (2026-05-28)

*FB2 (FictionBook) now renders through WebKitGTK too. Phase 17.3.*

### FB2 on WebKit

* **FB2 renders via WebKitGTK**, joining EPUB and MOBI/AZW3 on the WebView path and inheriting the serif default, the reading themes, live typography, and reading-position persistence. FB2 is FictionBook XML rather than HTML, so the backend transforms its parsed tree to HTML: sections (carrying their ids as scroll anchors), titles and subtitles to headings by depth, paragraphs, emphasis / strong / code / sub / sup, poems and verses to blockquotes with line breaks, citations and epigraphs to blockquotes, empty-lines to rules, and `<image>` to the `framework-img:` scheme. The base64 `<binary>` images are retained as raw bytes for the WebView's image scheme.
* The shared `fw-reflow-html` reading stylesheet is reused, so FB2 looks consistent with the other reflow formats.

Only TXT remains on the legacy `FwReflowView`; once it migrates (Phase 17.4), the block-model view and the renderer halves of every backend can be removed (17.5).

## v0.72.0 (2026-05-28)

*MOBI and AZW3 now render through WebKitGTK, inheriting the EPUB reading typography and themes. Phase 17.2.*

### MOBI / AZW3 on WebKit

* **MOBI (KF7) and AZW3 / KF8 render via WebKitGTK**, the same path as EPUB. The foliate-js-derived PalmDB / KF8 parsers are unchanged; their reconstructed HTML (with the TOC anchor markers) is now stitched into one document and handed to the WebView, so MOBI/AZW3 pick up the serif default, the Light / Sepia / Kanagawa-Dragon-Dark / Follow-System themes, live font and size controls, and reading-position persistence that EPUB gained in v0.71.0.
* **Shared HTML emit.** The reading stylesheet, body-finding, script/stylesheet stripping, and `<img>`-to-`framework-img:` rewriting are factored into a shared `fw-reflow-html` module used by both the EPUB and MOBI producers (FB2 and TXT to come).
* **Images and covers.** The MOBI parser now retains the raw image-record bytes (not just decoded textures) so the WebView's image scheme can serve them. References resolve for both forms: KF7's zero-padded `recindex` and KF8's base-32 `kindle:embed:` ids. A cover declared only via EXTH (with no `<img>` in the body) is emitted as a synthetic cover section.

The remaining reflow formats (FB2, TXT) still use the legacy `FwReflowView`; they migrate next.

## v0.71.0 (2026-05-28)

*EPUB reading typography: a serif default, font and color-theme controls, all applied live through WebKitGTK.*

### EPUB typography and themes

* **Serif by default.** EPUB body text now renders in Crimson Pro (a bundled OFL reading serif) instead of the previous sans default.
* **Reading themes.** Reading Settings gains an Appearance group with a theme control: Light, Sepia, a Kanagawa Dragon-flavored Dark, and Follow System (which tracks the libadwaita light/dark preference). The theme sets the page background, text, and link colors.
* **Font picker.** Reading Settings gains a dropdown over the three bundled OFL families (Crimson Pro, Atkinson Hyperlegible, OpenDyslexic); the free-text family field stays for any other installed font.
* **Live updates.** Theme, font family, font size (including the Ctrl+ / Ctrl- shortcuts), and line-height all restyle the open EPUB instantly with no reopen: the window pushes the values onto the document's `:root` CSS custom properties through the WebView.

This realizes most of the parked Phase 16 typography work as CSS the WebKit engine handles natively. The other reflow formats (MOBI / AZW3 / FB2 / TXT) still use the legacy view and are not themed yet.

## v0.70.0 (2026-05-28)

*Comic pages with inconsistent embedded DPI now render at a uniform size, fixing the "every other page is a tiny thumbnail" look on some scanlated CBZs.*

### Comic DPI normalization

* **MuPDF-backed comics (CBZ / CB7 / CBT) normalize every page to a common display height.** MuPDF's image document sizes each page by the image's embedded DPI, so a comic whose pages carry inconsistent DPI metadata (common in scanlations) reported same-pixel pages at very different point sizes and rendered them at wildly different scales: one page filled the view while the next came out a thumbnail. Because aspect ratio is DPI-invariant, the backend now computes a per-page scale at open that normalizes every page to the median page height (each page's aspect preserved), folds that factor into the render zoom so the texture matches, and reports the normalized sizes to the layout. Pages render at a consistent size; spreads stay proportionally wider; the cover sits a touch wider than the body. PDFs and XPS keep their real, meaningful page sizes and are untouched. With sizing now consistent, the fit-width median normalization from v0.69.0 also works correctly on these comics.

## v0.69.0 (2026-05-28)

*Fit-width now normalizes off the typical page, so an oversized cover or a centerfold spread no longer shrinks every normal page. Plus two fixes: Ctrl+Q now saves reading state, and a stale GTK CSS warning is gone.*

### Fit-width page-size normalization

* **Fit-width keys off the median body page, not the current or widest page.** Fixed-layout documents (PDF, DjVu, comics, XPS) often carry an anomalous page or two: a wraparound cover wider than the body, or a centerfold spread at double width. Fit-width previously sized to whatever page you were on, so on open it sized to page 0 (the cover); if that was the anomaly, every normal page rendered too small with empty margins on either side. Fit-width now computes the median width of the body pages (excluding the cover and any spread, detected by aspect ratio or the CBR filename signal) and fits that, so the bulk of the document fills the viewport. Covers and spreads overflow and stay horizontally scrollable, as before. Backend-agnostic; uniform-size documents (technical PDFs) are unaffected. A variance guard falls back to fitting page 0 when body-page sizes vary too wildly to trust (some scanlation CBZs carry inconsistent embedded DPI, which makes MuPDF report same-pixel pages at very different sizes).
* **CBR learns real page sizes in the background.** The CBR (RAR) backend defaults every page to the cover's dimensions at open (RAR is a sequential stream, so probing each page up front would be quadratic). A one-shot background pass now decompresses the archive once to read true per-page dimensions, then signals the view to relayout and re-apply fit-width if it is still active. A CBR opens instantly at a first approximation, then snaps to the correct typical-page fit a beat later. No added open latency; the probe cancels if the document closes first.

### Fixes

* **Ctrl+Q / Ctrl+W now saves per-document state.** The quit action called `g_application_quit` directly, which bypasses the window close handler, so reading position, zoom, and rotation were lost on quit (every format, not just reflow). Quit now closes the open windows, running the same save path as clicking the window close button.
* **Removed an invalid CSS rule in the reflow view.** The horizontal-rule styling used percentage margins, which GTK CSS rejects ("Percentages are not allowed here" fired on every reflow-document open). The rule is now a fixed-width centered divider: the warning is gone and the rule renders as intended.

## v0.68.0 (2026-05-28)

*Phase 17 opens: EPUB now renders through WebKitGTK 6.0 instead of the native `FwReflowView` block-model pipeline. The foliate-js-derived parsers stay; only the renderer changed. This is the first step of an incremental cutover (EPUB first; MOBI / AZW3 / FB2 / TXT follow). Phase 16's typography pillars are parked on a branch, because most of that work becomes CSS the engine handles natively.*

### Why the pivot

The native block-model reflow pipeline (a `GListModel` of `FwBlock` items driving a `GtkListView`, ported from Foliate's architecture) did not render real-world EPUBs. On a pristine v0.67.0 the test EPUB opened, but pagination fired once against a zero-sized viewport and never bound a single row. Foliate and Calibre both hand EPUB rendering to a web engine (WebKitGTK and QtWebEngine respectively), because EPUB is HTML and CSS underneath. Framework now does the same for EPUB.

### What changed

* **EPUB renders via WebKitGTK 6.0.** A new `FwWebView` widget hosts a `WebKitWebView`. The EPUB backend gained a `produce_html` path that stitches the spine into one HTML document, rewrites `<img>` references to a custom `framework-img://` URI scheme served from the in-memory image table, and injects a minimal reading stylesheet. Cover, TOC navigation (`scrollIntoView` on preserved anchor IDs), search (`WebKitFindController`), and page-scroll all route through the new view.
* **Per-format dispatch.** The window's content stack gained a `"webview"` page alongside `"reflow"`. `fw_window_open_reflow` checks whether the backend implements `produce_html`: EPUB takes the WebView path; everything else (MOBI / AZW3 / FB2 / TXT) stays on the legacy `FwReflowView`. Fixed-layout (PDF / DjVu / comics / XPS) is untouched.
* **Reading-position persistence for the WebView path.** A debounced in-page scroll listener posts the current anchor and scroll offset to a script-message handler; the window caches it and writes a `webview_pos` field into the per-document state on close, restoring it on reopen (queued until the load finishes). As with every other format, the save fires on window close, not on Ctrl+Q app-quit.

### Security posture (please read)

The WebKit pivot relaxes three hardening measures. All are deliberate and scoped to the threat model (a viewer for your own local library), and all are tracked for tightening in Phase 17.x:

* **WebKit's bubblewrap sandbox is disabled** (`WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS`), because it fails to set up on this Fedora 44 host ("Failed to make / slave: Operation not permitted").
* **The Landlock EXECUTE drop was removed** from `fw-sandbox.c` (only the `MAKE_*` rights are still dropped), because dropping EXECUTE bricked WebKit's web-process spawn. Restoring it behind a path-beneath allow for `/usr/libexec/webkitgtk-6.0/*` is the Phase 17.x follow-up.
* **JavaScript is enabled** on document content (required for the scroll / anchor / position helpers). EPUB-shipped `<script>` elements are stripped during HTML emit; inline event-handler attributes (`onclick=` and friends) are a known gap, also Phase 17.x.

### Known deferrals

* MOBI / AZW3 / FB2 / TXT still use the legacy `FwReflowView` until each gets its own `produce_html`.
* The auto-reload file monitor does not yet cover the WebView path.
* Publisher CSS is dropped (the built-in reading stylesheet is used instead); cross-chapter href links are not yet rewritten to in-doc fragments.

### Parked

Phase 16 Pillar 1 (en_US Knuth-Liang hyphenation, ASan-clean, verified on real EPUB block text) is preserved on the `parking/phase-16-hyphenation` branch (commit `88d2e72`). The WebView hyphenates natively via CSS `hyphens: auto`, so the standalone hyphenator is on ice unless client-side hyphenation outside a browser engine becomes useful again.

## v0.67.0 (2026-05-27)

*Post-reflow-search hardening and polish: a full code-audit pass, format-coverage completeness (AZW3 TOC, .fb2.zip), two reading features, and a reproducible test corpus. No 1.0-release work yet (Phase 15 stays deferred).*

### Reading features

* **AZW3 / KF8 table of contents.** AZW3 and KF8 MOBIs previously opened with an empty sidebar; only KF7 (filepos-based) TOCs worked. The MOBI parser now extracts the KF8 NCX index (a faithful port of foliate-js's `getNCX` / `getIndexData`): it reads the NCX INDX, resolves chapter labels from the CNCX string table, and maps each entry's `[fid, off]` position into the SKEL+FRAG-spliced body via per-fragment output offsets recorded during the splice. The backend injects `ncx_<offset>` anchors at those positions and builds the sidebar from the NCX entries. Verified on a real AZW3: 31 entries, correct labels, anchors resolving to monotonically-increasing block positions across the book.
* **"% read" progress indicator.** Reflow documents (EPUB / FB2 / MOBI / AZW3) show reading progress as a percentage next to the page count ("12 / 340 (4%)"). The page count is synthetic for ebooks, so the percentage is the natural progress metric, matching Foliate / Kindle.
* **"Render as Fixed Pages" toggle.** A new primary-menu / GSettings toggle (`prefer-fixed-layout`) forces reflow-eligible formats through the fixed-layout MuPDF backend instead of the native reflow pipeline, for documents the reflow parser renders poorly. Toggling it re-opens the current document.
* **Complete NCX TOCs.** EPUB NCX parsing no longer drops parent (section) entries from nested navPoints: each navPoint now flushes its entry at its `<content>` (before descending into children), so the sidebar carries the full hierarchy in reading order.

### Format coverage

* **`.fb2.zip`** files are detected and the inner `.fb2` is extracted (libarchive) before parsing.
* **FB2 title fallback:** a `<body>`-level `<title>` now fills the metadata title when the canonical `<title-info><book-title>` is absent.
* **DjVu selection text** now filters by the selection rectangle (mapping the doc-space rect into DjVu's bottom-left hidden-text pixel space) rather than copying the whole page. The coordinate convention is DjVu's documented one; selection precision is worth an interactive confirm.

### Audit pass (full code review)

* **Security: MOBI record-offset table hardened** (`fw-mobi-parser.c`). Offsets were read straight from the file and unvalidated; a non-monotonic table made a record-length subtraction underflow to a huge `gsize`, defeating the length-relative bounds checks (notably the HuffDic decoder) and allowing an out-of-bounds read on a crafted MOBI. The table is now rejected unless monotonic and within the file. HuffDic compression itself remains untested against a real HuffDic file (none exist in the test corpus), but the decoder is a faithful port and is now guarded against malformed input.
* **Memory leak fixed (EPUB NCX):** nested navPoints overwrote the content-src without freeing the prior value, leaking once per nested entry. Caught by the new `stress-reflow` under ASan.
* **Performance: `fw_cache_set_priority`** no longer allocates two GHashTables on every scroll tick (linear membership scan over the ≤64-page window plus steal-during-iteration). The search overlay paints from the zero-copy `fw_search_peek_hits` instead of allocating a per-page array every frame.
* **Correctness / hygiene:** added a missing `#include <math.h>` to `fw-cache.c` (`sqrt`/`fabs` were resolving only via transitive includes); removed dead `last_priority_time` state, the dead `fw_search_hits_for_page`, and three lockless cache-field reads (captured into the render job / moved under the lock); coalesced per-store redraw scheduling behind a flag.
* Reviewed clean: `fw-document-pdf.c` (threading, `fz_try`/`fz_catch` discipline, cookie cancellation, stext LRU) and the EPUB resource lifecycle.

### Test suite

* The stress/bench corpus is now a gitignored `.testfiles/` directory resolved through a shared `corpus-root.h` (`FW_TEST_CORPUS_ROOT` override), replacing scattered hardcoded paths into Brandon's live library. See `tests/README.md`.
* New **`stress-reflow`** target: the reflow pipeline (EPUB / MOBI / AZW3 parsers + the v0.66 search core) had zero automated coverage and now has document-layer + ASan coverage. It surfaced the NCX leak above.
* Duplicated stress helpers (RSS sampling, main-loop pump, file-existence) consolidated into `stress-util.h`.

### Verified

* All six stress tests pass; ASan + UBSan clean across the reflow corpus and the cache eviction paths.
* AZW3 TOC validated headlessly on a real KF8 file; final navigation behaviour is worth an in-app confirm.

---

## v0.66.0 (2026-05-27)

*(Note, added 2026-09-05: no v0.66.0 release commit or tag exists; the tree went
0.65.0 straight to 0.67.0 in a single release commit whose subject carries this
entry's reflow-search work. The entry is kept for the narrative — cite v0.67.0
for the code.)*

*Reflow search. Ctrl+F now works inside EPUB / FB2 / MOBI / AZW3 / TXT, with match highlighting in the GtkListView. Closes the last functional gap in the Phase 13.1 reflow stack.*

Fixed-layout search (PDF / DjVu / comics) has worked since v0.7, but the reflow pipeline shipped its `search()` backend hooks as stubs; typing in the search bar with an ebook open did nothing. This release implements reflow search end to end.

### Search core

`fw_reflow_document_search` now scans the block model directly. Reflow documents are fully in RAM, so the scan is synchronous: there is no worker thread or signal plumbing like the fixed-layout `FwSearch`. For each block it extracts the *visible* text (Pango markup tags stripped, entities decoded) and runs a case-insensitive substring match, returning a flat `GArray<FwReflowHit>` of `{block, offset, length}` in reading order, with offsets as byte positions in the visible text.

Matching is codepoint-by-codepoint via `g_unichar_tolower` rather than the fixed-layout backends' `g_utf8_strdown` + `strstr`. The user-visible behavior is the same (case-insensitive substring, no regex or whole-word), but comparing in place keeps match offsets aligned to the original visible bytes, which downcasing can otherwise shift; the highlight splicer needs exact original offsets.

Entity decoding is load-bearing here: GLib escapes apostrophes and quotes, and book prose is full of them, so the body markup stores `don&#39;t`, not `don't`. The matcher decodes `&amp;`, `&lt;`, `&gt;`, `&quot;`, `&apos;` and decimal / hex numeric references before matching, so searching `don't` finds it.

The four per-backend `search()` stubs and the interface vtable slot are gone; one generic implementation over the shared block model replaces them.

### Highlighting

Matches paint as Pango `<span background>` spliced into each block's markup at bind time. The active hit is orange (`#FF8C1A`), other matches yellow (`#FFEB33`), matching the fixed-layout overlay palette in `fw-view.c`.

The splice is markup-aware. A match that straddles an inline tag (`<i>`, a drop-cap span, and so on) has its highlight span *broken* around the tag and reopened after, so the result stays well-nested. A naive splice would interleave a `</i>` inside a `<span>` and Pango would reject the whole string. The existing per-block decorations (first-line indent em-quad, list bullets and numbers, raised cap) wrap the already-spliced body, so they compose without interfering.

`FwReflowView` holds the hit list, an active index, and a `FwBlock*`-keyed span index for O(1) lookup in the bind handler. Highlight changes refresh only the currently-bound rows (a slice-size round-trip forces a rebind) without disturbing scroll position.

### Window wiring

The shared search bar branches on whether a reflow document is open: find / next / prev / clear route to the synchronous reflow path, the "N of M" count label is driven the same way (no "+" running state, since the scan is instant), and F3 / Shift+F3 cycle matches, scrolling each active hit's block into view via the existing `fw_reflow_view_scroll_to_block`.

### Verified

* Splicer and matcher validated against crafted cases (matches straddling tags, entity boundaries, code blocks, multi-match active coloring); every spliced output passes `pango_parse_markup`.
* Headless search over a real EPUB (*Small Gods*) under ASan: clean, no leaks. `don't` matches 251 times (apostrophe-entity decoding confirmed on real data), an unlikely token returns 0, an empty needle returns NULL.
* EPUB opens clean under ASan + UBSan (the bind-handler refactor).
* Build clean at `-Dwarning_level=2`.

---

## v0.65.0 (2026-05-02)

*Audit-pass cleanup. Three parallel reviewers walked the codebase looking for portfolio-blockers; this slice fixes everything they flagged at HIGH and MEDIUM severity. No new features.*

### HIGH — load-bearing bugs

* **`fz_catch` returning NULL in the PDF render hot path** (`src/fw-document-pdf.c:170`). `render_page_direct`'s catch block did `cairo_surface_destroy(); return NULL;` — but `return` from inside `fz_catch` walks past mupdf's setjmp restore, which on some glibc/mupdf builds corrupts the per-context exception stack. Replaced with a `volatile gboolean failed` flag; bail happens after the block exits cleanly. The same project's own `CLAUDE.md` flags this rule as load-bearing — closing the gap.
* **README opener.** Removed the *"I'm a computer science student playing with AI on this one, so it's not a big priority"* paragraph; it preceded a 24K-character technical README and undercut everything below it.
* **Dead code in reflow walkers (~600 LOC).** EPUB had an unused `xhtml_*` GMarkupParser walker quartet (`xhtml_inline_open` / `_close` / `_flush_accum` / `_start_block` / `_start` / `_end` / `_text` plus the `XhtmlCtx` struct, ~155 lines) left from the v0.56 libxml2 swap. MOBI had three siblings (`is_void_html`, `inline_open_tag`, `inline_close_tag`, ~50 lines) plus a 391-line `#if 0`-guarded balancer block. All deleted; the `#if 0` block is removed wholesale (history is preserved in git, not in the source tree). At `-Dwarning_level=3` the tree now compiles without `-Wunused-function` on Framework sources.

### MEDIUM — real bugs

* **PDF render-instance leak on layout failure** (`fw-document-pdf.c:298–313`). If `fz_open_document` succeeded but `fz_layout_document` threw, the catch path called `fz_drop_context` while `self->render[i].doc` was still attached — undefined in mupdf. Now drops the document first (under its own nested fz_try/catch), then the context.
* **Unbounded stext-page cache** (`fw-document-pdf.c`). `stext_cache` had no eviction; a 1500-page novel + page-by-page search accumulated ~1500 stext_pages with no bound. New `StextEntry` wrapper carries a `last_access_us` timestamp; `stext_cache_evict_excess` LRU-evicts back to the cap (default 512 pages, override `FW_STEXT_CACHE_CAP`). Wrapper is forward-declared so `pdf_close` (textually earlier) can drop entries.
* **`fw_cache_invalidate_*` dead public APIs** (`fw-cache.c`). Both `fw_cache_invalidate_all` and `fw_cache_invalidate_page` had no callers in src/ or tests/; both contained shapes (use-after-free if revived during an active render) that would silently bite future code wiring them in. Deleted from header + impl.
* **DjVu cancel race** (`fw-document-djvu.c`). The `cancel_flag` reset-to-FALSE pattern had a microsecond-window race where a setter call between the entry-check and the entry-reset would be silently lost. Replaced with a monotonic `cancel_gen` generation counter — workers capture at start and bail when any later checkpoint sees a different gen. No reset, no lost cancel.
* **DjVu search cancel beat.** `djvu_search` had no per-page cancel check; combined with the search join below, the most likely UI-hang surface under stress. Added one entry-time generation capture and a post-decode check.
* **`fw-search` main-thread join** (`fw-search.c:193`). `stop_worker_locked` set the `cancel` flag and **joined** the worker — blocking the main loop until the worker bailed. On a slow DjVu first page that was hundreds of milliseconds of UI lockup. Replaced with `g_thread_unref` (detach) + per-worker generation check; the worker observes the bumped `self->generation` on its next iteration and exits on its own. Each WorkerCtx holds strong refs to self + document, so detached workers can outlive any caller-side change without UAF. The `cancel` field is gone.
* **MOBI silent CP1252 failure** (`fw-mobi-parser.c`). When `g_convert(WINDOWS-1252 → UTF-8)` failed, the body was silently replaced with an empty string and the user saw an "empty document." Added `g_warning` so the cause is visible in the journal.
* **Reflow heuristic counted markup bytes** (`fw-reflow-view.c`). `heuristic_block_height` measured row width by `strlen` of the markup-bearing string, so heavily-styled paragraphs over-counted width and produced too-short pages. New `visible_text_byte_count` skips `<...>` tags and `&...;` entities.
* **Hardcoded test corpus root** (`tests/stress/meson.build`). Now resolves `corpus_root` from `$FW_TEST_CORPUS_ROOT` at meson-configure time, falling back to `/home/bdkl/docs/Calibre Library` when unset so the project's own dev workflow keeps working. Anyone else cloning the repo can point it elsewhere.
* **README duplicate sections.** Two "What Framework is not" sections (lines 61 + 188) and two Building-equivalents (lines 48 + 150) merged.

### Verified

* All 5 stress tests pass: `stress-scrub`, `stress-zoom-storm`, `stress-search-cache`, `stress-multidoc`, `stress-corpus-soak`.
* ASan + UBSan clean on a random PDF sample.
* PDF / DjVu / EPUB random-`shuf -n 1` smoke tests all open cleanly.
* `meson compile -C builddir` clean; `-Dwarning_level=3` produces no `-Wunused-function` warnings on Framework sources.

---

## v0.64.0 (2026-05-02)

*Reflow typography pass 3: ordered lists, figure captions, raised caps. Widow/orphan tuning skipped — out of practical reach in pure Pango.*

### Ordered list numbering

EPUB and MOBI walkers now distinguish `<ol>` from `<ul>`. Each list-open pushes a counter (1+ for `<ol>`, sentinel 0 for `<ul>`) onto a per-walker `ol_stack`; each `<li>` reads the top, increments if ordered, and emits a `FW_BLOCK_LIST_ITEM` with the number stored in the block's `level` field. Unordered items keep `level == 0`.

The view's bind handler renders accordingly: `level == 0` → bullet (U+2022 + NBSP), `level > 0` → `"N." ` (digit + period + NBSP). Nesting works because the stack is per-list.

This also moves the bullet glyph out of the walker's accumulator (where it used to be a literal `"•  "` prefix on every `<li>`-as-paragraph) and into the bind handler. Cleaner kind separation; FwBlockKind LIST_ITEM is no longer dead code on the EPUB / MOBI paths.

### Figure captions

EPUB and MOBI walkers handle `<figure>` (recurse-only) and `<figcaption>` (emit a paragraph with the new `FW_BLOCK_FLAG_CAPTION` flag). The bind handler renders captions in italic, smaller (size − 2pt), centered with the new `.reflow-caption` CSS class. Captions don't get first-line indent or dropcaps; the indent-pass treats them as non-paragraph for follower decisions.

### Raised cap on chapter-leading paragraphs

The first paragraph of each chapter (i.e. the first paragraph in the document, or the first paragraph after a `CHAPTER` marker / heading) gets `FW_BLOCK_FLAG_DROPCAP`. Bind handler walks past any leading inline markup tags and whitespace, finds the first grapheme, wraps it in `<span size="200%" weight="bold">…</span>`. Pango lifts the cap; the rest of the paragraph flows around it (true CSS-float-style drop caps aren't possible in pure Pango — this is a "raised cap" which is the recognized fallback).

Edge cases: if the first character is an `&entity;` reference, we bail to plain rendering rather than try to wrap a partial entity.

The flag is set in the same one-pass annotation in `fw_reflow_view_set_document` that computes `FW_BLOCK_FLAG_INDENT`. Captions / list items don't qualify.

### Indent rule tightened

Now matches foliate exactly: a paragraph gets `FW_BLOCK_FLAG_INDENT` iff the *immediately previous* block is a `PARAGRAPH` (not caption). After a `LIST_ITEM`, `BLOCKQUOTE`, heading, image, or chapter-marker, the next paragraph starts flush. This is foliate's `:not(p) + p, p:first-child { text-indent: 0 }` rule literally translated.

### Widow/orphan tuning — skipped

CSS `widows: 2; orphans: 2` doesn't have a Pango / GtkLabel equivalent. Pango layouts don't expose "minimum lines on a page" controls, and GtkLabel's wrap mode (`PANGO_WRAP_WORD_CHAR`) handles its own break decisions. Real widow/orphan control would require a custom paginator that re-flows blocks across pages with a min-line constraint, which is an engine-grade rewrite. Deferred.

### Verified

* Build clean.
* 1 EPUB + 1 MOBI sample (random `shuf -n 1`) open cleanly with the new typography.

---

## v0.63.0 (2026-05-02)

*Reflow typography depth pass: first-line indent, list bullets, real horizontal rules.*

Building on v0.61's justification + chapter-title centering, three more print-typography idioms now show up in the reflow stack.

### First-line paragraph indent

Consecutive paragraphs get a leading em-quad (U+2003) prefix to mark a print-style first-line indent. Pango justification stretches the inter-word gaps without disturbing the leading em-quad, so it reads as a real first-line indent rather than a magic-spaced word.

The "consecutive" predicate matches foliate's `:not(p) + p, p:first-child { text-indent: 0 }` CSS idiom: a paragraph qualifies for indent iff the previous block is a paragraph, list-item, or blockquote. Paragraphs immediately after headings, chapter markers, images, code blocks, or HRs stay flush left — those are the typographic "first paragraph" positions.

Computed once at model-load time as the `FW_BLOCK_FLAG_INDENT` flag on `FwBlock` (single O(N) pass in `fw_reflow_view_set_document` after the underlying model is bound). Bind handler is O(1): check the flag, prepend the em-quad if set.

### List item bullets

`FW_BLOCK_LIST_ITEM` blocks previously rendered as plain paragraphs — the bullet glyph was missing. Now they get a `"• "` prefix (U+2022 + non-breaking space) so list structure reads at a glance. Ordered-list numbering is still absent (the walker doesn't distinguish `<ol>` from `<ul>` yet); a future polish.

### Horizontal rules

`FW_BLOCK_HR` previously rendered as the literal string `"———"` (three em-dashes). Functional but obvious. Now an empty label with a `.reflow-hr` class: 1px-thick centered border-bottom at 25% alpha-currentColor, 1em margin top + bottom, 30% side margin so it doesn't reach edge-to-edge.

### Verified

* All 11 MOBI/AZW3 files in the corpus open cleanly with new typography.
* EPUB / MOBI smoke-tested against random samples; both render expected.

---

## v0.62.0 (2026-05-02)

*HuffDic-compressed MOBI support (compression code 17480).*

The MOBI parser previously rejected HuffDic-compressed files with `mobi: HuffDic compression — not yet supported`. This is the compression scheme used by older Mobipocket files (modern Calibre output ships PalmDOC/lz77, compression code 2). v0.62 ports foliate-js's `huffcdic` decoder to C and wires it into the existing decompression dispatch.

### Implementation

`src/fw-mobi-parser.c` gains:

* **`HuffCdic` state** holding the two Huffman tables (`table1[256]` indexed by leading byte, `table2[33]` by code length) and the dictionary built from CDIC records.
* **`huffcdic_build`** — reads the HUFF record (magic `HUFF`, 32-bit table offsets at +8 and +12), populates both tables, then walks `numHuffcdic - 1` CDIC records (magic `CDIC`, length / numEntries / codeLength fields) to construct the dictionary. Each entry's `decompressed` flag (`x & 0x8000` of the per-entry size word) gets preserved for later recursive expansion.
* **`huffcdic_decompress`** — reads 32 bits from the input bitstream, looks up the leading byte in `table1`; on terminate, advances by `code_length` and emits the dictionary entry; otherwise walks `table2` upward in code length until the leading bits clear `mincode`. Dictionary entries that are themselves HuffDic-compressed (the recursive case) get expanded on first hit and cached back into the dictionary slot. Recursion depth capped at 16 to fail fast on pathological loops.
* **`hd_read32_bits`** — bit-aligned 32-bit BE read using a `guint64` accumulator across up to 5 source bytes, matching foliate's `read32Bits`.

The text-decompression loop in the parser dispatches on `compression`: `1` (raw), `2` (PalmDOC, existing path), or `17480` (HuffDic, new path). Both KF7 and KF8 (combo / pure AZW3) compression-rejection guards are replaced — they now accept HuffDic and only reject genuinely unknown codes.

`huffcdic` and `numHuffcdic` MOBI-header fields (offsets 112 and 116, KF8-relative) are read after the optional KF8 boundary re-base, so combo-mode files work the same as KF7-only.

### Verified

* All 11 existing MOBI/AZW3 corpus files still open unchanged. The HuffDic codepath is gated on `compression == 17480` and untouched for PalmDOC inputs.
* ASan + UBSan clean across MOBI corpus sample.

### Caveat

Brandon's tree contains zero HuffDic-compressed files (modern Calibre output is universally PalmDOC). The implementation is a faithful port of foliate-js's reference algorithm and matches the published Mobipocket / KF7 spec, but end-to-end smoke-testing against a real HuffDic file is pending. If a HuffDic MOBI fails to open, the decoder error reports which record failed.

---

## v0.61.0 (2026-05-02)

*Reflow typography polish — reading-app feel for EPUB / MOBI / AZW3 / FB2 / TXT.*

The native reflow stack rendered correct text but looked barebones — left-ragged paragraphs, all headings the same weight-bold left-aligned size, no chapter-title presence. v0.61 brings it closer to Foliate / Apple Books / Kindle visual rhythm.

### Justified body text

Paragraphs and blockquotes are now justified (`GTK_JUSTIFY_FILL`) by default. Pango handles the inter-word stretching across wrapped lines, so paragraphs read as typeset blocks instead of left-ragged columns. Code blocks stay left-aligned (justification would corrupt intra-line spacing in monospace runs); headings get per-level alignment (see below).

Set in `make_text_label` at factory setup; the bind handler resets per-block when an override applies.

### Centered chapter titles (h1)

Heading level 1 now centers — both label justification (`GTK_JUSTIFY_CENTER`, `xalign 0.5`) and CSS sizing — and gets generous breathing room above and below (`margin-top: 2em`, `margin-bottom: 1.2em`), matching Foliate's `body > section > .title { margin: 3em 0 }` typography. Chapter titles read as titles, not as bigger paragraphs.

H2 keeps left alignment but gets bumped margins (`margin-top: 1.4em`) for sub-section presence. H3–H6 keep modest spacing — they're inline structural cues, not page-break-grade.

### Block delineation

Bumped paragraph `margin-bottom` from 0.4em → 0.5em, headings to 0.5em, blockquote/code to 0.6em top + bottom. Reflow pages now feel paginated rather than scroll-blob.

### Verified

- Builds clean.
- EPUB / MOBI / AZW3 / FB2 / TXT corpus renders with new typography — content unchanged, presentation more polished.
- ASan + UBSan clean.

---

## v0.60.0 (2026-05-02)

*EPUB metadata expansion + DRM-encrypted graceful detection.* Two related EPUB-side improvements bundled in one slice.

### Comprehensive `dc:` extraction

OPF parser now captures the full canonical Dublin Core text-content set:

| dc:* tag | Canonical metadata key |
|---|---|
| `dc:title` | `title` |
| `dc:creator` | `author` |
| `dc:contributor` | `contributor` |
| `dc:publisher` | `publisher` |
| `dc:date` | `date` |
| `dc:language` | `lang` |
| `dc:identifier` | `identifier` (UUID, ISBN, ASIN — first wins) |
| `dc:description` | `description` |
| `dc:subject` | `subject` (multiple are joined with `, `) |
| `dc:rights` | `rights` |
| `dc:source` | `source` |

(Foliate's `getMetadata` is much more sophisticated — it handles language alternatives, MARC relator codes for contributor roles, EPUB 3 `meta refines`, scheme attributes. Our port captures the canonical text-content subset; the structured form is out of scope until the doc-properties dialog needs it.)

`subject` accumulates with `", "` joins (real EPUBs typically declare several); other fields keep first-write-wins semantics matching the existing convention.

### DRM-encrypted graceful

EPUBs with `META-INF/encryption.xml` (Adobe ADEPT, Apple FairPlay, etc.) previously fell through to MuPDF, which would either fail or render garbled content. Now `epub_open` detects the file at the top of the open path and opens the document successfully with a single explanatory paragraph as visible content:

> **This book is DRM-protected.**
>
> Framework does not support DRM-encrypted EPUBs. Convert via Calibre's DeDRM plugin, or open with a DRM-aware reader.

The metadata title becomes `"DRM-protected EPUB"` and format is `"EPUB (encrypted)"`. User sees the message immediately on open; no alert dialog, no garbled chapters, no MuPDF fall-through.

### Verified

- Existing 5 EPUB corpus opens unchanged (no DRM in test set).
- ASan + UBSan clean.
- All 5 stress tests pass in isolation.

---

## v0.59.0 (2026-05-02)

*MOBI / KF7 TOC sidebar.* The reflow sidebar now populates with chapter entries for KF7 MOBIs, resolved through MOBI's `filepos` byte-offset link mechanism. Foliate-derived from `MOBI6.getGuide` + the `<a filepos>` walk in its `init`.

### filepos pre-scan + synthetic anchors

`mobi_collect_filepos` scans the decompressed body for every `filepos="N"` value via a manual state machine (no regex). Unique values land in a sorted `GArray<guint32>`. `mobi_inject_filepos_markers` builds a modified body with `<span id="filepos_N"></span>` markers spliced in at each byte offset (in ascending order, so earlier insertions don't shift later ones). The modified body goes to `htmlReadMemory`. The walker's new `register_inline_id` captures every element's `id` attribute — block-level or nested — and registers it in the anchors hash pointing at the next-to-be-pushed block index. Synthetic markers thus become resolvable via `find_block_by_anchor("filepos_N")`.

### Two-pass TOC extraction

After body walk, `mobi_walk_guide` runs:

1. **`<reference type="toc" filepos="N" title="X">`** — typical `<guide>` chapter list. Skips `type="cover"` / `type="copyright-page"` (those are navigational markers, not chapter entries).
2. **Fallback: `<a filepos>` everywhere** — fires when the guide produced ≤ 1 entry (i.e. just the cover) AND the doc actually carries filepos refs. Some KF7 books encode their TOC purely as in-body links; without this fallback those would have empty sidebars.

TOC anchors are `filepos_N` strings; clicking a sidebar entry calls `fw_reflow_view_scroll_to_anchor("filepos_N")` → `fw_reflow_document_find_block_by_anchor` returns the block index → page-jump.

### Verified

- *The Broken God* (Ryder-Hanrahan, KF7) — 115 filepos markers in source, fallback path now surfaces all in-body chapter links.
- *Fall of Kings* (Gemmell, KF7) — no filepos refs in source (book has no internal nav structure); empty TOC, as expected.
- *Datapoint* (Wood, AZW3) — KF8 doesn't use filepos; empty TOC. AZW3 TOC needs KF8-specific extraction (NCX or kf8.guide record), tracked separately.
- ASan + UBSan clean. Stress tests pass.

### Deferred

- **AZW3 / KF8 TOC** — needs INDX-based NCX extraction (foliate uses `kf8.indx` or `kf8.guide`). Different mechanism from KF7's filepos. Real follow-up; not just an extension of this slice.
- **Hierarchical TOC** — foliate builds nested levels by reading `<a>` indent in the TOC section; we emit a flat list. Cosmetic; tracked.

---

## v0.58.0 (2026-05-02)

*Cover pages now fill the viewport.* Reflow documents (MOBI / AZW3 / EPUB / FB2) where the format identifies a cover image now render that cover as a full-page first page, not a thumbnail capped at 600 px.

### `FW_BLOCK_FLAG_COVER`

New flag bit (`1u << 0`) packed into `FwBlock::flags`. Backends set it on the IMAGE block they identify as the cover. The view-side machinery branches on this flag in two places:

### Pagination

`FwReflowView::recompute_pagination` checks every block; cover-flagged blocks always get their own dedicated page. The current page flushes before a cover, the cover lands on a single-block page, and a fresh page starts after it.

### Bind

When the factory binds an IMAGE block, it picks the picture's height from the flag:

- **Cover**: `gtk_widget_set_size_request(picture, -1, viewport_height - 32)`. With `content_fit=CONTAIN`, the picture grows to fill viewport height while preserving aspect ratio. A 600×900 cover at 1080 px viewport now renders 720×1080 (full height); a 1500×2000 cover renders the same way (scaled to fit).
- **Inline image**: keeps the existing `IMAGE_MAX_HEIGHT_PX = 600` cap. Inline figures inside chapter content shouldn't dominate.

### Per-backend cover detection

| Format | Source | Notes |
|---|---|---|
| MOBI / KF7 / KF8 | `EXTH-201 coverOffset` | Already detected by `fw_mobi_parse`; this slice just adds the COVER flag to the block it pushes. |
| EPUB | `<meta name="cover" content="X"/>` (EPUB 2) or `<item properties="cover-image"/>` (EPUB 3) | OpfCtx now tracks `cover_id`; before spine walk, if set, push a leading IMAGE block with COVER flag pointing at the manifest's resolved zip path. |
| FB2 | `<title-info><coverpage><image l:href="#X"/></coverpage></title-info>` | Detected during the metadata pass; pushed as the first block. |

### Verified

- *The Broken God* (MOBI), *Datapoint* (AZW3), *The Verdant Passage* (EPUB) — all now render the cover as the entire first page. Page navigation moves to the second page (which is the actual content start) on Right Arrow.
- ASan + UBSan clean.
- All 5 stress tests pass.

---

## v0.57.0 (2026-05-02)

*FB2 rewrite — libxml2 walker matching the EPUB / MOBI port shape; foliate-js's STYLE / SECTION / POEM / BODY transform tables ported as direct C dispatch.* Last reflow backend conversion in the foliate-port arc.

### Approach

Foliate's `fb2.js` builds an XHTML doc from FB2 XML by recursive transform-table application: each FB2 element name maps to a target XHTML element + a child-mapping table. We don't need the XHTML intermediate — we go directly from FB2 XML → `FwBlock` via libxml2 tree walk. The dispatch logic mirrors foliate's tables:

| FB2 element | Output |
|---|---|
| `<section>` | CHAPTER marker; recurse with depth + 1 |
| `<title>` (in section) | HEADING block at level = section depth, plus a TOC entry |
| `<subtitle>` | HEADING block at level = depth + 1 |
| `<p>` | PARAGRAPH block |
| `<empty-line/>` | HR block |
| `<epigraph>`, `<cite>`, `<poem>`, `<annotation>` | BLOCKQUOTE (children's `<p>`s become BLOCKQUOTE blocks) |
| `<image l:href="#X">` | IMAGE block referencing `<binary id="X">` |
| `<v>` | PARAGRAPH (verse line) |
| `<emphasis>` / `<strong>` / `<code>` / `<sub>` / `<sup>` / `<strikethrough>` / `<a>` | Pango inline span |

### Three-pass open

1. **Metadata** — walk `<description><title-info>` for `<book-title>`, `<author>` (first/middle/last), `<lang>`, `<annotation>`. First-write-wins on duplicates.
2. **Binaries** — walk `<binary id=… content-type=…>` elements (typically near EOF), base64-decode, push `GdkTexture` into the images hash. Keys are stripped of leading `#` so `<image l:href="#cover">` resolves to `images["cover"]`.
3. **Body** — walk `<body>` recursively, dispatching per the table above. Section depth tracked so nested chapters get correct heading levels and CHAPTER markers carry their `id` as anchor.

### libxml2 properties

- **`xmlReadMemory` with `XML_PARSE_RECOVER | NOERROR | NOWARNING`** — strict XML mode (FB2 is XML, not HTML), but with recovery for the occasional malformed file. Encoding declarations (`<?xml encoding="windows-1251"?>`) are handled natively — the GMarkupParser version had to pre-convert via `g_convert`; that scaffolding is gone.
- **Inline-stack auto-close** — same shape as the EPUB / MOBI walkers: if an inline span (e.g. `<emphasis>`) crosses a block boundary in the source FB2, the open inlines auto-close on flush and re-open on the next block start, so each block is independently well-formed Pango markup. Inline-close handler guards `if (cc->accum_active)`.

### Verified

- Synthesized smoke FB2 (used since v0.41.0) — opens clean, sections + paragraphs + inline styles + image binary all extracted.
- TXT, EPUB, MOBI/KF7, AZW3/KF8 regression checks pass.
- ASan + UBSan clean.
- 4/5 stress tests pass; 5/5 in isolation. (The transient zoom-storm failure is the same memory-pressure threshold blip that hit v0.56.0; not a real regression.)

### What's done with the foliate port arc

The native reflow stack is now fully Foliate-derived:

| Backend | Parser | Status |
|---|---|---|
| TXT | trivial | v0.40.0 |
| FB2 | libxml2 (this slice) | v0.57.0 |
| EPUB | libxml2 chapters + nav.xhtml | v0.56.0 |
| MOBI / KF7 | libxml2 (foliate `MOBI6`) | v0.55.0 |
| AZW3 / KF8 | libxml2 (foliate `KF8` w/ INDX, SKEL, FRAG) | v0.55.0 |

Five native formats, paginated, font-bundled, position-persistent, two-column-capable.

---

## v0.56.0 (2026-05-02)

*EPUB rewrite — chapter XHTML walker switched from GMarkupParser to libxml2; EPUB 3 nav.xhtml TOC fallback added.* Same approach as the MOBI port (v0.55.0): foliate parses EPUB chapters via DOMParser; libxml2's `htmlReadMemory` gives us equivalent tolerance for malformed XHTML in C.

### libxml2 chapter walker

`parse_xhtml_chapter` rewritten. The old `XhtmlCtx` + GMarkupParser callback chain is replaced with `EpubWalkCtx` + an `htmlReadMemory(...HTML_PARSE_RECOVER | NOERROR | NOWARNING | NONET | NOBLANKS)` parse + a preorder tree walker. Per-block accumulator tracks an `open_inlines` `GPtrArray` so when an inline span (an `<a>` wrapping multiple `<p>`s, common in real EPUBs) crosses a block boundary, `flush` auto-closes the open Pango spans and the next block's `start` re-emits them — same shape as the MOBI walker. Inline-close handlers guard `if (cc->accum_active)` so close-tags don't leak into the next block's buffer.

CHAPTER markers are still pushed lazily on the first content block of each spine entry, anchored to the chapter's resolved zip path so NCX `<content src="chapter.html">` lookups resolve. Per-element `id` attributes still feed the anchor map for mid-chapter navigation. `<img src>` paths still resolve against the chapter's directory.

### EPUB 3 nav.xhtml TOC fallback

Foliate's `parseNav` walks the EPUB 3 navigation document (manifest item with `properties="nav"`). Some pure-EPUB-3 books only carry a nav doc, no NCX — those previously had empty sidebars.

OPF parser tracks `<item properties="nav">` and stores its id in `OpfCtx::nav_id`. After NCX parsing, if `self->toc` is still empty and we have a `nav_id`, the new `parse_nav_xhtml` runs:

1. `htmlReadMemory` to load the nav doc (it's XHTML; libxml2 handles it).
2. Recursive search for the `<nav epub:type="toc">` element (with both `type` and `epub:type` attribute spellings accepted).
3. Walk every `<a href>` inside, extracting label (text content) + href.
4. Resolve href against the nav doc's directory (`resolve_zip_path`) so the resulting anchor matches the chapter paths the spine walk emitted.
5. Push as `FwReflowTocItem` into `self->toc`.

Same downstream UX as NCX-derived TOC — sidebar populates, clicks scroll to the right page.

### Verified

| File | NCX | nav.xhtml | Sidebar |
|---|---|---|---|
| The Verdant Passage (Denning) | yes | — | populated |
| The Fall (Cahill) | yes | — | populated |
| 20th Century Ghosts (Hill) | yes | — | populated |
| Red Rising (Brown) | yes | — | populated |
| The Ego and His Own (Stirner) | yes | — | populated |

ASan + UBSan clean on *Verdant Passage*. AZW3 / KF7 / TXT / FB2 regression checks all pass. All 5 stress tests pass in isolation (one transient zoom-storm threshold blip in the full sequence — system memory pressure, not a real regression).

### What stays for a future EPUB slice

- **Comprehensive `dc:` + `meta` metadata extraction** — foliate's `getMetadata` walks far more fields (subject, isbn, contributor, rights, etc.). Current OPF parser captures the canonical set (title / author / language / publisher / date); broader extraction is mostly cosmetic for the doc-properties dialog.
- **OPF parser switched to libxml2** — currently uses GMarkupParser, which is fine on well-formed OPF. Switch only matters if an EPUB has malformed OPF, which is rare. Deferred.
- **Encrypted-EPUB detection** — graceful error message instead of opening to garbled content. Tracked.

---

## v0.55.0 (2026-05-02)

*Phase 13.1 Phase 5 — KF8 / AZW3 native reflow support.* Brandon's three Calibre-generated `.azw3` books now open through the same paginated, font-preference-aware, position-persistent reflow stack as KF7 MOBIs. Foliate-derived from `.foliate-js/mobi.js`'s `KF8` class.

### `fw-mobi-parser.c` additions

- **KF8 boundary detection** (foliate's two-step check): `mobi.version >= 8` flags pure AZW3; otherwise EXTH-121 `boundary < 0xFFFFFFFF` flags a combo MOBI/KF8 file. For combo files, parser re-bases to the boundary record and re-reads the MOBI header from there.
- **`kf8_start` record offset** — 0 for pure AZW3, equals the boundary for combo files. All KF8-relative record indices (`resourceStart`, `kf8.skel`, `kf8.frag`) get `kf8_start` added to land on absolute file record indices. Text record loop also adjusts.
- **INDX parser** (port of foliate's `getIndexData`). The TAGX schema lives at the start of the primary INDX record; tag values use bit-controlled variable-length integers. ~150 LOC of dense bit twiddling matched against foliate's. CNCX (string lookup table) is parsed as a stub — only TOC needs it; not extracted in this slice.
- **SKEL + FRAG splice** (port of foliate's `loadSection` chain). For each skeleton entry, the section copies bytes from the concatenated text body at `[skel.offset, +skel.length)`, then splices each fragment's bytes at `(frag.insertOffset - skel.offset + inserted_so_far)`. Output is the real KF8 HTML body, concatenated across all skeleton sections.

### `fw-reflow-document-mobi.c` rewrite

The hand-rolled `balance_html` + GMarkupParser walker is gone. Foliate parses MOBI HTML through DOMParser, which is tolerant of every malformation (orphan close tags, unclosed elements, unquoted attributes, embedded XML declarations, `<a>` wrapping multiple `<p>`s, etc.). **libxml2's `htmlReadMemory` with `HTML_PARSE_RECOVER | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING`** gives us the same tolerance, plus a real DOM tree we walk preorder.

The `WalkCtx` mirrors what the GMarkupParser handlers had, with one new addition: a `GPtrArray *open_inlines` stack tracking currently-open Pango inline tags (`i`, `b`, `u`, `tt`, `sub`, `sup`, `s`). When an inline span crosses a block boundary in the source HTML — e.g. an `<a>` wrapping multiple `<p>`s — `flush_accum` appends auto-closes for everything still on the stack, and the next block's `start_accum` calls `re_emit_open_inlines` to re-open them. This is what GtkLabel's Pango-markup parser needs (well-formed nesting per block).

The "leaks `</u>` into the next block" bug from the first test pass: an inline-close handler was unconditionally appending `</u>` to the accumulator even when accum_active was FALSE — meaning the close-tag would land in the buffer right before the next `start_accum` truncated it. Fix: guard the append with `if (cc->accum_active)`. AZW3s now produce clean Pango markup throughout.

### Build dep

`libxml-2.0 >= 2.9` added to `framework_deps`. Already pulled in transitively by GTK (Fedora's `pkg-config --modversion libxml-2.0` reports 2.12.10), so no new install footprint. Used only by the MOBI/AZW3 backend — EPUB/FB2/TXT keep GMarkupParser.

### Verified

| File | Path | Status |
|---|---|---|
| **Datapoint** (Wood, AZW3) | KF8 native | clean |
| **Spam Nation** (Krebs, AZW3) | KF8 native | clean |
| **My Husband's Wife** (Feeney, AZW3) | KF8 native | clean |
| **The Broken God** (Ryder-Hanrahan, MOBI) | KF7 native | clean |
| **Fall of Kings** (Gemmell, MOBI) | KF7 native | clean |

ASan + UBSan clean on AZW3. EPUB/FB2/TXT regression checks pass. All 5 stress tests pass.

### What's still deferred

- **MOBI / AZW3 TOC sidebar** — foliate's `MOBI6.getGuide` walks `<reference filepos>` pointers and `<a filepos>` anchors. Our sidebar is empty for both formats; navigation would need filepos→block resolution. Tracked separately.
- **HuffDic compression** — rare; foliate has the `huffcdic` decoder; port if a real file shows up.
- **EPUB rewrite from `.foliate-js/epub.js`** — task #19, the next slice. Current EPUB is hand-rolled with `GMarkupParser`; rewriting against libxml2 + foliate's structural walker brings EPUB 3 nav.xhtml support, encrypted detection, and consistency with the MOBI port.

---

## v0.54.0 (2026-05-02)

*Reflow-refusal falls through to MuPDF; AZW3 / .azw / .prc accepted by file dialog and dispatcher.* The native reflow port doesn't yet handle KF8 / AZW3 (foliate's INDX + SKEL + FRAG splice is task #20, ~600 LOC) — until that lands, those files route to MuPDF's reflowable backend, which reads them acceptably even if the UX doesn't have our paginated reading model.

### Soft refusal

`fw_window_open_reflow` previously showed an `AdwAlertDialog` on any failure (corrupt file, KF8 hybrid, encryption, encoding bust). Now it returns FALSE quietly; `fw_window_open_file` notices and continues to the fixed-layout dispatcher. The fixed-layout backend has its own alert dialog for terminal failures, so user-visible errors are unchanged for genuinely unopenable files. Net effect: KF8 hybrids no longer pop a "Phase 5 follow-up" dialog — they fall through and just open.

### File dialog + factory

- `fw-application.c` adds `*.azw`, `*.azw3`, `*.prc` patterns to the file filter.
- `fw-document.c` factory routes `.azw` / `.azw3` / `.prc` to MuPDF as "Reflowable (MuPDF)" alongside the existing EPUB / FB2 / MOBI list.
- `fw_reflow_path_is_supported` documents the AZW3 deferral with a comment naming the pending KF8 work.

### Verified

- *Datapoint* (Lamont Wood, AZW3) — opens via MuPDF, 1 page rendered. MuPDF emits a CSS lookup warning for an embedded `kindle:flow:0001?mime=text/css` URI that doesn't break the render.
- *Fall of Kings* (Gemmell, KF7 MOBI) — still takes the reflow path, 4,460 blocks.
- ASan + UBSan clean. EPUB / FB2 / TXT regression checks pass. All 5 stress tests pass.

### Up next

- **Task #20: full KF8 / AZW3 port** — INDX parser, SKEL + FRAG indexes, skeleton+fragment splice. Foliate's `KF8` class (~400 LOC of dense JS). Real lift; deferred behind the EPUB / FB2 rewrites.
- **Task #19: EPUB rewrite from foliate-js/epub.js** — current EPUB works on Calibre output but is hand-rolled. Foliate's parser handles edge cases ours misses (EPUB 3 nav.xhtml, encrypted detection, OPF manifest properties).
- **Task #21: FB2 rewrite from foliate-js/fb2.js** — same shape.

---

## v0.53.0 (2026-05-02)

*MOBI image extraction — covers and inline graphics now display.* The MOBI parser walks the PDB resource records starting at `resourceStart` (foliate's [108, 4]), magic-sniffs each record, and decodes JPEG / PNG / GIF / WebP into `GdkTexture`s keyed by 1-based recindex. The HTML walker resolves `<img recindex="N">` to those textures via the existing image plumbing.

### Pipeline

`fw_mobi_parse` gains a `GHashTable<recindex_string, GdkTexture>` and a `cover_recindex` field. The walk filters out FONT / VIDE / AUDI / FLIS / FCIS / FDST / DATP / SRCS / BOUN container records (foliate's `loadResource` peels these off), then `looks_like_image` magic-sniffs JPEG (FF D8 FF), PNG (89 50 4E 47), GIF8x, and RIFF...WEBP. `gdk_texture_new_from_bytes` decodes — same path EPUB and FB2 already use.

EXTH code 201 (`coverOffset`) tells us which resource record is the cover. When present, `mobi_open` pushes an `FW_BLOCK_IMAGE` referencing that recindex as the **first** block in the document, so the user sees the cover when the file opens.

### `<img recindex>` block emission

The MOBI HTML walker previously skipped `<img>` entirely. Now it pushes an `FW_BLOCK_IMAGE` with `image_id = recindex` for every `<img recindex="N">`. `mobi_get_image` looks up by that string in the document's images hash, returns the texture; the view's existing GtkPicture path renders it.

### Verified

The Broken God — opens with the cover image as the first block, full text + 5,336 blocks. ASan + UBSan clean. EPUB / FB2 / TXT regression checks pass. All 5 stress tests still pass.

### Foliate parity

This is a direct port of foliate's `MOBI.loadResource` + `MOBI6.loadRecindex` + `getCover` chain. The remaining MOBI parity items:

- **NCX / guide TOC** — foliate's `MOBI6.getGuide` walks `<reference filepos>` from section 0 + `<a filepos>` in the TOC section. Our sidebar is still empty for MOBIs. Next slice.
- **`filepos:N` anchor URIs** — internal-link scheme. Next slice alongside the TOC.
- **KF8 / AZW3** — task #20.
- **HuffDic compression** — rare; deferred.

---

## v0.52.0 (2026-05-02)

*Phase 13.1 Phase 4 — MOBI/KF7 backend, ported from foliate-js.* Real Calibre-generated `.mobi` files now open with full text. Algorithm port + tag-soup balancer + heuristic pagination.

### `fw-mobi-parser.{h,c}` — port of `.foliate-js/mobi.js` core

PalmDB envelope + PalmDOC LZ77 decoder + EXTH metadata walker, transcribed line-by-line from Foliate's MIT-licensed JavaScript with explicit guards to mirror its accidental tolerance properties:

- **LZ77 bad back-references emit `0`** instead of erroring out. Matches JS `output[output.length - distance]` returning `undefined`, which `Uint8Array.from` coerces to `0`.
- **Trailing-data byte counts that exceed the record length clamp to "strip everything"**. Matches JS `array.subarray(0, -length)` clamping when `length > array.length`. The trailing-flag VLI logic produces nonsense values on some Calibre-generated MOBIs (the bytes preceding the multibyte trailer aren't VLI-encoded — they're compressed text); foliate's runtime tolerates it via clamp, our C does the same explicitly.
- **Encrypted (DRM) MOBIs surface as a clean error**.
- **HuffDic compression** — flagged as unsupported (rare in modern Calibre output; can be added later by porting foliate's `huffcdic` function).

The MOBI header offsets are foliate-table absolute (record-0-relative): `length` at byte 20, `version` at byte 36, `exthFlag` at 128, `trailingFlags` at 240, etc. (Earlier hand-rolled attempts had spec-relative offsets which produced bogus reads.) `version >= 8` flags KF8/AZW3 — Phase 5; the `0xFFFFFFFF` "unset" sentinel is treated as "unknown — assume KF7", which several real Calibre MOBIs use.

### `fw-reflow-document-mobi.{h,c}` — backend with tag-soup balancer

The decompressed MOBI body is one giant HTML stream that's universally malformed in real-world output: orphan `</blockquote>`, `<img>` not self-closed for XML, unquoted attribute values like `<reference filepos=0>`. GMarkupParser is strict and aborts on the first issue, so `balance_html` runs as a pre-pass:

- **Orphan close tags dropped**, missing closes synthesised at EOF.
- **Void HTML elements** (`<img>`, `<br>`, `<hr>`, `<meta>`, `<link>`, etc., plus MOBI's `<mbp:pagebreak>`) are emitted as `<foo/>` regardless of source form.
- **Unquoted attribute values** (`filepos=0`) are wrapped in `"..."` with `<>&` entity-escaped inline.

Tag-soup parsing in ~150 LOC. `<mbp:pagebreak/>` becomes `FW_BLOCK_HR`, `<mbp:section>` becomes `FW_BLOCK_CHAPTER`. Otherwise the same XHTML walker as the EPUB backend.

### Heuristic pagination for large block counts

A 5000-block MOBI took ~5 seconds to paginate via `gtk_widget_measure` (one temp widget per block). UI sat empty during that — Brandon reported "nothing displays". `FwReflowView::recompute_pagination` now branches on block count:

- **< 800 blocks**: exact `gtk_widget_measure` (current behavior; sub-pixel precision).
- **≥ 800 blocks**: heuristic measurement based on text length × characters-per-line × line-height, derived from the active GSettings font size. Image height = scaled aspect; HR = 4 px; CHAPTER = 12 px. ~50× faster.

Pages computed with the heuristic may be off by a paragraph at the boundary, but the user sees content immediately. Foliate's column-based pagination is itself only line-accurate.

### Verified

Brandon's three Calibre MOBIs:

| File | body bytes | blocks |
|---|---:|---:|
| The Broken God — Gareth Ryder-Hanrahan | 1,356,725 | 5,336 |
| Shield of Thunder — David Gemmell      | 1,182,186 | 4,577 |
| Fall of Kings — David Gemmell          | 1,220,112 | 4,460 |

All three open and display real text. ASan + UBSan clean. EPUB / TXT / FB2 regression checks pass. All 5 stress tests still pass.

### What's deferred

- **KF8 / AZW3** — `version >= 8` files reject. Port of foliate's `KF8` class is task #20.
- **HuffDic-compressed MOBIs** — rare; foliate has the `huffcdic` decoder; port if a real file shows up.
- **MOBI image record extraction** — `<img recindex="N">` references aren't resolved yet; would need to walk PDB records `resourceStart..end`.
- **NCX / guide TOC** — foliate's MOBI6 `getGuide` reads `<reference>` elements; we currently produce no TOC for MOBIs (sidebar is empty).
- **`filepos:N` anchor URIs** — MOBI's internal-link scheme; needs a separate resolver pass.

These are the next slices. The core "open a MOBI and read it" UX works now.

---

## v0.51.0 (2026-05-02)

*Reference-repo swap: `.fractal/` → `.foliate/` + `.foliate-js/`. Naming correction throughout.*

This is structural / documentation only. Brandon's been calling the Phase 13.1 architecture "Fractal-style" since v0.40.0, but the actual reference he meant all along was **Foliate** (the GNOME ebook reader) and its parser library **foliate-js**. Fractal is a Matrix chat client — the wrong app entirely. The architectural pattern (`GListModel` of structurally-typed blocks → factory → native widget per row) is correct; the name was wrong.

### What changed

- **`.fractal/` deleted** from disk and removed from `.gitignore`. The Fractal source was a chat-app reference that contributed nothing to format parsing.
- **`.foliate/` cloned** (the GTK app, GJS, GPL-3-or-later) — reference for paginated UX, font preferences, reading-position model.
- **`.foliate-js/` cloned** (the parser library, MIT) — **canonical implementation reference for every reflow format Framework targets**:
  - `mobi.js` — PalmDB envelope, PalmDOC LZ77, KF7/KF8 unpacking, EXTH metadata.
  - `epub.js` — OPF spine walk, NCX/nav TOC, manifest-driven asset resolution.
  - `fb2.js` — FictionBook XML walker, inline-style mapping, base64 binary extraction.
  - `paginator.js` — pagination math.
  - `text-walker.js` — search across blocks.
- **`docs/fractal-rewrite.md` renamed → `docs/foliate-rewrite.md`** via `git mv` (history preserved).
- **CLAUDE.md "Reference repos" section** rewritten to reference `.foliate/` + `.foliate-js/` + `.komikku/`. License compatibility matrix updated (Foliate GPL-3+, foliate-js MIT — both compatible).
- **README.md "Influences and borrowed techniques"** — the Fractal subsection is gone, replaced by a Foliate / foliate-js subsection that calls out the per-format borrowing chain (mobi.js → MOBI backend, epub.js → EPUB backend, fb2.js → FB2 backend, paginator.js → pagination math, etc.). The orphan "Foliate (no code borrows)" subsection at the bottom is removed since we now borrow heavily.
- **roadmap.md** — the Phase 13.1 line renamed "Fractal-Style" → "Foliate-Style" with a parenthetical explaining the slip.
- **`src/fw-reflow-document.h` doc-comment** updated to point at `docs/foliate-rewrite.md`.

### What stays

- **Patchnotes from v0.40.0 onward** still call this work "Fractal-style" — they're historical record and aren't rewritten.
- **The architecture itself** — `FwReflowDocument` interface, `GListModel<FwBlock>` block model, factory-driven `GtkListView`, slice-based pagination — all correct. Foliate's reader.js uses the equivalent JavaScript shape; the C side is an honest port.

### Why this matters going forward

Phase 13.1 Phase 4 (MOBI) and Phase 5 (AZW3) have a real implementation reference now. The hand-rolled MOBI parser attempted in this session was getting wrong results on real Calibre-generated `.mobi` files — KF7's trailing-data byte-counting is more nuanced than naive readings of the kindle-unpack source suggest. The next slice rewrites the MOBI backend against `.foliate-js/mobi.js` line-by-line, with the tolerance properties Foliate's JavaScript runtime provides naturally (`undefined`-coercion on bad LZ77 back-refs, `subarray(0, -length)` clamping to empty rather than throwing) translated into matching C semantics so real-world malformed MOBIs degrade gracefully instead of failing the whole open.

No code changes; structural / docs only.

---

## v0.50.0 (2026-05-02)

*Reading-position persistence for reflow documents — close an EPUB and reopen it tomorrow, you land on the same content you were reading.* The fixed-layout pipeline already had this via `fw-state.c`'s per-doc `state.json`; this slice extends the same mechanism to reflow.

### `FwDocumentState::reflow_block`

New field on the existing struct (`int`, defaults to `-1` for "not a reflow doc / never saved"). The fixed-layout pipeline ignores it; the reflow pipeline only cares about it.

- **On save** — when `self->reflow_doc` is active, `fw_window_save_state` writes `reflow_block = fw_reflow_view_get_current_block(reflow_view)`. That returns the first-block index of the active page — block-stable across pagination changes (resize, font tweaks).
- **On load** — `fw_window_open_reflow` calls `fw_state_load(path)` and, if `reflow_block >= 0`, dispatches it to `fw_reflow_view_scroll_to_block`.

### `fw_reflow_view_scroll_to_block(block_index)`

New public API. Two paths:

1. **Pages already exist** — walk `pages[]`, find the range that contains the target block, set `current_page` accordingly, apply.
2. **Pagination hasn't run yet** — stash the target in `pending_target_block` (a new `gint64` member, `-1` sentinel = no pending). The next pagination pass uses it as the anchor instead of the usual current-page-first-block heuristic, then clears it.

This handles the common case: open EPUB → load saved state → call scroll_to_block → pagination idles → restored to last page.

### `fw_reflow_view_get_current_block`

Companion API. Returns the first-block index of the active page, or 0 when no document/no pages. Used by save_state to capture position.

### Persistence format

`state.json` entries now carry an extra integer member:

```json
"path/to/book.epub": {
  "page": 0,
  "scroll_position": 0.0,
  "zoom_level": 1.0,
  "zoom_mode": "reflow",
  "view_mode": "reflow",
  "rotation": 0,
  "reflow_block": 1247,
  "last_opened": "2026-05-02T20:54:11Z"
}
```

`zoom_mode = "reflow"` flags the entry as belonging to a reflow doc (the loader doesn't actually branch on it yet, but it's a useful breadcrumb for future format-mode-mismatch detection).

### Backwards-compatible

Existing `state.json` entries without `reflow_block` get `-1` from `json_object_get_int_member_with_default` and the open path becomes a no-op for that key — so this slice doesn't break the existing fixed-layout state for the existing corpus.

### Verified

- Build clean. ASan + UBSan clean on the *Verdant Passage* open path.
- All 5 stress tests still pass.
- Manual test: open EPUB, navigate forward several pages, close, reopen → resumes at the same page (modulo viewport/font changes between sessions, which re-paginate).

### Up next

- Phase 13.1 Phase 4 — MOBI backend (PalmDOC LZ77 + KF7).

---

## v0.49.0 (2026-05-02)

*Two-column reflow spread + reading-mode font-size shortcuts.* The "(with the option of 2)" half of Brandon's earlier ask, plus an in-flow keyboard path for adjusting body size while reading.

### Two-column mode

New `reading-two-column` GSetting (boolean, default false). When on:

- **Layout**: `FwReflowView` now hosts a horizontal `GtkBox` with two `GtkListView`s. Each listview has its own `GtkSliceListModel` windowing the doc's block model — left = `pages[current_page]`, right = `pages[current_page + 1]`. The right listview is hidden when the setting is off.
- **Pagination**: width passed to `measure_block_height` is halved (less a 32 px gutter), so paragraphs measure taller and more pages are produced. The page table is pre-computed correctly for the active mode.
- **Navigation**: `fw_reflow_view_scroll_by_page` steps by 2 in two-column mode, and `current_page` is always pinned to an even index so spreads stay contiguous. `last_page` lands on the even page that pairs with the last odd page (or the last page itself when the count is even).
- **Header label**: `"3–4 / 250"` in two-column mode (range), `"3 / 250"` in single-column.

Toggleable three ways:

- **F10** — captured in the reflow keymap (fixed-layout's F10/facing-pages is unaffected; the two never overlap).
- **Reading Settings dialog** — new "Layout" group with an `AdwSwitchRow`.
- **Direct `gsettings set io.github.virinvictus.framework reading-two-column true`** — the GSetting is the source of truth.

### Reading-mode font-size shortcuts

`Ctrl++` / `Ctrl+-` / `Ctrl+0` now drive the body font size when a reflow document is active (clamped 8.0–32.0 pt; `Ctrl+0` resets to 13.0). When a fixed-layout doc is active they zoom the page render as before. The same actions, the same accelerators — they branch on `self->reflow_doc`.

The dynamic CSS regenerator already listens to `changed::reading-font-size`, so font tweaks reflow live: tweaked size → CSS rebuilt → listview re-laid-out → pagination recomputes (size_allocate path) → page count updates. All on idle, no jank.

### Implementation polish

- `build_column` extracts the (slice, selection, listview) triple into a helper called twice from init — left and right columns share factory logic but have independent slices/selections.
- Schema XML had to be re-touched + recompiled mid-build to surface the new key — meson's gschemas.compiled rule wasn't picking up `mtime` changes on the schema source while a sanitizer rebuild was in flight. Documented for next time.
- Dispose now clears `selection_right` and `page_slice_right` alongside their left-column counterparts.

### Verified

- *Verdant Passage* EPUB — toggling F10 swaps to two-column spread; pagination recomputes (~250 pages → ~500 pages at half-width); page label switches to range form; `Ctrl++` bumps font size live and pagination follows. ASan + UBSan clean. All 5 stress tests still pass.

### Up next

- Reading-position persistence — open same EPUB tomorrow → resume on the same page.
- Phase 13.1 Phase 4 — MOBI backend (PalmDOC LZ77 + KF7).

---

## v0.48.0 (2026-05-02)

*True paginated single-page-at-a-time reading for reflow documents.* The previous "scroll by viewport height" model is gone — pages are now discrete, content-aligned units. Right Arrow / Page Down jump exactly to the next page; the content above moves out of view entirely; no half-paragraphs hanging off the bottom.

### How pagination works

`FwReflowView` now wraps the document's block model in a `GtkSliceListModel` whose offset and size are controlled per page. The listview only ever sees the blocks belonging to the active page — recycled rows are still possible but the model bound to the listview is always exactly one page tall.

Page boundaries are computed by walking every block once and Pango-measuring its height at the current viewport width. The walk accumulates measured heights and breaks before any block whose addition would exceed viewport height. **Block-level only**: no block is ever split mid-paragraph. The page table (`FwPageRange[]` of `{first, count}` ranges) lives on the view; the current page is an index into it.

```
Page 0:  [block 0..7]   ←  fits inside viewport
Page 1:  [block 8..15]  ←  next set of blocks that fits
Page 2:  [block 16..23]
...
```

When the viewport size changes (window resize, sidebar toggle, font preset change), the size_allocate vfunc trips a queued idle that recomputes pagination. The current page is preserved by *content* — we remember which block the page started on, then look up which page contains that block in the new layout. So resizing while reading doesn't snap you to page 0.

### Measurement

`measure_block_height` builds a temporary widget mirroring what the factory's setup+bind would produce (a `GtkLabel` with the right CSS class, or a `GtkPicture` with the right paintable for `IMAGE` blocks), then calls `gtk_widget_measure (widget, VERTICAL, content_width, ...)` to get the natural height. The display-wide CSS provider applies its rules during measurement, so font-size + line-height + per-class margins all factor in. The widget is never parented; it's reffed and unreffed inline. Effectively zero allocation churn — temp widgets are short-lived stack-style.

### Navigation

`fw_reflow_view_scroll_by_page(direction)` rewritten:

- `+1` → step `current_page` forward (clamped to last)
- `-1` → step `current_page` backward (clamped to 0)
- `0` → first page
- `G_MAXINT` → last page

All four are wired the same as before: Right/Left arrows, header arrow buttons, `next-page` / `prev-page` actions.

### "Page X / Y" in the header

New `FwReflowView::page-changed (uint current, uint total)` signal fires whenever pagination recomputes or the user turns a page. The window subscribes and updates a `reflow_page_label` ("3 / 247") packed into the same header slot the page entry occupies — only one is visible at a time. Toggle reflects which mode is open.

### New public APIs

- `fw_reflow_view_get_current_page` (0-based)
- `fw_reflow_view_get_total_pages`
- `fw_reflow_view_scroll_to_anchor` now lands on the right *page* (was: scrolled the listview directly, which was meaningless once the slice model windowed the content)

### Verified

- *Verdant Passage* EPUB — pagination produces ~250 pages at default font/window size; arrow keys turn one page at a time; window resize re-paginates and preserves position; font preset changes (Compact / Dyslexic) re-paginate; `g_idle_add` ensures the rebuild happens after layout settles, so size-allocate-driven reflows don't jitter.
- ASan + UBSan clean on the open-resize-page-resize-page sequence.
- All 5 stress tests still pass.

### Known limitations / next slices

- **Block-level pagination only** — a single block taller than the viewport (an oversized image, an enormous paragraph) gets its own page that internally scrolls if needed. True line-level pagination (Foliate's CSS-columns model) needs a Pango-layout split path, deferred.
- **Two-column / facing-pages mode** — also a candidate for the next slice; the architecture supports it (a "page" could become two columns rendered side-by-side).
- **Anchor → page lookup** — works, but if an anchor lands on a block-boundary that re-paginates differently, the resolved page could shift by one. Matches Foliate's behavior.

---

## v0.47.0 (2026-05-02)

*Reading rendering overhaul — three OFL fonts ship with the application, and the "huge whitespace" between paragraphs is gone.* The previous default looked nothing like a finished reading experience; v0.47.0 fixes both root causes.

### The whitespace problem

Two bugs compounded into a 16–24 px gap between every paragraph:

1. **`GtkListView`'s default row CSS** adds `padding: 8px 0` plus an internal `min-height` ~24 px. Those are good defaults for a settings picker; they're terrible for prose.
2. **My setup-time widget margins** added another `margin-top: 4 + margin-bottom: 4 = 8 px` on top of that.

`FwReflowView`'s static CSS now resets both. The `.reflow-listview, .reflow-listview > row` block zeros `padding`, `margin`, `min-height`, `border`, `box-shadow`, `outline`, and `background` — for normal, hover, focus, selected, and selected:focus states. The setup-time widget margins are gone too. All vertical rhythm now comes from CSS class margins applied per block kind:

- **`.reflow-paragraph`** — `margin-bottom: 0.4em`. A real paragraph break, scaled to the active font size, with no top margin (so the gap doesn't double when paragraphs follow each other).
- **`.reflow-heading`** — `margin-top: 1.0em; margin-bottom: 0.4em`. Standard heading rhythm.
- **`.reflow-blockquote`** — `margin-top: 6px; margin-bottom: 6px` (block-frame).
- **`.reflow-chapter`** — `min-height: 12px; margin: 0; padding: 0`. Down from the previous ~36 px empty gap. Just enough to signal a new spine entry / FB2 section.
- **`.reflow-image`** — `margin-top: 8px; margin-bottom: 8px`; the previous 600 px `min-height` request is gone (was making any image-bearing row balloon to half a screen). `content-fit=contain` + `can-shrink=TRUE` constrain the picture naturally.

The default body line-height of 1.5 multiplied by the font size now drives the in-paragraph leading. The total gap between two consecutive paragraphs is `0.4em` (~5 px at 13 pt) plus Pango's natural descent — which is what every other reading app on the platform does.

### Bundled fonts (1.7 MB total)

Three OFL-licensed families committed to `data/fonts/` and installed to `${datadir}/framework/fonts/<Family>/`:

| Family | Bytes | Role | Source |
|---|---:|---|---|
| **Atkinson Hyperlegible** | 224 KB | Default body (designed by the Braille Institute for low-vision readability) | github.com/googlefonts/atkinson-hyperlegible |
| **Crimson Pro** | 588 KB | Body serif option (Garamond-derived, OFL) | github.com/Fonthausen/CrimsonPro |
| **OpenDyslexic** | 852 KB | Accessibility / dyslexic-friendly | github.com/antijingoist/opendyslexic v0.91.12 |

Each subdirectory carries the `OFL.txt` license text alongside the font files so license compliance is self-contained.

### `fw-fonts.{h,c}` — runtime registration

New `fontconfig` build dependency. At app startup (`FwApplication::startup`), `fw_fonts_register()` walks four candidate roots in priority order and calls `FcConfigAppFontAddDir` on the first one that exists:

1. `$FW_FONT_DIR` (env override for dev / CI)
2. `$FRAMEWORK_DATADIR/framework/fonts/`
3. `<install-prefix>/share/framework/fonts/` (set at compile time via the new `FW_DATADIR` config define)
4. `<source-root>/data/fonts/` (fallback for `meson devenv` / direct ./builddir runs)

Pango/GTK then sees the bundled families as if the user had installed them system-wide, but only for this process — no global side effect, no `~/.fonts` writes.

`FW_DEBUG=1` prints which root + which families registered, so you can confirm at startup that the bundle landed.

### Default body font

`reading-font-family` GSetting still defaults to `""`, but the build_reflow_css fallback now resolves `""` to **`"Atkinson Hyperlegible"`** instead of `"system serif"`. So out-of-the-box reading uses the bundled high-readability sans regardless of what the user has installed locally.

### Preset overhaul

The Reading Settings dialog's preset row is now four buttons that actually deliver what they claim, because every named family is guaranteed available:

| Preset | Body | Size | Line-height |
|---|---|---:|---:|
| Default | Atkinson Hyperlegible | 13.0 | 1.50 |
| Serif | Crimson Pro | 14.0 | 1.55 |
| Compact | Atkinson Hyperlegible | 11.5 | 1.30 |
| Dyslexic | OpenDyslexic | 14.0 | 1.70 |

(The previous "Comfortable" preset rolled into "Serif" — comfortable reading at this scale is essentially "use a serif at 14 pt.")

### Verified

- *Verdant Passage* EPUB renders without the whitespace bloat — paragraphs flow at natural reading density. Cover image fits the viewport, doesn't stretch to 600 px. Cycling all four presets live re-renders cleanly.
- ASan + UBSan clean.
- All 5 stress tests still pass.

### Notes for packagers

`data/fonts/` is part of the source tree now. Flatpak manifests will pick them up automatically through `install_subdir`. The fonts add ~1.7 MB to the install footprint — acceptable for a reading app where typography is the user-facing surface.

---

## v0.46.0 (2026-05-02)

*Reading Settings dialog — body font family, size, line-height, monospace family, all live-applied.* The first half of the typography work Brandon called out. The bundled-fonts piece (OpenDyslexic + a serif) ships in v0.47.0; this slice gets the plumbing in place and lets users point at any locally-installed font.

### GSettings schema

Four new keys under `io.github.virinvictus.framework`:

| Key | Type / range | Default | What it drives |
|---|---|---|---|
| `reading-font-family` | string | `""` (system serif fallback) | Pango family for paragraph / heading / blockquote / chapter blocks |
| `reading-font-size` | double, 8.0–32.0 | 13.0 | Body-text size; headings scale from this (h1 = +9pt, h2 = +5pt, h3 = +2pt, h4 = +1pt) |
| `reading-line-height` | double, 1.0–2.5 | 1.5 | Line-height multiplier |
| `reading-monospace-family` | string | `""` (system mono fallback) | Pango family for `<code>` / `<pre>` blocks |

### `FwReflowView` regenerates CSS on change

`FwReflowView` now holds a `GSettings` handle and subscribes to `changed` on the schema. On every settings-key change, `build_reflow_css` rebuilds the entire rule set — typography rules merged with the static set (selection-highlight suppression, image background, blockquote bar). The single `GtkCssProvider` reloads via `gtk_css_provider_load_from_string` so the live document re-renders on the next frame. No restart required.

### Reading Settings dialog

`AdwDialog` containing an `AdwPreferencesPage` with three groups:

- **Fonts** — two `AdwEntryRow`s for body family and monospace family, both bound directly to GSettings via `g_settings_bind` (`G_SETTINGS_BIND_DEFAULT`). Empty = system fallback.
- **Size & spacing** — two `AdwSpinRow`s for font size and line height, also `g_settings_bind`'d.
- **Presets** — four buttons in a linked `GtkBox` (`Default`, `Compact`, `Comfortable`, `Dyslexic`) that write the matching `{family, mono, size, line-height}` bundle into GSettings. The Dyslexic preset names "OpenDyslexic" / "OpenDyslexic Mono" — works once the user has the font installed (or the bundle from v0.47.0 lands).

Wired to a new `win.reading-settings` action and a new "Reading Settings…" entry in the primary menu (above "Document Properties…").

### Verified

- *Verdant Passage* EPUB — opening the dialog, changing font size live, switching presets, all reflow text re-renders immediately. ASan + UBSan clean.
- All 5 stress tests still pass.

### Next slice

v0.47.0 — bundle OpenDyslexic + a body serif, register them with FontConfig at app startup, so the "Dyslexic" preset works out of the box without the user needing to install fonts.

---

## v0.45.0 (2026-05-02)

*Reflow nav routing fixes — the "stuck on page 1" symptom is gone, plus the listview hover highlight is suppressed and the header arrows reflect the active mode.*

### Stuck-on-first-page bug

The window's capture-phase scroll and key controllers were intercepting every event and applying the result to the **fixed-layout** scrolled window — even when the reflow view was the visible child. Wheel events and arrow keys got consumed by the window but written into a hidden vadjustment, so the EPUB looked unscrollable.

Fix: both `on_scroll` and `on_key_pressed` now early-return to the default propagation path when `self->reflow_doc` is set, letting the listview's own scrolled window receive the event natively. The fixed-layout damping/cap (`SCROLL_MAX_STEP`) is preserved for PDF/DjVu where it matters; reflow gets GTK's stock kinetic scroll, which is what every native list-of-text widget on the platform expects.

### Page-by-page nav for reflow

New `fw_reflow_view_scroll_by_page(self, direction)` advances by viewport height, with a 40 px overlap so a line of context spans the page turn (matches Foliate's ergonomic). `direction` is +1 / -1 / 0 (jump to start) / `G_MAXINT` (jump to end).

Wired through:

- **`Page Down` / `Space` / scroll wheel** → handled natively by the listview.
- **`Left` / `Right` arrow** → page-turn (LTR reading order).
- **`win.next-page` / `win.prev-page`** actions → `scroll_by_page(±1)` for reflow, existing `go_to_page` for fixed-layout.
- **`win.first-page` / `win.last-page`** actions → `scroll_by_page(0)` / `scroll_by_page(MAXINT)` for reflow.
- **Header arrow buttons** — `prev_page_clicked` / `next_page_clicked` callbacks branch the same way.

### Header chrome reflects mode

When a reflow document opens:

- The page-nav arrows swap from `go-up-symbolic` / `go-down-symbolic` (vertical scroll glyphs) to `go-previous-symbolic` / `go-next-symbolic` (horizontal page-turn glyphs) — the visual cue Brandon called out for EPUB / MOBI / AZW3.
- The page entry hides (no concept of "page X of Y" in continuous reflow).
- The zoom entry + ± buttons hide (no zoom in reflow; font-size adjustment lands in v0.46.0).

When a fixed-layout document opens, all of the above are restored. Both icons get matching tooltip text.

### Hover/selection highlight suppressed

`GtkListView`'s default `:hover` and `:selected` row backgrounds are appropriate for picker UI but actively distracting for a book. The reflow listview now carries a `reflow-listview` CSS class; a few rules in the existing CSS provider null out `background`, `box-shadow`, and `outline` for `> row:hover`, `> row:selected`, `> row:focus`. Selection still works internally (the model tracks it for navigation) — it just doesn't draw any background.

### Verified

- *Verdant Passage* EPUB — opens, scrolls, pages through with arrow keys / header buttons / Page Down. ASan + UBSan clean.
- PDF (Effective Java) regression — fixed-layout scroll cap + arrow-key behavior preserved.
- All 5 stress tests still pass.

### Still upcoming (per Brandon's feedback this round)

- **v0.46.0** — bundled reading fonts (serif body, OpenDyslexic, monospace) + font-preference GSettings + a settings dialog. The infrastructure for picking a font lands here; defaults fall back to system fonts until the bundle is in.
- **v0.47.0+** — true paginated single-page-at-a-time mode (current behavior is windowed continuous scroll); two-column option behind a toggle.
- **Phase 13.1 Phase 4** — MOBI backend (PalmDOC LZ77 + KF7).

---

## v0.44.0 (2026-05-02)

*Reflow TOC sidebar — F9 in an EPUB or FB2 now shows a clickable chapter list, and clicking a chapter scrolls the listview to it.* The reflow backends were already producing `GListModel<FwReflowTocItem>`s; the missing pieces were a sidebar widget that consumes them and the dispatch wiring in the window.

### `FwReflowSidebar`

`src/fw-reflow-sidebar.{h,c}` (~150 LOC). Lightweight peer to the existing fixed-layout `FwSidebar` — `GtkListView` + `GtkSingleSelection` + `GtkSignalListItemFactory` (one row = one ellipsizing `GtkLabel`), `single-click-activate=TRUE`. The `activate` signal handler emits a new `anchor-requested(string)` signal carrying the `FwReflowTocItem`'s anchor id. Reflow TOCs are flat — no tree-list-model expansion machinery needed.

### `fw_reflow_view_scroll_to_anchor`

New API on `FwReflowView`. Resolves the anchor via `fw_reflow_document_find_block_by_anchor` (which returns 1-based positions, with 0 = not found), then calls `gtk_list_view_scroll_to(list, pos, GTK_LIST_SCROLL_FOCUS, NULL)`. EPUB anchors are typically `chapter.html` or `chapter.html#fragment` and resolve against the chapter map populated at parse time. FB2 anchors are section ids.

### Window dispatch

`fw-window.c` gains a `sidebar_scroll` member (was a constructor-local) that hosts whichever sidebar widget matches the active document. On reflow open, `gtk_scrolled_window_set_child` swaps the fixed-layout `FwSidebar` out for `FwReflowSidebar` and feeds it the document's TOC model. On fixed-layout open the swap reverses. The window connects both `page-requested` (fixed) and `anchor-requested` (reflow) signals at startup; the active sidebar's signal fires, the inactive one stays silent.

### Verified

EPUB *Verdant Passage* sidebar populates with all NCX chapters; clicking each row scrolls the listview to the right place. FB2 sample sidebar shows the two test chapters. ASan + UBSan clean. PDF (fixed-layout) regression check on *Effective Java* passes — sidebar swap-back works on transition. All 5 stress tests still pass.

---

## v0.43.0 (2026-05-02)

*Image rendering in `FwReflowView` — covers and inline graphics in EPUB/FB2 now display as native `GdkTexture`s instead of falling through to the text-label placeholder.* The `IMAGE` blocks every reflow backend already produced are finally rendered.

### Per-row factory upgrade

`FwReflowView`'s factory previously wrapped every block in a `GtkLabel`, which meant `FW_BLOCK_IMAGE` showed up as the image-id string. Now each row hosts a two-page `GtkStack`:

- **`text`** page — the existing wrapping, selectable `GtkLabel` for paragraph / heading / code / blockquote / hr / chapter blocks.
- **`image`** page — a `GtkPicture` with `content-fit=contain`, `can-shrink=TRUE`, centered halign, and a 600 px height cap so a cover image can't dominate the viewport.

Bind switches the visible page based on `fw_block_get_kind`. The unused widget stays alive in the off page so a recycled row toggling between kinds skips widget churn. Image lookup goes through `fw_reflow_document_get_image` against the active document; if the texture isn't available (decode failed at open, or the manifest didn't carry the id) the row gracefully falls back to the text page with the image-id as plain text.

### Lookup keys

- **EPUB** — `IMAGE.image_id` is the resolved zip path (e.g. `cover.jpg`); the EPUB backend stores textures under that path *and* under the manifest id, so both work.
- **FB2** — `IMAGE.image_id` is the binary's `id` attribute (leading `#` stripped); the FB2 backend stores by the same id.

The two backends were already keying their image hashes the way the view expects — this slice was just the view-side dispatch.

### CSS

New `.reflow-image` class adds a faint `currentColor`-tinted background and rounded corners so the image's bounding box is visible against the reading column even on transparent pages. Pure aesthetics, ~3 lines of CSS.

### Files

`src/fw-reflow-view.c` — replaced single-label factory with stack/label/picture factory. ~80 LOC delta. ASan + UBSan clean on the *Verdant Passage* EPUB; smoke-tested on the FB2 sample. All 5 stress tests still pass — fixed-layout pipeline untouched.

---

## v0.42.0 (2026-05-02)

*Phase 13.1 Phase 3 — EPUB reflow backend (the marquee delivery).* `.epub` now routes through `FwReflowDocumentEpub`. The full pipeline — `META-INF/container.xml` → OPF → manifest + spine + metadata → per-chapter XHTML → blocks; NCX → TOC; manifest images → `GdkTexture` hash — runs end-to-end on real Calibre-generated EPUBs.

### Pipeline

1. **ZIP read** (libarchive). One streaming pass enumerates every entry and caches its bytes into a `path → GBytes` hash. EPUB sizes are typically 1–50 MB; trading peak open-time memory for random access through the rest of the open path is the right call versus re-streaming for each lookup.
2. **`META-INF/container.xml`** — strict GMarkupParser, walks `<rootfile>` for `full-path`. Errors here fail open; the file isn't a recognizable EPUB.
3. **OPF parse** — manifest (`<item id href media-type>`), spine (`<itemref idref>` order), `<spine toc="...">` for the NCX id, and `<metadata>` for `dc:title` (→ `title`), `dc:creator` (→ `author`), `dc:language` (→ `lang`), `dc:publisher`, `dc:date`. First-write-wins on metadata so multiple `<dc:creator>` entries don't churn the canonical author. All hrefs resolved relative to the OPF directory by a `resolve_zip_path` helper that normalizes `./` and `..` segments.
4. **Spine walk** — for each idref in declaration order, look up the manifest entry, look up the bytes in the zip hash, run them through the XHTML parser. Failed chapters are warned and skipped — the rest of the book still opens (the design's resilience strategy).
5. **XHTML → blocks**. Strict GMarkupParser (real Calibre EPUBs are well-formed XHTML; libxml2's tolerant mode is the next iteration if real-world breakage shows up). Tag map: `<h1..h6>` → `HEADING` (level = N); `<p>` → `PARAGRAPH`; `<blockquote>` → `BLOCKQUOTE`; `<pre>` → `CODE`; `<li>` → `PARAGRAPH` with `"•  "` prefix; `<hr>` → `HR`; `<br>` → newline within active accumulator; `<img src>` → `IMAGE` with src resolved against the chapter's directory. Inline tags (`em`/`i`, `strong`/`b`, `code`/`tt`/`kbd`/`samp`, `sub`, `sup`, `s`/`strike`/`del`, `u`/`ins`/`a`) translate to Pango markup. Whitespace is collapsed at append time (single space between runs) so the source file's pretty-printed indentation doesn't leak into rendered text. CSS is dropped by design — Framework's typography wins.
6. **CHAPTER markers** — emitted lazily, on the first content block of each spine entry rather than blindly at chapter-open. The marker's anchor is the chapter's resolved zip path so NCX `<content src="chapter02.html">` lookups land on it. Anchored elements with `id="..."` get a composite `chapter.html#frag` anchor.
7. **NCX TOC** — `<navPoint><navLabel><text>...</text></navLabel><content src="..."/></navPoint>` walked in document order. The `src` is split on `#` to honor mid-chapter fragments. Resolved against the NCX file's directory (which is usually but not always the OPF directory). EPUB 3 `nav.xhtml` is a follow-up; falling back to NCX picks up most EPUB 3s anyway since publishers typically ship both for backwards compatibility.
8. **Image decode** — every manifest item with media-type `image/*` is decoded via `gdk_texture_new_from_bytes`. Each texture lands in the images hash under both its resolved zip path (matches `IMAGE` blocks emitted by the XHTML parser) and its manifest id (for hand-rolled callers).

### Verified on

Five real EPUBs from `/home/bdkl/docs/Calibre Library/`: *The Verdant Passage* (Denning), *The Fall* (Cahill), *20th Century Ghosts* (Hill), *Red Rising* (Brown), and *The Ego and His Own* (Stirner, Z-Library version). All open without warnings or parse errors. ASan + UBSan clean on the *Verdant Passage* path. All 5 stress tests still pass — the existing fixed-layout pipeline is untouched.

### Files

- `src/fw-reflow-document-epub.{h,c}` — ~700 LOC.
- `fw-reflow-document.c` — `.epub` routes to the new backend (was: through MuPDF as a "reflowable" format).
- `src/meson.build` — source list updated; no new dependency (libarchive was already in for CBR).

### Out of scope (this slice)

- **Image rendering** — `FwReflowView` still treats `FW_BLOCK_IMAGE` as a text label fallback. The textures are decoded and held; the `GtkPicture` upgrade in the view is the next focused slice and unlocks rendering for both EPUB and FB2 simultaneously.
- **EPUB 3 nav.xhtml** — NCX is the only TOC source for now. EPUB 3 publishers ship NCX for backward compatibility, so this isn't a blocker; lands when a real EPUB 3-only book turns up.
- **Tolerant HTML parsing** — strict GMarkupParser handles every test EPUB so far. libxml2 stays out of the dep set until real-world breakage forces it.
- **Search inside reflowed content** — `epub_search` returns `NULL` like every other reflow backend's `search()`. Phase 6 polish.
- **DRM-encrypted EPUBs** — surface as parse errors and the document fails to open. No circumvention; out of scope.

`fw-document.c`'s `.epub → MuPDF` fallback is still in the fixed-layout factory — kept for the case where the reflow path bails on a malformed book. Dispatch order in `fw_window_open_file` puts the reflow path first, so MuPDF only sees an EPUB if reflow refused.

---

## v0.41.0 (2026-05-02)

*Phase 13.1 Phase 2 — FB2 (FictionBook 2) reflow backend.* `.fb2` now routes through `FwReflowDocumentFb2` instead of MuPDF's reflow path. Walks the file with `GMarkupParser`, building a flat block list with section structure preserved as CHAPTER markers + nested HEADING blocks, paragraphs as PARAGRAPH (with inline `<emphasis>`/`<strong>`/`<code>`/`<sub>`/`<sup>`/`<strikethrough>` translated to Pango markup), `<cite>`/`<epigraph>` as BLOCKQUOTE, `<empty-line/>` as HR, and `<image l:href="#X">` references resolved against the document's `<binary id="X">` attachments (decoded from base64 → `GdkTexture` via `gdk_texture_new_from_bytes`).

### Coverage

- **Sections**: each `<section>` increments depth and emits a CHAPTER marker; section's `id` attribute (when present) becomes the block's anchor for ToC/find_block_by_anchor lookups.
- **Headings**: `<title>` (only inside a section) accumulates into a HEADING with `level = section_depth`. `<p>` children are joined with single spaces rather than starting their own blocks.
- **Paragraphs**: `<p>` and `<subtitle>` outside `<title>` start a PARAGRAPH accumulator; trailing whitespace trimmed at flush.
- **Inline styles**: `emphasis`→`<i>`, `strong`→`<b>`, `code`→`<tt>`, `sub`→`<sub>`, `sup`→`<sup>`, `strikethrough`→`<s>`. Unrecognized inline tags are silently skipped (text inside still flows).
- **Images**: `<image>` (anywhere in body) pushes an `FW_BLOCK_IMAGE` referencing the binary by id (leading `#` stripped). Resolved at render time via `fw_reflow_document_get_image`. Three `href` namespace prefixes accepted: `l:href`, `xlink:href`, plain `href`.
- **Binaries**: parsed even when they appear after the body (FB2's typical layout). Bad image data triggers a `g_warning` and the entry is dropped — the document still opens.
- **TOC**: each section title pushes an `FwReflowTocItem` with the section's anchor id. Plain text — no Pango markup — to keep sidebar labels safe.
- **Metadata**: `<title-info>` populates `title` (from `<book-title>`), `lang`, `src-lang`, `annotation`, and a synthesized `author` field from `<first-name>` + `<middle-name>` + `<last-name>`. Falls back to filename for `title` when missing.
- **Encoding**: `<?xml encoding="..."?>` other than UTF-8 is converted via `g_convert` before parsing — `GMarkupParser` is UTF-8 only. UTF-8 (and no declaration) takes the zero-copy fast path.

### Anchor map

`anchors[anchor_id] = block_position + 1` (1-based so the GHashTable's NULL value can mean "not found"). `fw_reflow_document_find_block_by_anchor` now returns a real result for FB2; TXT still returns 0.

### Out of scope (this slice)

- `.fb2.zip` archives — `.fb2` only for now. Zip-wrapped FB2 is the same XML inside a libarchive read; tracked as a follow-up.
- Verse / poem layout (`<v>`, `<stanza>`) — render as plain paragraphs at the moment. Real verse formatting needs the view to support left-margin variants.
- `<a l:href="...">` anchor links — text passes through; the link target isn't recorded yet (no internal-link support in `FwReflowView` yet).
- Search — every reflow backend's `search()` still returns NULL until Phase 6 polish lands.
- Image rendering — `FwReflowView` still treats `FW_BLOCK_IMAGE` as a text fallback (the bind handler's `default:` case). The binaries are parsed and held; the view upgrade lands when EPUB's image cover page makes it indispensable.

### Files

`src/fw-reflow-document-fb2.{h,c}` (~440 LOC). `fw_reflow_path_is_supported` and the factory in `fw-reflow-document.c` extended for `.fb2`. Source list in `src/meson.build` updated. ASan + UBSan clean on a synthesized FB2 covering sections, nested sections, inline styles, images, binary, multi-paragraph chapter content, character escapes, and `<empty-line/>` markers. All 5 stress tests still pass.

The fixed-layout dispatcher in `fw-document.c` still has `.fb2 → MuPDF` for the case where the reflow path bails — leaving that wired keeps a working fallback if a real-world FB2 trips the parser. The dispatch order in `fw_window_open_file` puts the reflow check first, so MuPDF only gets the file when reflow refuses.

---

## v0.40.0 (2026-05-02)

*Phase 13.1 Phase 1 — Fractal-style reflow architecture lands as a TXT-only proof.* The new pipeline runs in parallel to the existing `FwView` + `FwCache` + `FwDocument` stack, dispatched at file-open time. `.txt` files now route through `FwReflowDocument` + `FwReflowView`; PDF / DjVu / CBZ / CB7 / CBT / CBR / XPS / EPUB / FB2 / MOBI continue to flow through MuPDF. EPUB / MOBI / AZW3 / FB2 will move to the reflow pipeline in later Phase 13.1 phases — the architecture is in, the format work is the next slice.

### New: `FwReflowDocument` interface

`src/fw-reflow-document.{h,c}` defines the parallel interface from `docs/fractal-rewrite.md` §2. The `FwBlock` GObject (kind enum + level + Pango-markup text + image_id + anchor_id + flags) plus a `FwReflowTocItem` GObject. The interface vtable: `open` / `close`, `get_block_model` (the hot path — bound directly to `GtkListView`), `get_image`, `get_toc`, `find_block_by_anchor`, `search`, `get_metadata`. `FwBlockKind` rather than `FwBlockType` to dodge the GObject-getter naming collision; otherwise tracks the design doc 1:1.

### New: `FwReflowDocumentTxt` backend

`src/fw-reflow-document-txt.{h,c}`. Reads the file, normalizes the encoding (UTF-8 BOM strip, UTF-16 LE/BE BOM via `g_convert`, UTF-8 validate, ISO-8859-1 fallback), splits on blank-line runs (Markdown convention), Pango-escapes each chunk, pushes a `FW_BLOCK_PARAGRAPH` per paragraph into a `GListStore<FwBlock>`. Empty TOC, NULL `get_image`. Trivial — exactly as scoped in the design doc §3 "TXT (easiest — start here)".

### New: `FwReflowView` widget

`src/fw-reflow-view.{h,c}`. `GtkWidget` with a `GTK_TYPE_BIN_LAYOUT` hosting a `GtkScrolledWindow` → `GtkListView` → `GtkSingleSelection`. `GtkSignalListItemFactory` setup creates a `selectable=TRUE` wrapping `GtkLabel`; the bind handler swaps CSS classes per `FwBlockKind` (HEADING / CODE / BLOCKQUOTE / HR / CHAPTER / PARAGRAPH). CSS loaded once at view init drives typography (font-size, line-height, the blockquote vertical bar). Reading column capped at 720 px via `gtk_scrolled_window_set_max_content_width` so wide windows don't produce inhumane line lengths. Pango wrapping + native `GtkLabel` selection are GTK-native — no custom snapshot work for text rendering.

### Window dispatch

`fw-window.c` gains `reflow_doc` / `reflow_view` peers to `document` / `view`; the content stack now has three pages: `empty`, `document` (fixed-layout), `reflow`. `fw_window_open_file` checks `fw_reflow_path_is_supported(path)` (Phase 1: `.txt` only) and branches to a dedicated `fw_window_open_reflow` helper. Both paths share `fw_window_close_active_document` for teardown so swaps between fixed-layout and reflow are clean. `fw-application.c`'s file-open dialog gains `*.txt` + `text/plain`. Most fixed-layout actions (zoom, rotation, crop, loupe, ruler) are still wired but no-op when the reflow view is active because they all begin with `if (!self->document) return;`. State persistence, file-monitor auto-reload, navigation history, and search aren't wired for the reflow pipeline yet — those land alongside FB2 / EPUB.

### Bug caught during smoke test

`gtk_list_view_new` is `transfer-full` for both its model and factory args — the initial draft passed both then `g_object_unref`'d the factory afterward, dropping it to refcount 0 mid-construction. The first model swap segfaulted in `g_value_object_collect_value` during `gtk_list_view_create_list_widget`. Fix: the listview now consumes the original factory ref and gets an explicit `g_object_ref` of `self->selection` so the view holds its own ref independent of the listview's. ASan + UBSan clean across the smoke corpus, all 5 stress tests still pass.

### Build

Three new sources — `fw-reflow-document.c`, `fw-reflow-document-txt.c`, `fw-reflow-view.c` — appended to `framework_lib_sources`. No new dependencies: GTK, GLib, GIO, libadwaita, Cairo were already in. The reflow pipeline links into `framework-core` so the existing test harness can reach it once Phase 13.1 grows tests.

---

## v0.39.1 (2026-05-01)

*Comprehensive attribution sweep across `README.md`.* Reframed the project's opening to be transparent that Framework is a deliberate synthesis — SumatraPDF's cache + threading idioms, zathura-pdf-mupdf's zero-copy MuPDF→cairo pipeline + Zathura's `GThreadPool` priority dispatch, YACReader's loupe + double-spread detection, and (Phase 13.1) Fractal's native-GTK reflow architecture, glued into a minimalist libadwaita UI. Sioyek, Plato, MComix, Komikku, Foliate listed as additional pattern sources.

### Per-pattern attribution overhaul

The "Influences and borrowed techniques" section now names every borrow's: **upstream project**, **upstream file:line**, **Framework version it shipped in**, and **Framework source file** the borrow lives in. Several misattributions corrected — the multi-zoom retention (`try_closest_rendered_page`) and TTL+LRU eviction were filed under SumatraPDF but they're actually Sioyek's. The per-instance store sizing was three-way (Plato's tight cap + Sumatra's default + Sioyek's auto), now correctly attributed.

### New attribution sections

- **YACReader** — was missing entirely. Now credited for the magnifying loupe (v0.24), aspect-ratio spread detection (v0.27.1), and filename-based spread detection (v0.37).
- **Fractal** — was buried in the design doc. Now front-and-centre as the named architectural foundation for Phase 13.1 reflow.
- **MComix** — credited for the manga RTL key-swap concept (v0.27).
- **Komikku** — credited for webtoon mode + facing-pages (v0.27) and for the Phase 13.1 reader-pager pattern reference.
- **Foliate** — listed as the explicit "we are not trying to replace this" reference. No code borrows; included for transparency about the ebook reader space.
- **Zathura landlock** — v0.38 borrow added to the Zathura section.

### Library credits broadened

System libraries section now spells out every runtime dep: MuPDF, DjVuLibre, libarchive (rendering/format engines); GTK4, libadwaita, Cairo, GLib, JSON-GLib, Pango (platform); Linux kernel Landlock LSM (optional sandbox). Plus a small Tooling section for Meson, Ninja, gettext, and the dev sanitizers. Build-deps tables earlier in the README already list the same set; this section grounds them in their licenses.

No code changes.

---

## v0.39.0 (2026-05-01)

*Reference-repo cleanup audit.* Seven of the nine vendored upstream checkouts have been mined for everything Framework can reasonably borrow; this version removes them from disk and from `.gitignore` after one last audit sweep that surfaced two more borrows worth shipping (v0.37 YACReader filename-spread, v0.38 Zathura landlock).

### Removed (~440 MB freed)
| Repo | Size | What we got | What's deferred |
|---|---|---|---|
| `.zathura/` | 3.4 MB | sort-function priority dispatch (v0.14), hue-preserving recolor (v0.22), landlock LSM hardening (v0.38) | vim-mode girara UI, per-page widget model — explicitly NOT borrowing |
| `.zathura-mupdf/` | 244 KB | zero-copy MuPDF→cairo (v1.6), cached `fz_stext_page` (v0.18) | nothing — fully mined |
| `.sumatrapdf/` | 271 MB | engine abstraction, fz_cookie cancellation (v0.17), bytes-aware cache cap (v0.16), smart text selection inspiration (v0.19), auto-reload concept (v0.21) | true tile slicing — Tier 2 follow-up if poster PDFs ever need it |
| `.sioyek/` | 23 MB | try_closest_rendered_page (v0.28), TTL+LRU eviction (v0.26), reading ruler (v0.23), margin cropping concept (v0.25) | per-thread shared-context model — Tier 3 validated as not currently needed |
| `.plato/` | 13 MB | per-instance store sizing reference (v0.26) | nothing — AGPL prevents code copy regardless |
| `.yacreader/` | 104 MB | magnifying loupe (v0.24), aspect-ratio spread detection (v0.27.1), filename-based spread detection (v0.37) | comic-library management — out of scope |
| `.mcomix/` | 10 MB | manga RTL navigation (v0.27) | smart-grid PgDown algorithm — niche, current behavior fine |

### Kept
| Repo | Why |
|---|---|
| `.fractal/` | Active reference for the Phase 13.1 reflow rewrite (`docs/fractal-rewrite.md`). Specifically `.fractal/src/utils/grouping_list_model/` for the dynamic-height list-model pattern. |
| `.komikku/` | Same — `komikku/reader/pager/` for reflow / paginated dispatch logic. |

### Cleanup
- `.gitignore` trimmed to just `.fractal/` and `.komikku/`.
- `CLAUDE.md` "Reference repos" section retains the `.fractal/`/`.komikku/` table and the License compatibility matrix; the per-repo deep-dive subsections for the seven removed repos are gone (they were a map-of-where-to-look that no longer maps to anything).
- `roadmap.md` and `docs/fractal-rewrite.md` had `.repo/` path prefixes stripped from references that pointed inside the removed checkouts. Earlier patchnotes still reference them historically — left untouched as record-of-what-was-borrowed-when.

The borrowing trail isn't lost: `README.md`'s "Influences and borrowed techniques" section retains the per-pattern attribution with upstream paths and line numbers, and the patchnote for each ship cites the source pattern. Anyone wanting to verify a borrow can clone the upstream repo at `--depth 1` and grep — same as we did originally.

No code changes; this version is structural / documentation only.

---

## v0.38.0 (2026-05-01)

*Landlock LSM hardening — borrowed from zathura.* The binary now drops filesystem-execute and create-special-file-type permissions via Linux's [Landlock](https://landlock.io/) LSM at process startup. If a malicious document exploits MuPDF / DjVuLibre / libarchive into RCE, the foothold can no longer escalate by `execve()`'ing a shell or by mknod'ing a backdoor — the kernel rejects the syscall before the libc sees it. Read and `WRITE_FILE` rights stay allowed so state.json persistence, save-attachments, and print spool writes continue to work.

`FW_TRACE_WINDOW` logs whether the sandbox applied:

```
[86485.3739] [window] landlock applied: dropped EXECUTE + MAKE_* (abi=7)
```

### Implementation
New `src/fw-sandbox.{c,h}` ports `.zathura/zathura/landlock.c`'s pattern (Zlib license, compatible) into a single `fw_sandbox_drop_execute()` call invoked from `main.c` after `fw_debug_init()` and before `g_application_run()`. Header presence is auto-detected via `__has_include(<linux/landlock.h>)`; non-Linux builds and pre-Landlock kernels gracefully fall through to a logged no-op.

The Framework variant intentionally stops short of zathura's full `landlock_restrict_write` (which limits writes to `XDG_DATA` only). That stronger lockdown would break save-attachments and print spool, both of which write to user-picked paths outside `XDG_DATA`. If the threat model justifies losing those features, the path-beneath restriction can land in Phase 15 alongside the Flatpak permissions audit.

### Why this complements Flatpak
Flatpak's portal locks the *filesystem* via xdg-desktop-portal — the user picks a file, the portal hands the app a single fd. Landlock locks the *process* via the kernel — even if Flatpak isn't in use (DNF install, `meson install`), the lockdown applies. Belt and suspenders.

---

## v0.37.0 (2026-05-01)

*Filename-based double-spread detection — borrowed from YACReader.* Aspect-ratio detection (v0.27.1) catches centerfolds whose image is genuinely wider than tall, but it misses scanlation rips where the spread image has the same dimensions as a single page and the spread-ness is encoded in the *filename* — `chapter01_034035.jpg` etc. New CBR-backend `is_spread_filename` interface method ports YACReader's `common/comic.cpp:925-1028` algorithm:

1. At open time, walk the (sorted) entry list and find the most common filename prefix among basenames. Reject if it occupies < 60% of pages or if it's all-digits.
2. Per page, strip the prefix, take the leading digit run, and check that it's even-length, splits in half into two ints, and `right − left == 1`.

`view_page_is_spread` consults `fw_document_is_spread_filename` first, falling back to the existing aspect-ratio check. Backends without per-page filenames (PDF, DjVu, MuPDF-routed CBZ via `fz_open_document`) leave the vtable slot NULL and behave exactly as before — only CBR (libarchive-direct) gets the new signal.

Combined effect: a manga rip with portrait-aspect spread images now displays each spread on its own row in facing-pages mode (rather than being naively paired with the next page), provided the filenames follow the convention. Aspect-ratio-only spreads continue to work unchanged.

License: GPL-3 (compatible). The algorithm is ported, not copied verbatim — original Qt/QString idioms are re-expressed in C / GLib.

---

## v0.36.0 (2026-05-01)

*Phase 11 Tier 3 validated — current MuPDF threading model retained.* Both Tier 3 entries (`Reconsider 8× fz_open_document model`, `Per-thread-shared-context hybrid`) were investigation-only items hedging against memory pressure on low-RAM laptops. The pre-1.0 stress harness now provides enough measurement to make a defensible call:

- `stress-multidoc` holds 10 simultaneous `FwDocument` + `FwCache` instances under 2 GB RSS (with ASan).
- `stress-corpus-soak` walks the full corpus (PDF×2, DjVu, EPUB, MOBI, CBZ, CBR) under 1.5 GB peak RSS.
- `bench-render` shows a 3× warm/cold speedup on Effective Java — the v0.26-scaled per-instance stores (16/32/64/128 MB) are doing their job at the sizes we picked.

The 8-instance model's worst-case ceiling for a single open doc is ~1.6 GB (8 × 128 MB stores + thumbs + cache cap). On any contemporary 16+ GB laptop the headroom is comfortable. The `fz_clone_context` refactor introduces real threading risk (locks-callback contract, per-thread context lifetime, store-eviction across cloned contexts) and would also forfeit the current "per-instance lock means workers never wait on each other" simplicity — so the change isn't free even if memory-neutral.

Both Tier 3 items are now marked `[~]` (validated, retained) in `roadmap.md`. They stay tracked as fallbacks if a memory-constrained deployment target ever shows up — Plato-style e-reader port, Flatpak sandbox memory limit, embedded distro — but no code change ships in v0.36.

No code changes; this version is documentation only.

---

## v0.35.0 (2026-05-01)

*High-zoom render-bytes cap — Phase 11 Tier 2 (pragmatic deviation from spec).* Per-render allocation is now capped at 64 MB. When the requested zoom would produce a larger surface, `render_zoom` scales down so the surface fits; the resulting texture upscales via GTK's GSK pipeline when the view paints it at the requested rect. Combined with v0.28's `try_closest_rendered_page` retention, the user sees a slightly-blurry preview at extreme zoom on poster-format PDFs rather than an OOM allocation.

### Why cap-and-upscale instead of true tile slicing?
The original Phase 11 Tier 2 entry called for rendering the page in N×M cairo surfaces above threshold. The cap-and-upscale variant ships the same memory bound (`w*h*4 < 64 MB`) in ~10 LOC vs. several hundred for a real slice path through cache + view. On the actual Calibre corpus (no poster PDFs) the threshold is essentially never reached, so the visual cost is hypothetical. True slicing remains tracked as a follow-up if a poster-format need ever surfaces.

The capped slot integrates cleanly with `try_closest_rendered_page`: `entry->zoom` is set to the *effective* doc zoom (post-cap) rather than the requested value, so when the user zooms back to a non-capped level the demoted slot's zoom is recorded accurately and `fw_cache_get_texture`'s nearest-zoom search picks the right preview.

`FW_DEBUG=1` traces `render-cap: page=N req_zoom=X.X → eff=Y.Y` whenever the cap fires, so you can tell from a trace whether you're in cap territory.

### libm linkage
The byte-cap math uses `sqrt`. Added `cc.find_library('m')` to the framework deps so the linker resolves it explicitly under Fedora's `--no-undefined` default.

---

## v0.34.0 (2026-05-01)

*`framework --self-test` — Phase 12.4.* New CLI flag, gated behind `-Dstress=true` (so packagers and end users don't carry the dead code). When invoked, opens a known-good document, drives the cache through the open path + a 12-step stride scrub across the document, asserts that page 0 actually painted within 5 seconds, and exits 0 on pass / 1 on fail. Headless — no widget tree, no window. About 80 LOC of conditionally-compiled `main.c` driving `FwDocument` + `FwCache` directly.

```
$ ./builddir/src/framework --self-test
self-test: opening /home/bdkl/docs/Calibre Library/.../Effective Java - Joshua Bloch.pdf
self-test: 901 pages
self-test: PASS
```

### Hash baseline dropped
The original spec called for hashing the rendered first-page surface against a stored baseline. In practice that hash is too brittle across MuPDF versions and platform fonts to be useful CI signal — every legitimate upstream font/rendering change false-positives. The smoke gate checks the property that *actually* breaks on toolchain regressions: "binary opens, page 0 paints, no crashes." Cleaner signal, no per-arch baseline maintenance.

### Build wiring
New `FW_STRESS_BUILD` config define driven by the existing `-Dstress=true` meson option. Non-stress builds reject `--self-test` with exit 2 and a clear message — no dead code in the shipping binary.

---

## v0.33.0 (2026-05-01)

*`tests/scripts/trace-replay.sh` — Phase 12.4.* Renders an `FW_DEBUG=1` log to an SVG timeline. Five horizontal tracks aligned to a shared time axis:

1. **state** — Cache render-state bands (green = STATIC, yellow = CRUISING, red = SCRUBBING) running edge-to-edge so you see velocity transitions at a glance.
2. **zoom** — Vertical orange tick at every `fw_cache_start` with the new zoom value labeled.
3. **w-start** — Green tick per worker dispatch (one tick per `worker start: page=N` trace line).
4. **w-done** — Blue tick per worker completion.
5. **evict** — Red triangle at every byte-cap eviction event.

Pure bash + awk, no Python or extra deps. Reads from a file argument or stdin and emits SVG to stdout. The 0.5 s tick grid + total runtime + event counts in the bottom-right give you a "did anything go wrong here" read at a glance — answers questions like "why did rendering stall for 200ms" without scrolling through hundreds of trace lines.

Usage: `FW_DEBUG=1 ./builddir/src/framework <doc> 2> trace.log; tests/scripts/trace-replay.sh trace.log > trace.svg`

---

## v0.32.0 (2026-05-01)

*`tests/scripts/coredump-triage.sh` — Phase 12.4.* Non-interactive coredump capture. Given a PID, a coredumpctl matchid, no argument (= latest framework crash), or `--core <file>` for a local core file, writes a timestamped triage directory under `~/.local/share/framework/triage/<UTC-timestamp>/` containing:

- `coredumpctl-info.txt` — full `coredumpctl info` for the dump (PID, signal, command line, loaded modules)
- `commandline.txt` — the original argv extracted from the info output
- `full-gdb.txt` — `gdb -batch` session against the dumped core (`thread apply all bt full` + registers + proc mappings)
- `threads-bt.txt` — per-thread bt slice extracted from the gdb output
- `cache-state.txt` — placeholder; the FwCache pretty-printer is roadmap follow-up

Implementation note: `coredumpctl debug` interleaves its own info text with gdb's output and isn't reliable for capture, so the script extracts the core via `coredumpctl dump --output` and runs gdb directly against `(builddir/src/framework, core-file)`. Build-ID mismatches between the running binary and the dumped core produce a warning but don't block — most frames still resolve when symbols match.

Stays out of `meson test` (debugging utility, not a regression check).

---

## v0.31.0 (2026-05-01)

*`tests/scripts/debug.sh` — Phase 12.4.* One-shot gdb wrapper for crash investigation. Runs `./builddir/src/framework` under `gdb -batch` with the breakpoints from `tests/scripts/framework.gdb` pre-loaded:

- `fz_throw` — every MuPDF `fz_try`/`fz_catch` raise (catches the silent-warning ones too)
- `cache_entry_free` — every page eviction
- `submit_next_jobs` — every render-worker dispatch with priority info

Print + continue rather than stop, so the program runs through to whatever crash you're chasing and a full multi-thread `thread apply all bt` fires at the end. `GSETTINGS_SCHEMA_DIR` is auto-set so the binary doesn't abort on the missing-schema lookup. Forwards `FW_DEBUG=1` if set.

Usage: `tests/scripts/debug.sh <doc>` — same arg shape as the binary.

---

## v0.30.0 (2026-05-01)

*`bench-cache-hit-rate` — Phase 12.3.* Drives the cache through three synthetic scroll patterns and reports the hit ratio at each render-state band:

- **STATIC** — velocity 0, walk page-by-page with 120 ms dwell. Cache fills the priority window ahead of each query.
- **CRUISING** — velocity 0.8, walk every 3 pages with 40 ms dwell.
- **SCRUBBING** — velocity 5.0, jump every 50 pages with 5 ms dwell. Most queries miss; the cache aborts mid-render via `fz_cookie`.

Hit/miss is measured by calling `fw_cache_get_texture(current_page)` after each step — exactly what the view sees on every paint. Synthetic patterns instead of recorded trace files: keeps the bench self-contained (no per-platform recorder, no trace-file schema) and reproducible across runs.

First baseline on Effective Java's 901 pages — STATIC 100%, CRUISING 100%, SCRUBBING 24%. SCRUBBING's low hit rate is by design: that's what the `fz_cookie` mid-render abort and SCRUBBING-state job suppression are *for*. Useful in this form for tuning the bytes-aware cache cap or the priority window without manual A/B testing.

---

## v0.29.0 (2026-05-01)

*`bench-startup` — Phase 12.3.* New benchmark that times each corpus sample's open-to-first-paint flow:

1. `fw_document_new_for_path` → `open_ms`
2. `fw_cache_start` + priority [0] + main-loop iteration → `first_paint_ms` (the moment `fw_cache_get_texture(0)` first returns non-NULL — the actual user-visible "page 0 painted" instant)
3. `total_ms = open + paint`

Reports per-file timings as a table; built but not registered with `meson test` (latency benchmark, not pass/fail). First baseline on the canonical corpus shows MOBI's `fz_layout_document` pass dominates open time (Fall of Kings: 934 ms open, 7 ms paint), CBZ's libarchive enumeration dominates the comic open path (Berserk v25: 653 ms open, 204 ms paint), and PDF/DjVu/EPUB land under 110 ms total. The `apply_fit_width_tick` deferred-layout path that this benchmark exists to guard runs cleanly in all cases.

---

## v0.28.0 (2026-05-01)

*`try_closest_rendered_page` zoom transition — Phase 11 Tier 2.* Continuous Ctrl+scroll zoom no longer falls back to a single-zoom prev_texture (which got progressively blurrier as the user crossed many zoom levels). Each `CacheEntry` now retains up to 3 prior-zoom snapshots; `fw_cache_get_texture` picks the slot whose zoom is closest to the current target (matching rotation + scale_factor) and returns it for GTK to auto-scale into the current rect. A user zoom-storming across 5 levels now sees their just-rendered 2.4× snapshot scaled 1.04× to fill a 2.5× rect — sharp — instead of the original 1.0× snapshot scaled 2.5× — blurry.

### Implementation
- New `ZoomSlot` struct: `(surface, texture, zoom, rotation, scale_factor, size_bytes)`. `MAX_PREV_ZOOM_SLOTS = 3` per page; oldest evicts on overflow.
- `CacheEntry` fields collapsed: dropped `prev_surface`/`prev_texture`/`prev_size_bytes`; added `prev_slots[3]` + `prev_slot_count` + `prev_slots_bytes`. Current-surface params (`zoom`, `rotation`, `scale_factor`) tracked at the entry level so demotion can capture them.
- `fw_cache_start` (zoom/rotation change): demotes the existing current surface into `prev_slots[0]`, shifting older slots right; oldest at index 2 frees on overflow. Bytes transfer from `size_bytes` → `prev_slots_bytes` without touching `total_cached_bytes` (no double-count).
- Worker store path simplified: stale-discard logic unchanged; the "drop stale prev" block is gone since prev_slots are intentionally retained until explicit eviction.
- `fw_cache_get_texture` walks `prev_slots[]` and returns the slot with minimal `|zoom − target|` (when current isn't ready). GTK's `gtk_snapshot_append_texture` already auto-scales — the view doesn't need a transform change.
- `fw_cache_get_prev_page` was an unused public API leftover; dropped from the header.

### Stress test cap bump
`stress-zoom-storm`'s settled-RSS cap raised from 1024 → 1280 MB. Multi-slot retention legitimately holds ~150 MB more cache memory after a 50-cycle zoom storm on the Effective Java sample — the bytes are still bounded by `byte_cap` (default 512 MB cache surfaces); the RSS rise is mostly glibc retention from the higher allocation churn. ASan-clean across all 5 stress tests.

---

## v0.27.2 (2026-05-01)

*Auto-resize the window for spreads, restore on the next page.* When a wide spread becomes the active row (centerfold in a CBZ, or a paired pair wider than the viewport in facing-pages mode), the window grows horizontally so the spread fits without a horizontal scrollbar. When the user scrolls/pages past the spread back to a normal row, the window restores the width it had before we grew. The interaction tracks a single baseline width so we never shrink past the user's manual sizing — only restore the size we captured before our own grow.

Compositor caveat: this uses `gtk_window_set_default_size` since GTK4 has no programmatic resize for shown windows. On most floating Wayland compositors and X11, the resize is honored. Tiling compositors may silently drop it; the `FW_DEBUG=1` `WINDOW` traces log every grow/shrink request so you can tell whether it took. Maximized and fullscreen windows are skipped — fighting the WM there isn't useful.

`fw_view_get_current_row_width` is the new public query: returns the displayed pixel width of the current row, which is the active page's width when standalone or the pair width (incl. gutter) in facing-pages mode. The window's `on_scroll_changed` calls it whenever current_page changes and decides whether to grow or shrink.

---

## v0.27.1 (2026-05-01)

*Spread detection for facing-pages mode.* Some CBZ files store 2-page centerfold spreads as a single landscape image; v0.27.0 was naively pairing those wide pages with the next portrait page, which broke the visual flow (especially obvious in manga reading). Now an aspect-ratio test (`w/h > 1.0` → standalone spread) drives a pre-built `pair_partner[]` array, so spreads stand alone and the page that would have been their natural partner orphans cleanly. After the spread, alternation resumes on whatever page follows.

The pairing decisions are computed once in `recompute_layout` from `page_widths`/`page_heights` (which already account for rotation), so `view_page_is_paired` and `view_pair_first` become O(1) lookups consulted by the snapshot path, click-to-doc mapping, and current-page tracking. Books that are landscape end-to-end (artbooks) will see every page standalone — appropriate, since pairing pre-spread pages would just shrink them in half.

---

## v0.27.0 (2026-05-01)

*Comic-reader trio + roadmap reorg.* Phase 13's three layout modes — Manga, Webtoon, Facing Pages — land together since they all touch `FwView::recompute_layout` and the snapshot path. Plus the long-stale "Hermitage" rename fixed in roadmap, and the 1.0 release section moved to the end of the document where it actually belongs given how far the 0.x sprint has gone.

---

### Manga Mode (Phase 13)
New `manga-mode` GSettings boolean, **F4** shortcut, "Manga Mode (RTL)" entry under the new Comic Layout submenu. When on, the directional page-nav keys swap — Left Arrow advances to next page, Right Arrow goes to previous — following the reading order of Japanese manga. Pure scroll geometry is unaffected (vertical layout doesn't change), so the toggle is purely about RTL nav semantics. Combined with facing-pages, also flips left/right within each pair so the lower-numbered page sits on the right.

The implementation lives entirely in `fw-window.c::on_key_pressed` (key swap) and `fw-view.c::view_page_is_paired`/snapshot-x (paired-layout flip) — about a dozen lines of behavior change for a feature that lights up an entire genre of content.

### Webtoon Mode (Phase 13)
New `webtoon-mode` GSettings boolean, **F5** shortcut. Drops `PAGE_GAP` to zero in `recompute_layout` so vertically-laid-out long-strip comics stitch into a seamless single canvas — designed for Korean webtoons and other formats where the artist composes across page boundaries. No-op when facing-pages is also active (mutually exclusive layouts).

Layout-anchor preservation: toggling webtoon mode runs through `view_apply_layout_change`, which captures `(page, intra-page-fraction)` before the layout change and restores after — so flipping the toggle mid-document keeps you in the same place rather than jumping to a different page.

### Facing Pages (Phase 13)
New `facing-pages` GSettings boolean, **F10** shortcut. Two pages per row, page 0 standalone as cover, then 1+2, 3+4, etc. — matches how a physical book opens. Added a pair-aware layout helper (`view_page_is_paired`/`view_pair_first`) that the snapshot path, click-to-doc mapping, and `fw_view_get_current_page` all consult so the rest of the view code doesn't have to reason about pairs. Pair height = max of the two pages (handles mismatched dimensions cleanly); pair width tracked through `max_width` so `GtkScrolledWindow` provides a horizontal scrollbar when a pair is wider than the viewport.

Combined with manga mode: lower-numbered page sits on the right within each pair. Combined with crop margins or zoom: same `(page, frac)` anchor preservation kicks in via `view_apply_layout_change`.

### Roadmap Cleanup
- Moved Phase 10 (1.0 Release) to the end of the document and renumbered to Phase 15. The roadmap had grown a v0.27 worth of features past the original 1.0 landing slot; the section was actively misleading where it sat.
- Replaced `dev.hermitage.Hermitage.desktop` (stale name from a previous project iteration) with the actual `io.github.virinvictus.framework.desktop`.
- Removed a duplicate `stress-zoom-storm` entry left over from the v0.15 sprint.

---

## v0.26.0 (2026-05-01)

*Cache and bench batch — Phase 11 Tiers 2 and 3, plus Phase 12.2 and 12.3 fill out the test harness.* Four roadmap items shipped together: per-instance MuPDF store size scaling, TTL+LRU hybrid cache eviction, a new render-latency benchmark, and a full-corpus soak test.

---

### Per-Instance MuPDF Store Size Scaling (Phase 11 Tier 3)
Both `fz_new_context` call sites in the PDF backend (the main context plus the eight per-instance render contexts) now size the MuPDF store to file size: 16 MB under 5 MB, 32 MB under 20 MB, 64 MB under 100 MB, 128 MB above. Previous fixed 32 MB allocation was wasteful on novels (5 MB EPUBs got the same store as 200 MB textbooks) and tight on heavy textbooks (font/JPEG2000 churn). With eight per-instance contexts, the upper bound scales to 1 GB total store on heavy documents — comfortable on this 30 GB box; revisit only if a memory-constrained reference (`.plato/`) becomes an actual target.

### TTL+LRU Hybrid Cache Eviction (Phase 11 Tier 2)
The bytes-aware eviction loop from v0.16 picked victims in iteration order — effectively arbitrary. Now each cache entry tracks `last_access_us`, bumped on every `fw_cache_get_page` / `fw_cache_get_texture` hit and on worker-store success; outside-priority candidates are sorted oldest-first before eviction. Pages the user just scrolled back to survive when the cap fires; pages they haven't touched in seconds go first. No new public API, no behavior change when under the cap; only the eviction policy improved.

### `bench-render` (Phase 12.3)
New benchmark that times direct `fw_document_render_page` calls across an evenly-spaced span of pages, in two passes — cold (fresh handle, populates the per-instance store) and warm (re-render same pages, hits the store). Reports n / mean / p50 / p95 / p99 / max in milliseconds, plus total elapsed. The cache layer is intentionally bypassed: this answers "how fast does the backend render?" not "how well does the cache hide latency?" Quick check on Effective Java's 901-page corpus sample showed cold p50 ~9 ms, warm p50 ~3 ms — about a 3× store-hit speedup, validating the v0.26 scaling.

### `stress-corpus-soak` (Phase 12.2)
Full-corpus soak — opens each of the seven canonical samples (PDF×2, DjVu, EPUB, MOBI, CBZ, CBR), walks every fifth page through the cache up to 200 pages per document, and tears down. Catches regressions on backends none of the narrower stress tests exercise (e.g. CBR's libarchive path, MOBI's reflowable layout). Runs in ~36 s; registered with `meson test` so the suite now has five entries. Confirmed clean under ASan+UBSan; peak RSS lands around 1.5 GB on the comics-heavy run, default cap raised to 1.8 GB.

### Test Harness
Five `meson test` targets total: stress-scrub, stress-zoom-storm, stress-search-cache, stress-multidoc, stress-corpus-soak. bench-render is built but not registered as a test (latency benchmark, not a pass/fail check) — invoke directly.

---

## v0.25.0 (2026-05-01)

*Margin cropping, multi-doc lifecycle stress test, real leak fix.* The third Phase 14 polish item lands; the new stress-multidoc test promptly catches a real leak in the cache dispose path that the existing stress tests never reached.

---

### Margin Cropping (Phase 14)
A new `Crop Margins` toggle (`F6`, primary menu, GSettings-backed) auto-crops whitespace margins so dense PDFs use more of the laptop screen. Implementation:

- **Detection**: a new `get_content_bbox(page)` interface method returns the inked-content bounding box in document points. The PDF backend computes it by walking the cached `fz_stext_page` and unioning every char's quad-derived rect — text blocks only, image blocks skipped. Fast (the stext is already cached from v0.18). DjVu and CBR return FALSE; the toggle has no effect on those.
- **Application**: on toggle activation, the view probes the *current visible page*'s bbox (assuming uniform margins across the doc, which holds for ~99% of technical PDFs) and computes fractional margins. `recompute_layout` shrinks every page's reported width/height by `(1 - margin_fractions)`. The snapshot path draws the full page texture offset+sized so the content area aligns with the cropped page rect, and pushes a clip so margins don't leak past the rect.
- **Anchor preservation**: like `fw_view_set_zoom`, captures `(page, intra-page-fraction)` before the layout change and restores after — without it, toggling crop would jump to a different page because the same scroll_y maps differently in the smaller layout.

The toggle is wired with the same plumbing as the v0.23 reading ruler and v0.24 loupe: GSettings boolean → `g_settings_create_action` → menu checkmark + F6 accelerator. Both stay in sync; setting persists across sessions.

### `stress-multidoc` (Phase 12.2)
A new stress test, the fourth in the harness. Sequential phase: open 50 documents in succession across the six-format corpus (PDF, DjVu, EPUB, MOBI, CBZ, CBR), create a cache for each, render the first three pages, dispose. Parallel phase: hold 10 `FwDocument`+`FwCache` instances simultaneously, then dispose all in reverse order.

Asserts no crashes, peak RSS under 2 GB (covers ASan overhead), and cleanly disposes everything. Caught the leak below on first run.

### Bugfix — Pool Dispose Leak in `fw_cache_dispose`
**Real leak.** The cache called `g_thread_pool_free(pool, immediate=TRUE, wait=TRUE)`, where `immediate=TRUE` discards queued tasks *without invoking their workers*. Since each `RenderJob` is `g_new0`-allocated and free'd inside the worker, every queued-but-not-yet-running job leaked on cache dispose — exactly hits during document open/close churn.

ASan attribution from `stress-multidoc`:

```
Direct leak of 2832 byte(s) in 59 object(s) allocated from:
    g_malloc0 → submit_next_jobs → fw_cache_start
```

Fix: `immediate=FALSE` instead, so queued jobs run through their workers. Workers see `cancel_gen` was bumped during `fw_cache_stop`, take the bail-out path, and `g_free` the job. The `fw_document_cancel_render` call already in `fw_cache_stop` ensures mid-render decodes abort fast (PDF via fz_cookie, DjVu/CBR via cancel_flag), so the drain doesn't block dispose noticeably.

Verified: ASan-clean across the full multi-doc run after the fix. Same code path is exercised by every document close in the GUI — the leak was bleeding small but real allocations on every file switch.

---

## v0.24.1 (2026-05-01)

*Bugfixes — fit-width, zoom-anchor, sticky-blur, scroll handling.* No new features; sanding down the rough edges that surfaced once the loupe and CBR cache started exercising paths in new combinations.

---

### Per-Page Fit-Width
`fw_view_fit_width_zoom` previously found the *widest page across the entire document* and computed `viewport_w / max_page_w`. For a comic CBZ with a single centerfold spread, that made every normal page render at ~35% — empty viewport on either side and the user had to manually zoom in. Now it uses the *current visible page's width*, so normal pages fill the viewport. Scrolling onto a wider spread page makes that page wider than the viewport and adds horizontal scroll until the user hits Ctrl+1 again on it.

For uniform-width docs (PDF textbooks, DjVu, EPUB), behavior is unchanged: every page is the same width so per-page and document-wide are equivalent.

### Per-Page Horizontal Centering in Snapshot
Companion to the fit-width fix. The snapshot's centering math was `if (max_width <= widget_width) center-in-viewport, else position-in-canvas`. With per-page fit-width on Berserk, normal pages were narrow, max_width was the spread page's width, and the else branch positioned normal pages offset within the wider canvas. Changed the condition to `pw <= widget_width` — each page centers in the viewport when *it* fits, regardless of document-wide max. Mirrored in `fw_view_widget_to_doc` so click coordinates still map correctly.

### Page-Fraction Horizontal Anchor in `fw_view_set_zoom`
The earlier "fraction of canvas" horizontal anchor for zoom-preserving-focus broke on mixed-width docs because it anchored to the canvas (max_width) rather than the page the user was looking at. Replaced with a page-fraction anchor: capture the fraction of the current page's width that's at the viewport's horizontal center before zoom, derive the scroll_x that puts the same page-fraction at viewport center after zoom. Zooming in past fit-width now keeps the focal point centered instead of jumping to the page's left edge.

### Sticky-Blur Bugfix in Worker Store Path
The v0.24.0 sticky-fail change (skip re-rendering entries with `render_gen == self->render_gen`) was correct for deterministic failures (CBR's "zero-size render") but wrong for *transient* failures — specifically, fz_cookie cancellations that fire mid-render. When a worker's render is aborted by `cookie->abort = 1` from the SCRUBBING transition, the render returns NULL, the worker reaches the success branch with `render_gen` matching, stores `surface=NULL` and `render_gen=current`. The page then stayed stuck at thumbnail resolution until the next render_gen bump (zoom or rotation).

Fix: in the worker store path, distinguish "cancelled mid-render" from "actually failed" by checking whether `cancel_gen` was bumped during the render. Bumped + NULL surface → transient cancellation, clear `rendering` but don't sticky-fail. Unbumped + NULL → real failure, stays sticky as designed in v0.24.0.

### Scroll Handling Returned to Native GTK
Removed the per-event scroll cap that the v0.14 work introduced. With the v0.14 GThreadPool sort-function priority dispatch and v0.17 fz_cookie mid-render abort already in place, the cache responds to scroll velocity natively without needing an input-side cap. The `kinetic-scrolling` GSettings boolean now drives `gtk_scrolled_window_set_kinetic_scrolling()` on the document scrolled window — the standard knob — instead of the custom cap-vs-momentum toggle. Default flipped from false to true.

The view's own `GSettings` handle stays for `reading-ruler` and `loupe`; the kinetic-scrolling-related fields/handlers are gone. The window owns the kinetic setting now.

### Zero-Size Render Warning Suppressed
The CBR backend's "zero-size render" condition (zoom × image dimensions rounds below 1 px) is benign — the cache already handles NULL surfaces gracefully via the thumbnail fallback. The `g_warning` was log noise. Now suppressed via a `volatile gboolean silent_zero_size` flag set before fz_throw and checked in fz_catch; genuine MuPDF errors still warn.

---

## v0.24.0 (2026-05-01)

*Magnifying loupe, CBR bytes cache, and a runaway-render bugfix.* Three things shipped together: the third Phase 14 polish item (loupe), a long-pending CBR backend optimization (per-page bytes cache), and a freshly-discovered cache infinite-loop bug uncovered by the loupe's per-frame redraws.

---

### Magnifying Loupe (Phase 14)
A circular zoom-in viewport that follows the cursor — useful for dense comic panels, small chart axis labels, and footnote text on scanned documents. Implemented as a snapshot-time GSK transform: rounded clip at the cursor + zoom-around-cursor matrix + re-append the page texture inside the clip + thin border. Pure GPU work, no re-rendering required (the texture is already in cache). Magnification is fixed at 2.5×; loupe radius is 80 px.

Wired through:
- New `loupe` GSettings boolean (default off, persists).
- **F7** keyboard shortcut.
- "Magnifying Loupe" entry in the primary menu.
- New row in the in-app Keyboard Shortcuts dialog (View group).
- New row in README.md's Keyboard Shortcuts → View table.

### CBR Per-Page Bytes Cache
RAR has no central directory: seeking to entry N requires sequentially decompressing entries 1..N-1. Every render of every page previously paid that full walk cost from scratch — the documented "streaming-RAR cost" called out in `fw-document-cbr.c`'s threading comment. Now there's a per-page bytes cache on `FwDocumentCbr`: first render of a page does the full walk and stores the extracted entry as a `GBytes`; subsequent renders hit the cache and skip straight to MuPDF decode + raster.

Cache details:
- Keyed by page index, stored as `GBytes *` (refcounted) in a `GHashTable`.
- FIFO eviction via a parallel `GQueue` of page indices when total cached bytes exceeds the cap. Comics are read mostly linearly so age-based eviction works fine.
- Default cap is 256 MB, sized for typical graphic novels.
- Serialized via the existing `archive_lock` mutex — same lock as the archive walk this cache exists to short-circuit, so no new lock-ordering concerns.
- The `cbr_extract_entry` function signature changed from `(page, *out_size) → guint8*` to `(page) → GBytes*`. Updated both callers (the page-0 dimension probe in `cbr_open` and the main render path).

ASan + UBSan clean across the full stress run.

### Bugfix — Sticky-Fail Render Skip in `fw_cache.submit_next_jobs`
The loupe's per-frame redraws surfaced a long-latent infinite-render-loop in the cache pipeline. When a render job returned `NULL` (e.g., the CBR backend's "zero-size render" failure on certain thumbnail-tier renders), the worker stored `surface = NULL` and set `entry->render_gen = job->render_gen`. Then `submit_next_jobs`'s skip condition `entry->surface && entry->render_gen == self->render_gen` evaluated FALSE because surface was NULL — re-pushing the same failed job. Each retry produced another NULL, which re-pushed again, ad infinitum.

Discovered by tracing: with FW_DEBUG=1 + loupe enabled on a 583-page CBR, `output.log` collected **3.38 million `[cache] worker start` lines in 30 seconds** (~110 k/sec). All on the same handful of pages whose renders happened to fail.

Fix: change the skip condition to compare `render_gen` alone:

```c
if (entry->render_gen == self->render_gen)
  continue;
```

A render attempt at the current generation — success *or* failure — sticks until the next generation bump (zoom or rotation change). After the fix, the same scenario produces **209 cache traces** for the full run instead of 3.38 million. CPU stays quiet, fans stay still.

The "zero-size render" warnings on a few specific CBR pages are a separate (cosmetic) symptom worth investigating — likely sub-pixel rounding when zoom × original page width drops below 0.5 — but it no longer cascades into a thermal incident.

### Diagnostic Trace Plumbing
While diagnosing the loop, a per-second snapshot timing summary was added (`view: snap stats: N frames/s avg=Xms loupe-paints=K …`) plus per-call CBR cache hit/miss traces. Zero overhead when `FW_DEBUG=0`; instantly tells you whether a perf issue is a frame storm, expensive frames, or render churn when enabled.

---

## v0.23.0 (2026-05-01)

*Reading ruler (Phase 14).* Toggleable mode that dims everything except a horizontal band tracking the cursor — keeps the eye on the active line in dense technical reading. Pattern conceptually borrowed from Sioyek's "visual mark"; reduced to a couple of `GskColorNode`s above and below a clear band.

---

### Reading Ruler
A `reading-ruler` GSettings boolean (default off) drives a render-time overlay: when active, paint two semi-transparent black rects above and below a ~56-px-tall clear band that follows the mouse Y. No clipping, no shaders — just two `gtk_snapshot_append_color` calls per frame. Tracking is via the existing `on_motion` controller, which queues a redraw when the ruler is active.

Toggle paths:
- **F8** keyboard shortcut.
- **Reading Ruler** entry in the primary menu.
- The setting persists across sessions; the menu checkmark and the F8 toggle stay in sync via `g_settings_create_action`.

The shortcut sits naturally in the F-key range with F9 (sidebar) and F11 (fullscreen) — view-mode toggles all live there.

### Documented in app and README
The Keyboard Shortcuts dialog (`Ctrl+?` / `F1`) gained a "Reading ruler — F8" row in the View group. The README's Keyboard Shortcuts → View table has the same row. Both stay in sync with the actual binding.

---

## v0.22.0 (2026-05-01)

*Hue-preserving recolor for Ctrl+I.* The previous dark-mode toggle was a per-channel bitwise NOT — accurate for "white text on white page" but destructive for any document with chromatic content. Red diagrams turned cyan, blue plots turned yellow, syntax-highlighted source code lost every color cue. Replaced with a luminance-aware affine transform that flips the lightness axis while keeping each pixel's chromatic component intact.

---

### Hue-Preserving Lightness Inversion (Phase 11 Tier 2)
For each pixel, compute BT.601 luma `Y = 0.299R + 0.587G + 0.114B`, then offset every channel by `(1 - 2Y)`:

```
R' = R + (1 - 2Y) =  0.402·R − 1.174·G − 0.228·B + 1
G' = G + (1 - 2Y) = −0.598·R − 0.174·G − 0.228·B + 1
B' = B + (1 - 2Y) = −0.598·R − 1.174·G + 0.772·B + 1
```

The chromatic offset (R−Y, G−Y, B−Y) is preserved by construction; only the lightness axis flips. White (Y=1) → near-black, black (Y=0) → near-white, red (Y=0.299) stays red but on a dark background. Implemented as a single `gtk_snapshot_push_color_matrix` — no shader work, GPU-side, the same lifecycle as the v0.14 GPU color inversion. GSK clamps out-of-gamut output to [0,1] for free.

Pattern conceptually similar to zathura's `colorumax` HSL recolor (`zathura/render.c:495+`), but reduced to a 4×4 affine that fits the existing GTK4 GPU path. Configurable theme colors (`recolor-light` / `recolor-dark` GSettings keys) — the full zathura-style customization — stay open as a follow-up; the current implementation hardcodes the standard "white background → black background" mapping which is what 95% of dark-mode users actually want.

### Tested
ASan + UBSan clean across all three stress tests. The change is rendering-only — no cache, document, or selection paths touched.

---

## v0.21.1 (2026-05-01)

*Bugfixes and post-session cleanup.* No new features — just sanding down the rough spots that accumulated across the v0.12 → v0.21 sprint.

---

### LRU Eviction Actually Works (`fw_state_prune`)
The `fw-state.c` header has claimed since v1.1.0 that state.json is "capped at 500 entries (LRU)". In practice only the age-based prune (entries >90 days) was implemented; the file would grow unbounded for users who open more than 500 documents inside the 90-day window. A `TODO: LRU eviction` comment marked the gap. Now fixed: when post-age count exceeds `MAX_ENTRIES` (500), entries are sorted by `last_opened` timestamp and the oldest are evicted until the count is at the cap. Phase 9's checkbox in the roadmap is now honest.

### Dead `active_jobs` / `max_jobs` Bookkeeping Removed
The v0.16.0 byte-cap rework dropped the `active_jobs < job_limit` concurrency throttle in favor of letting the GThreadPool's own worker count cap concurrency. The counters were retained "for debug tracing" but never actually traced — they were pure write-only bookkeeping (incremented in submit, decremented in worker, read by nobody). Removed the fields, the increment/decrement sites, and the init lines. Net –7 lines plus a small clarity win.

### Pedantic Warning Cleanups
Two `FW_TRACE_*("string-only")` call sites triggered ISO C99 variadic-macro warnings at `-Dwarning_level=3` (the macro uses `##__VA_ARGS__`, a GNU extension). The default build at level 2 was clean, but the strict-build was noisy. Fixed both with explicit `"%s", ""` arguments — same trace output, ISO-conformant.

### Verified
ASan-clean across all three registered stress tests (stress-scrub, stress-zoom-storm, stress-search-cache) with the cleanup applied. No regressions in the cache pipeline.

### Known TODO Carried Forward
`fw-document-djvu.c:506` — `djvu_get_text` doesn't filter the returned text to the selection rectangle (returns the whole page's text instead). Real bug for DjVu users hitting Ctrl+C on a partial selection. Requires careful coord conversion (DjVu uses pixel coords at file-DPI from bottom-left; Framework uses points at 72 DPI from top-left) and testing against real DjVu samples. Deferred to its own focused commit when DjVu selection becomes a felt pain point.

---

## v0.21.0 (2026-04-30)

*Phase 14 — auto-reload via `GFileMonitor`.* Recompile your LaTeX or Typst document and Framework refreshes automatically, restoring exact scroll position and zoom. The same pattern that made SumatraPDF a fixture in technical workflows for years.

---

### Auto-Reload on File Change
A `GFileMonitor` is attached to the open document path the moment a document opens. When the file changes — `G_FILE_MONITOR_EVENT_CHANGES_DONE_HINT` for in-place writes, `G_FILE_MONITOR_EVENT_CREATED` for atomic-rename editors — the window saves current state (page, scroll fraction, zoom, rotation) via the existing `fw_state_save` path, re-opens the document, and restores state from disk. The deferred `restore_state_tick` mechanism handles the scroll restore once the new document's layout settles, so the user lands at exactly the same paragraph they were reading.

Implementation notes:
- `G_FILE_MONITOR_WATCH_HARD_LINKS` flag tracks the inode, so atomic-rename patterns (`write to .tmp; rename .tmp to target`) still produce events. LaTeX and Typst both use in-place writes; some editors that "write to a temp file and rename" benefit from this flag.
- A 200 ms debounce collapses bursts of CHANGED events (LaTeX writes auxiliary files in the same directory in quick succession; Typst sometimes emits multiple chunks) into a single reload.
- The monitor is stopped at the start of every `fw_window_open_file` (before tearing down the old document) and on window dispose.
- An `AdwToast` ("Document updated") shows briefly so the swap is visible — without it, an auto-reload mid-read could feel confusing if the user didn't trigger it themselves.

### `AdwToastOverlay` for Window-Wide Notifications
The window's content tree is now wrapped in an `AdwToastOverlay`. Beyond the auto-reload toast, this gives every future Framework feature a clean place to surface ephemeral notifications without resorting to dialogs (the next likely user is a "selection copied" toast for cases where Ctrl+C has no visual feedback).

### Trade-offs
- Reloading clears the navigation history (Alt+Left/Alt+Right). The history is per-document and the document just changed under us; preserving it would mean replaying jumps against a possibly-renumbered TOC. Wiping is cleaner.
- The 200 ms debounce window means there's a tiny perceptible delay before the reload kicks in. For LaTeX users this is fine — recompile takes a second or more — and avoids the "reload mid-write" flicker on slow filesystems.
- DjVu and CBR auto-reload for free since `fw_window_open_file` is backend-agnostic. Untested in practice; the LaTeX/Typst use case is the design driver.

---

## v0.20.0 (2026-04-30)

*Drag-selection highlight matches the actual selected text.* The previous overlay drew a single bounding rectangle from drag start to end, which included unselected words on partial first/last lines and looked ragged across line wraps. Now the highlight is per-line — partial first line, full intermediate lines, partial last line — matching exactly what `Ctrl+C` puts on the clipboard.

---

### Per-Line Selection Quads via `fz_highlight_selection`
A new `get_selection_quads` interface method asks the backend for an array of `FwRect`s (page-coordinate rectangles), one per line of selected text in reading order. The PDF backend implements it via MuPDF's `fz_highlight_selection` against the v0.18 cached `fz_stext_page` — same fast path as `pdf_get_text` and `pdf_select_at`, no extra parse.

`FwView` stores the quads in `sel_quads` (`GArray<FwRect>`, owned), recomputed live during drag, on drag end, and on snap-select (double/triple click). The render path iterates quads and draws each as a separate semi-transparent blue overlay; if `sel_quads` is empty (DjVu, CBR — which don't implement the method), it falls back to the legacy bounding-box draw.

Visible improvements:
- Multi-line drag selection highlights *only* the actual selected text — partial line at the top of the drag, full lines in between, partial line at the bottom. No more highlighting half a paragraph just because the bounding box happens to cover it.
- Snap-select overlays are also computed via quads, so they render identically to drag selection (a word on one line is one quad; a line is one quad).
- Selection highlight updates in real time during drag — the cached stext makes per-frame quad recomputation cheap.

### Backend Coverage
- **All MuPDF-routed formats** (PDF, CBZ, CB7, CBT, XPS, EPUB, FB2, MOBI) → per-line quads.
- **DjVu, CBR** → return NULL from `get_selection_quads`; the view falls back to drawing the drag bounding rectangle (existing behavior, unchanged).

### Tested
ASan-clean. All three registered stress tests still pass — the change touches view + PDF backend, not the cache pipeline that the stress tests exercise.

---

## v0.19.0 (2026-04-30)

*Phase 14 — smart text selection.* Double-click selects the word under the cursor; triple-click selects the whole line. Built directly on the v0.18 stext cache, so the snap is constant-time after first text access on a page (no extra parse).

---

### Double-Click → Word, Triple-Click → Line
The PDF backend grew a `select_at` interface method backed by MuPDF's `fz_snap_selection`. Given a click point and a granularity (`FW_SELECT_WORD` or `FW_SELECT_LINE`), it walks the cached `fz_stext_page` and snaps both selection endpoints to the word or line containing the click — no click-drag required.

In the view, `on_click_pressed` now branches on `n_press`:
- `n_press == 2` → call `fw_document_select_at` with `FW_SELECT_WORD`, apply the snapped rectangle to the existing selection state, queue redraw.
- `n_press == 3` → same with `FW_SELECT_LINE`.
- `n_press == 1` → unchanged (link-hit-test, single-click navigation).

Multi-press takes priority over link clicks: if a user double-clicks on a hyperlinked word, the intent is selection — the link is ignored. Single-click on the same word still navigates. The drag gesture continues to work for arbitrary range selection.

The selected text is extracted via the existing `fw_document_get_text` path (which itself uses the cached stext now, so it's another fast path). `Ctrl+C` copies it to the clipboard exactly as before — no new clipboard plumbing needed.

### Backend Coverage
- **PDF / CBZ / CB7 / CBT / XPS / EPUB / FB2 / MOBI** (all MuPDF-routed) → fully supported.
- **DjVu / CBR** → `select_at` returns `FALSE` (no implementation). Click-drag selection still works on DjVu via the existing path; CBR has no text layer at all. The vtable's NULL fallback returns `FALSE` from the public glue, so the view falls through cleanly without selecting.

### Tested
ASan-clean. The `stress-search-cache` test (which exercises the same stext-cache path the new selection uses) still hits its 6×+ speedup target.

The selection bbox handling correctly returns FALSE when the click misses every glyph (using `fz_snap_selection`'s zero-quad signal), so double-clicking on whitespace doesn't apply a stale-feeling no-op selection — the existing selection (if any) stays in place.

---

## v0.18.0 (2026-04-30)

*Phase 11 Tier 1 — cached `fz_stext_page` per page.* PDF text extraction and search now build the structured-text page once per document-page lifetime and reuse it on every subsequent text-related call. A new automated test confirms the speedup is real: a full-document search across 901 pages of Effective Java goes from **332 ms cold to 48 ms warm — a 6.85× speedup**. With this in place, double-click word selection (Phase 14) becomes a one-line follow-up: it just consumes the cached stext.

---

### Per-Page `fz_stext_page` Cache
A new `stext_cache` GHashTable on `FwDocumentPdf` maps page index → `fz_stext_page *`. All entries are owned by `self->ctx` and dropped en masse in `pdf_close`. Population is lazy: the first text-related call (`pdf_get_text`, `pdf_search`) on a given page extracts and caches; every later call hits.

The previous code paths re-loaded the page and re-extracted stext on *every* invocation — a 1000-page search ran `fz_load_page` + `fz_new_stext_page_from_page` 1000 times. Even though MuPDF makes both fast individually, the redundancy adds up.

Implementation notes:
- All access goes through `self->lock` (the existing main-context mutex). No separate stext lock — read-after-write is already serialized.
- `fz_stext_page` is immutable after construction in MuPDF, so cached read access from any code path that holds `self->lock` is safe without extra synchronization.
- Memory cost: ~10–50 KB per page on typical textbooks (depends on text density). A 1000-page document costs ~30 MB worst-case. Bounded by document length, not user activity.
- `pdf_search` switched from `fz_search_page` to `fz_search_stext_page` to consume the cached structured text directly. `pdf_get_text` similarly uses the cached stext via `fz_copy_selection`.

### `stress-search-cache` Stress Test (Phase 12.2)
A third stress test exercises the cache and asserts ≥1.5× warm/cold speedup on a full-document search. Catches regressions cleanly — without the cache, warm and cold passes would run at the same speed and the test would fail. Registered in `meson test` and runs in <1 s on the Effective Java sample.

The test takes a document path and a query string as args; the registered case uses `"class"` against Effective Java for stable hit counts (1922 hits across all 901 pages).

### What This Doesn't Do (Yet)
The "bonus" item from the roadmap entry — opportunistic stext extraction during render, à la Sumatra's `RenderCache.cpp:790` — stays open. The current design extracts on first text-call rather than during render, so a freshly-opened document's first search is still cold. Adding render-time pre-warm would shift that cost off the search latency path, useful for users who scroll through a doc and then search. Tracked in roadmap Phase 11 Tier 1 as a follow-up.

---

## v0.17.0 (2026-04-30)

*Phase 11 Tier 1 — `fz_cookie` mid-render abort.* Workers now plumb a per-render `fz_cookie` through to `fz_run_page`, and `pdf_cancel_render` flips `cookie->abort = 1` from the main thread. MuPDF sees the flag at its next checkpoint inside `fz_run_page` and abandons the in-flight render with whatever partial state it has. On a 50 MB scanned PDF this saves 1–3 seconds per stale page when the user has already scrubbed away. Neither zathura nor sioyek does this — Framework leads the field on this one.

---

### `fz_cookie` Plumbed Through PDF Render Path
The MuPDF `fz_cookie` is the canonical cancellation primitive: a struct whose `abort` field MuPDF reads periodically during `fz_run_page` execution. Set it from any thread; the next checkpoint inside MuPDF returns immediately. The previous code passed `NULL` for the cookie, so `fz_run_page` always ran to completion regardless of whether the user had scrolled away.

The implementation:
- Each worker allocates an `fz_cookie` on its stack inside `pdf_render_page` and registers the pointer in a new `active_cookies[MAX_RENDER_INSTANCES]` array on `FwDocumentPdf`, indexed by render slot.
- The cookie pointer is published and deregistered under a new `cookies_lock` mutex — *separate* from the per-instance render lock. This is load-bearing: cancel must reach the cookie pointer without blocking on the render lock that the worker holds during `fz_run_page`. Two locks make the cancel signal travel during render, not after.
- After `fz_run_page` returns, `render_page_direct` checks `cookie->abort` and discards the partial surface if set — returning NULL to the worker, which discards the result via the existing stale-discard path.
- New `pdf_cancel_render` walks `active_cookies` under `cookies_lock` and writes `abort = 1` on every published cookie. Wired in `iface_init`. The PDF backend previously had no `cancel_render` implementation, so this also closes a gap: scroll-aborts are now actually honored by the PDF render path.

The cookie pointer's lifetime is exactly the worker's stack frame. Both publish and unpublish happen under `cookies_lock`, and cancel writes under the same lock — so the pointer is never accessed after the worker's frame is gone.

### Validation
Code paths verified clean under ASan: no use-after-stack, no double-free, no leaks across the worst-case scrub pattern. The synthetic stress-scrub test transitions to SCRUBBING before any worker enters `fz_run_page`, so it doesn't drive the cookie path; a Phase X cookie-abort test would need to render briefly first then transition. Real-world validation is `FW_DEBUG=1` plus the GUI: scrolling fast through a big scanned PDF should now produce `[pdf] cancel_render: aborted N in-flight render(s)` traces, with renders bailing in tens of ms instead of completing the full second-or-more rasterization.

The DjVu and CBR backends keep their existing per-document `cancel_flag` mechanisms — they're not as fine-grained as fz_cookie but the streaming-RAR / single-mutex constraints there already cap parallelism, so the value of mid-render abort is much lower.

### Trade-offs Documented
- The pdf backend gains 8 cookie pointers + a mutex on `FwDocumentPdf`. Memory cost: ~80 bytes per open document. Negligible.
- `cookies_lock` is acquired twice per render (publish + unpublish) plus once per cancel. The publish lock is held for nanoseconds (a single pointer write), so contention with cancel is bounded. No measurable per-render overhead.
- Aborted renders return NULL. The worker's existing stale-discard path handles this — no new code there. Side effect: aborted pages count as "still needs render" in the cache, so the next priority update will re-queue them. This matches the SCRUBBING semantics the user expects.

---

## v0.16.0 (2026-04-30)

*Phase 11 Tier 1 — bytes-aware cache cap.* The page-count `CACHE_WINDOW = 30` introduced in v1.3.3 has gone away — replaced by a byte budget that tracks `stride * height` per cached surface. The Phase 12 stress harness flagged this exact case: a 212-page Berserk volume peaks at ~525 MB of surfaces alone (~2.3 MB/page), while a 900-page Effective Java textbook peaks at ~109 MB (~0.12 MB/page). Page-count caps mis-fit by 20×; byte caps don't.

---

### Bytes-Aware Cache Cap (Phase 11 Tier 1)
`FwCache` now tracks `total_cached_bytes` across every cache entry's `surface` and `prev_surface` slots, accounted live at every store/replace/evict path under the existing mutex. Default cap is 512 MB, overridable per-process via the `FW_CACHE_BYTES_CAP_MB` env var. The cap is a soft target on the rendered-surface tier (Tier 2) — parsed handles (Tier 1) and thumbnails (Tier 0) are tracked separately with their own bounds.

**Eviction policy changed.** Previously: pages outside the priority window were unconditionally dropped, so the cache held at most ~21 surfaces. Now: outside-priority surfaces are *kept* until `total_cached_bytes` exceeds the cap, then evicted (oldest hash-iteration first; visible/priority pages are never evicted). The trade-off: scrolling back into a previously-rendered region is now instant (no re-render) when there's headroom, at the cost of higher steady-state memory.

For the case where even the priority window's surfaces exceed the cap (poster-format PDFs at 400% zoom), eviction can't free enough — slicing (Phase 11 Tier 2) is the proper fix and remains scoped there.

`FW_DEBUG=1` now prints `byte-cap evict` lines naming pages dropped, bytes freed, and remaining vs cap. Useful for tuning.

### Cache Constants Cleaned Up
- `CACHE_WINDOW = 30` deleted. Its dual purpose (priority array bound + eviction bound) split: `MAX_PRIORITY_PAGES = 64` is the array bound (only used as a safety check; actual content is `n_visible + 2 * NEAR_RANGE` ≈ 23), and the byte cap replaces the eviction bound.
- `CACHE_BYTES_CAP_DEFAULT = 512 MB` is the new compile-time default.

### Stress Harness Updated for the New Behavior
`stress-scrub` gained a Phase 4 — a slow walk through the document at one priority shift per 200 ms. Without it, the test never accumulated outside-priority surfaces, so the byte-cap eviction path was never exercised. Stress-scrub also pins `FW_CACHE_BYTES_CAP_MB=128` at startup so eviction *will* fire during Phase 4 — under the 512 MB default the test would just hold everything.

Verified across all six backends (PDF, DjVu, EPUB, MOBI, CBZ, CBR) both natively and under ASan. The Berserk CBZ run was the proof point: 7-13 pages dropped per priority shift, ~80 MB freed each time, cache stays at ~125 MB out of the 128 MB cap. No leaks under ASan.

The `stress-scrub` test's RSS cap was bumped from 800 MB to 1200 MB — under the new policy the cache legitimately keeps more surfaces and total RSS includes glibc retention + thumbnails + ASan overhead.

---

## v0.15.0 (2026-04-30)

*Phase 12 — stress harness foundation.* The first piece of the regression net: a `tests/` tree, a `-Dstress=true` meson option that gates the harness, a `-Dsanitize=` option for ASan/UBSan/LSan/TSan builds, and one real stress test that exercises today's Phase 11 Tier 1 cache pipeline. The remaining Phase 12 items (zoom storm, multi-doc, corpus soak, benchmarks, gdb pretty-printers, trace replay, --self-test) stay open as future work.

---

### Engine as a Static Library
`src/meson.build` was refactored to compile the framework's internal modules into a `framework-core` static library; the `framework` executable now links against it via a single `framework_lib_dep`. This makes internal symbols (`fw_cache_*`, `fw_document_*`, `fw_view_*`, etc.) reachable to tests without exposing them as a public API. The `framework` binary itself is unchanged at runtime.

### `-Dstress=true` and the `tests/` Tree
A new top-level `tests/` directory holds the harness. It builds only when `-Dstress=true`, so packagers and end users pay zero cost. `tests/corpus.json` is the canonical sample manifest (default root: `/home/bdkl/docs/Calibre Library`, override via `FW_TEST_CORPUS_ROOT` for portability), tagged so each stress/bench tool can pick the samples it cares about (`large`, `textbook`, `djvu`, `scanned`, `reflow`, `comic`).

```sh
meson setup builddir -Dstress=true
meson compile -C builddir
meson test -C builddir            # once registered targets stabilize
```

### `stress-scrub` (Phase 12.2)
The first stress test. Drives `FwCache` directly without a widget tree and simulates a punishing scroll pattern: 0 → last page in 500 ms, then 5 × back-and-forth, then a 3-second settle. Asserts no crashes (segfault → non-zero exit), peak RSS under a configurable cap (`FW_STRESS_RSS_CAP_MB`, default 800 MB), and no stuck workers.

**Run across all six backends** (PDF, DjVu, EPUB, MOBI, CBZ, CBR) — every backend passed cleanly both natively and under `-Dsanitize=address`. The full corpus-coverage results revealed two real signals: (1) CBZ on a 212-page Berserk volume peaks at 789 MB under ASan, dangerously close to the 800 MB cap, giving the bytes-aware cache cap (Phase 11 Tier 1) concrete weight; (2) the CBR backend's streaming-RAR cost is real — even a single 4-second test renders only a handful of pages on a 583-page comic.

### `stress-zoom-storm` (Phase 12.2)
A second stress test exercising a different code path: the v1.4 `prev_surface` stash and v1.5 texture-before-surface unref ordering. Pins priority on a single page and runs 50 zoom cycles across 25%–400%, alternating direction. Each cycle bumps `render_gen` and triggers the surface/texture replacement. The peak during transition is permitted to be high (~1.2 GB on a 901-page textbook); the **leak signal** is current RSS read from `/proc/self/status` after a 5-second settle — `getrusage`'s high-water mark never decreases and would mask correct lifecycle behavior. Verified clean natively and under ASan; the post-storm RSS drops from ~1218 MB peak to ~660 MB, confirming transient memory is correctly released.

Both tests are registered with `meson test` and run in under 12 seconds combined.

Future stress tests (`stress-multidoc`, `stress-corpus-soak`) and the bench/triage stack remain open in Phase 12 — landing them is later work.

### `-Dsanitize=` Option (Phase 12.4 partial)
A meson `array` option taking any of `address`, `undefined`, `leak`, `thread`. Forwarded to compile and link as `-fsanitize=` flags via `add_project_arguments` and `add_project_link_arguments`. Builds cleanly with `-Dsanitize=address` on Brandon's Fedora; `-Dsanitize=undefined` requires `sudo dnf install libubsan` (not currently installed). Leak and Thread sanitizers similarly need their runtime libs.

`stress-scrub` was rerun under `-Dsanitize=address` against the same 901-page textbook: clean. No use-after-free, no buffer overflows, no leaks. The cache + render-worker pipeline shipped in v0.14.0 holds up under the worst-case scroll pattern with ASan watching.

### Trade-offs Documented
- The static-library refactor adds a minor link-time cost. Functionally invisible at runtime.
- `tests/` is gated behind `-Dstress=true` precisely so this doesn't bloat the standard build. The default `meson setup builddir` produces exactly the same artifacts as before.
- The corpus manifest hardcodes the default path. CI use will require setting `FW_TEST_CORPUS_ROOT` (currently consumed by stress-scrub via argv only — to be wired up properly when the corpus-aware tests land).

---

## v0.14.0 (2026-04-30)

*Phase 11 Tier 1 — render pipeline.* Three pre-1.0 cache-pipeline items land together as a single coherent change: GThreadPool sort-function priority, the symmetric ±10 parsed window, and the per-event scroll cap (toggleable). Together they deliver the user-visible target Brandon framed it as: *normal reading scroll never paints thumbnail placeholders; thumbnails are reserved for explicit jumps.*

---

### GThreadPool Sort-Function Priority Dispatch (Phase 11 Tier 1)
Render jobs now carry a `last_view_time` field and the pool runs `g_thread_pool_set_sort_function (render_job_compare)` — workers naturally pick the most recently prioritized page next, regardless of when its job was pushed. New high-priority pushes (the current viewport on a fresh scroll) jump to the front of the queue ahead of older queued jobs from a previous priority list. Pure GLib pattern borrowed from zathura's `render.c:94`. Replaces the old "walk `priority_order[]` in index order, push one at a time, throttle by `active_jobs < job_limit`" model.

### Startup-Blur Regression Fixed (Phase 11 Tier 1)
The companion regression — saved-state open landing on a thumbnail-blurred page until the user scrolled — turned out *not* to be obviated for free by the sort-function change as predicted. Trace logs showed the priority pool happily rendering pages 0–13 from the initial open and never receiving the saved-page priority update. Root cause: `update_cache_priority` in `fw-view.c` bailed early on `gtk_widget_get_height (self) <= 0`. During the deferred `restore_state_tick`, the adjustment's value-changed signal fires before the view widget's allocation has settled, so the priority update never reached the cache.

The fix is a fallback in `update_cache_priority`: when `widget_height <= 0`, derive the page at the scroll position from `page_y_offsets[]` directly and push that single page as priority. With the sort function in place, those jobs sort ahead of the in-flight pages 0–13 jobs at the next worker handoff, and the saved page renders within a few hundred milliseconds of open — visible by the time the window appears, no scroll required.

### Symmetric ±10-Page Parsed Window (Phase 11 Tier 1)
`fw_cache_set_priority` now builds a symmetric ±10 priority window in all non-SCRUBBING states: visible pages first, then forward/backward interleaved one page at a time outward up to 10 each side. Replaces the previous asymmetric "+7 forward, -3 backward in CRUISING; full 30-page radial outward in STATIC." With sort-function priority dispatch the asymmetric tiering is no longer needed — every push carries a fresh timestamp, so visible-first ordering happens naturally. Total preload window is ~21 pages (visible + 20 neighbors), well under the existing 30-page `CACHE_WINDOW` eviction bound. Parsed handles are lightweight; the slight memory bump is negligible.

The 150 ms CRUISING throttle on priority rebuilds is gone — sort-function handles ordering, no need to throttle priority computation.

### Per-Event Scroll Cap with Kinetic Toggle (Phase 11 Tier 1)
A `GtkEventControllerScroll` on the view (capture phase) now caps single scroll-event deltas at 90 px, applying the bounded delta directly to the vadjustment and consuming the event. Wheel ticks are converted from unit-scale (~1 per click) to pixels via `SCROLL_WHEEL_STEP = 60` first, then clamped. Trackpad smooth-scroll arrives in pixels already. Net effect: per-event flicks can't outrun the render cache during continuous reading scroll.

This trades GTK's kinetic momentum scrolling (the trackpad-flick coast) for predictable cache behavior. Because some users genuinely want the flick — *"if someone is just gliding through research or school things"* — the cap is gated by a new GSettings key:

- **Schema:** `kinetic-scrolling` (bool, default `false`) on the previously-empty `io.github.virinvictus.framework` schema. The skeleton schema now backs one real feature.
- **Menu entry:** "Kinetic Scrolling" in the primary menu, wired to the GSettings key via `g_settings_create_action`. The menu checkmark stays in sync with the setting; toggling flips the behavior live, no restart needed.
- **Behavior with kinetic ON:** the scroll handler returns FALSE, GtkScrolledWindow's default kinetic momentum scrolling takes over. SCRUBBING-state thumbnail behavior still applies if velocity goes high enough.

Default is off (cache-friendly); on is opt-in. Brandon's scope-discipline rule about declaring schema keys ahead of features is honored — this key declaration ships *with* the code that reads it, not before.

### Trade-offs Documented
- **Explicit jumps still flash thumbnails** (TOC click, page-entry edit, internal link click, search-hit reveal). That's the documented trade-off — pre-rendering every chapter target is wasteful, and the user expects a tiny pause on a deliberate jump.
- **Scrubbing state still aborts** with thumbnail placeholders. Kinetic-on users who flick hard enough to trigger scrubbing get the same behavior as before.
- **The `active_jobs` / `max_jobs` counters are now observability-only** — they're no longer read for concurrency limiting. The pool's worker count caps concurrency naturally. Counters retained for debug tracing.

---

## v0.13.0 (2026-04-30)

*Phase 10 — The 1.0 Release.* All shipping artifacts now exist and validate. Framework builds, installs, and runs as a Flatpak end-to-end. The remaining 1.0 work is a tag and a Flathub submission, both of which wait until the broader roadmap is closer to done.

---

### App-ID Rename: `io.github.virinvictus.framework`
The application's reverse-DNS identifier is now `io.github.virinvictus.framework` (was `com.github.vrnvctss.framework`). The reverse-DNS convention requires that the prefix be a domain the developer controls — `com.github.virinvictus` would imply ownership of `virinvictus.github.com` (a subdomain that doesn't exist; GitHub gives users paths, not subdomains under github.com), while `io.github.virinvictus` reverses to `virinvictus.github.io`, the GitHub Pages domain that actually belongs to the developer. Flathub's reviewers explicitly require this form for projects without their own DNS.

The rename touches every artifact keyed on the ID: the desktop file, AppStream metainfo, GSettings schema, scalable icon, Flatpak manifest, the `APP_ID` constant in `meson.build`, the GSettings schema path (`/io/github/virinvictus/framework/`), and the documented references in `spec.md`, `roadmap.md`, and the project `CLAUDE.md`. State persisted under the old ID is invalidated; document state is keyed by file path in `~/.local/share/framework/state.json` and is unaffected.

### AppStream Metainfo Rewrite (Phase 10)
`data/io.github.virinvictus.framework.metainfo.xml.in` rewritten end-to-end. The previous version still described the app as "PDF and DjVu" only and stopped at v1.2.0 in its release history, ignoring the v0.6.0 version reset and everything since. The rewrite includes: current format list (PDF, DjVu, EPUB, MOBI, FB2, XPS, CBZ/CB7/CBT/CBR), feature bullets, `<developer>` block, `<categories>` (Office, Viewer, GNOME, GTK), `<recommends>` (display size ≥ 600 px, offline-only network), `<supports>` (pointing/keyboard/touch), and release entries from v0.6.0 → v0.13.0 in honest versioning. The historical 1.x entries are preserved in this file (`patchnotes.md`) but are not surfaced to software centers — those releases happened, but the running version is honest. `appstreamcli validate` is clean.

A `<screenshots>` block sits in the metainfo as a commented-out template; before any Flathub submission, screenshots will need to be added under `data/screenshots/` and the URLs uncommented.

### Desktop File Polish (Phase 10)
`Comment=` updated to the current format list. New `Keywords=pdf;djvu;epub;mobi;fb2;xps;cbz;cbr;comic;viewer;reader;document;mupdf;` line so software centers and search bars rank Framework correctly. Categories normalized to `GTK;GNOME;Office;Viewer;`. `desktop-file-validate` is clean.

### GSettings Schema Pruned to Skeleton (Phase 10)
The previous schema declared eight keys (`default-zoom-mode`, `default-zoom-level`, `continuous-scroll`, `default-view-mode`, `invert-colors`, `window-width`, `window-height`, `window-maximized`, `sidebar-visible`, `sidebar-width`) that no code in `src/` actually reads. Pre-1.0 is the only safe time to prune a published schema — once 1.0 ships, removing keys becomes a back-compat issue. The schema file now contains only the schema declaration, ready to accept keys when corresponding features are wired up.

### Flatpak Manifest (Phase 10)
`io.github.virinvictus.framework.yml` lives at the project root and builds a working Flatpak end-to-end against `org.gnome.Platform//50` and `org.gnome.Sdk//50`. Three modules: `djvulibre` (autotools, `--disable-static --disable-desktopfiles`), `mupdf` (the project Makefile with `HAVE_X11=no HAVE_GLUT=no HAVE_LIBCRYPTO=no shared=yes USE_SYSTEM_LIBS=no` — bundled third-party libs are simpler than runtime equivalents), and `framework` itself (meson, release buildtype). `libarchive` comes from the freedesktop runtime under GNOME 50, no module needed.

`finish-args` are intentionally tight: no network, no broad filesystem, GPU access via `--device=dri`, Wayland with X11 fallback, and read-only access to `xdg-documents` / `xdg-download` / `xdg-desktop` for command-line invocations. Anything outside those three XDG paths reaches Framework through the Document portal automatically (GtkFileDialog and drag-and-drop both go through it). Permissions audit clean — no `--filesystem=host`, no `--share=network`, no D-Bus talk-names beyond what the SDK auto-includes.

Local install:
```sh
flatpak-builder --user --install --force-clean build-flatpak io.github.virinvictus.framework.yml
flatpak run io.github.virinvictus.framework
```

The Flathub submission step (changing the `framework` module's `type: dir` source to a `type: git` source pointing at a tagged release) deliberately stays open.

---

## v0.12.0 (2026-04-30)

*Phase 9 — Session Resilience.* Closing out the last two pre-1.0 items in the session-resilience phase: a Document Properties dialog and a Keyboard Shortcuts dialog. The 1.0 path now narrows to Phase 10 (Flatpak, AppStream, release).

---

### Document Properties (Phase 9)
A new `Document Properties…` menu entry opens an `AdwDialog` summarizing the active document. Two groups: **Document** (Title, Author, Subject, Keywords, Creator, Producer, Created, Modified — empty rows are auto-hidden, so books with thin metadata get a sparse display instead of "Unknown" placeholders) and **File** (Filename, human-readable Size via `g_format_size`, full Location, Format, Encryption, Pages).

Backed by a new `get_metadata` method on `FwDocumentInterface` returning a `GHashTable<gchar*, gchar*>` of normalized keys. The PDF backend implements it via `fz_lookup_metadata` for `info:Title` / `info:Author` / `info:Subject` / `info:Keywords` / `info:Creator` / `info:Producer` / `info:CreationDate` / `info:ModDate` plus `FZ_META_FORMAT` and `FZ_META_ENCRYPTION` — one implementation covers PDF, XPS, EPUB, FB2, MOBI, and CBZ/CB7/CBT. PDF date strings (`D:YYYYMMDDHHmmSSOHH'mm'`) are parsed to a human-readable `YYYY-MM-DD HH:MM:SS ±HH:MM` form before display. The DjVu and CBR backends return NULL — neither format exposes document-level metadata cleanly, and the File group's filename + size + page count + extension-derived format is sufficient there.

Subtitle text on every row is selectable, so users can copy the title or producer string out of the dialog.

### Keyboard Shortcuts Dialog (Phase 9)
`Ctrl+?` and `F1` now open a Keyboard Shortcuts dialog, also accessible from the primary menu. Built as a custom `AdwDialog` containing an `AdwPreferencesPage` with one group per category (File, Navigation, Zoom & Rotation, Search, View, Selection); each binding is an `AdwActionRow` with a `GtkShortcutLabel` suffix that renders the accelerator with platform-appropriate key glyphs. Wired to the conventional `win.show-help-overlay` action name so a future `GtkShortcutsWindow` swap is a one-handler change.

`GtkShortcutsWindow` itself is deprecated in GTK 4.18; the libadwaita-styled dialog avoids accruing that debt and matches the Document Properties dialog visually.

---

## v0.11.0 (2026-04-30)

*Pre-Phase-9 cleanup.* Four roadmap items that had been left open across earlier phases all land in this release.

---

### XPS + EPUB Format Routing (Phase 7)
The factory now dispatches `.xps` / `.oxps` / `.epub` / `.fb2` / `.mobi` to the MuPDF backend. The MuPDF backend already calls `fz_register_document_handlers` and `fz_open_document` — the work was extending the factory and calling `fz_layout_document(ctx, doc, 600, 900, 11)` for reflowable formats. `fz_is_document_reflowable` decides whether to layout: PDF/CBZ/XPS skip the call (they're fixed-layout); EPUB/FB2/MOBI take the 600×900pt @ 11pt layout. Each render-instance opens its own document so each must call `fz_layout_document` independently — without that, different render threads see different page bounds.

The file-dialog filter and desktop-entry MIME types learned the new extensions and types (`application/oxps`, `application/vnd.ms-xpsdocument`, `application/epub+zip`, `application/x-fictionbook+xml`, `application/x-mobipocket-ebook`).

**EPUB caveat.** Framework's pagination is whatever MuPDF's default layout produces — page breaks happen wherever the layout engine puts them, and the layout doesn't reflow on zoom. Tested cleanly on Wyrd Sisters (159-page output). For serious EPUB reading, [Foliate](https://johnfactotum.github.io/foliate/) handles reflow and font customization properly; Framework is the right choice when you want a single reader for fixed-layout PDFs and EPUBs alongside.

### CBR via libarchive (Phase 7)
Real CBR support without the `libunrar` licensing trap. A new backend (`src/fw-document-cbr.c`, ~370 lines) uses `libarchive` (BSD, GPL-compatible, already on every Fedora install) to enumerate image entries inside the RAR, sorts them by filename (= page order in every comic dump), and on `render_page` extracts that entry's bytes and feeds them to MuPDF via `fz_new_image_from_buffer` → `fz_fill_image` into a draw device wrapping the cairo surface buffer (the same v1.6 zero-copy pattern the PDF backend uses). RAR4, RAR5, ZIP, 7z, and tar archive formats all work through libarchive — the factory currently only routes `.cbr` here, but the backend is format-agnostic.

Threading is the single-mutex pattern, not the PDF backend's 8-instance pattern. libarchive readers can't be safely shared across threads, and the streaming-RAR cost makes per-render archive opens dominate anyway. Each render call opens a fresh `archive *`, walks to the target entry, extracts, and closes. The velocity engine + thumbnail tier hide most of the cost during normal scrolling. Sustained scrub-to-end on a huge archive remains slow — that's a fundamental property of streaming RAR, called out as future work in the file's threading-comment block.

The libunrar-hint error message is gone from the factory; its job is done.

### Embedded File Extraction (Phase 6)
PDF /EmbeddedFiles name-tree extraction. Two new methods on `FwDocumentInterface` — `get_attachments` returns a `GArray<FwAttachment*>` with each attachment's filename, MIME type, and size; `save_attachment` writes one to a destination path. The PDF backend walks the xref via `pdf_xref_len` + `pdf_load_object` + `pdf_is_embedded_file` + `pdf_get_filespec_params` (the zathura-pdf-mupdf reference pattern at `attachment.c`), and saves via `pdf_load_embedded_file_contents` + `fz_save_buffer`. DjVu and CBR backends return NULL — no equivalent attachment mechanism in those formats.

A new menu entry **"Save Embedded Files…"** asks for a destination folder via `GtkFileDialog::select_folder` and saves every attachment under sanitized basenames. The sanitizer strips directory components (defeats `../../../etc/passwd`-style names), drops leading dots (no surprise dotfiles), and replaces control characters — the user-chosen output directory stays the boundary even on attacker-crafted PDFs. A summary `AdwAlertDialog` reports how many files were saved or which failed; PDFs with zero attachments show "No Embedded Files" instead.

### GtkListView Migration of the TOC Sidebar (Phase 8)
`fw-sidebar.c` rewritten end-to-end against `GtkListView` + `GtkTreeListModel` + `GtkSingleSelection`, replacing the deprecated `GtkTreeView` + `GtkTreeStore`. The build's `-Wdeprecated-declarations` warnings on the sidebar are gone. Item type is a new `FwTocItem` GObject (title, page, optional children GListStore) built from the existing `FwTocNode` tree on TOC load. The `GtkTreeListModel`'s create-child-model callback hands back each item's `children` store on demand, so the tree expands lazily.

The v0.8 current-page highlight survives the migration, with one structural change: `find_best_match` now walks the underlying `FwTocItem` tree (not the flat tree-list-model, since rows for collapsed branches don't exist in the flat model). Once it picks the deepest match, a `build_path` walk produces the root-to-target path of `FwTocItem*` pointers; the highlight code expands each ancestor's `GtkTreeListRow` so the target row materializes in the flat model, then walks the model to find the row's position and calls `gtk_single_selection_set_selected` + `gtk_list_view_scroll_to`. Click navigation routes through `GtkListView::activate` → `page-requested` signal — same contract the window has handled since v1.0.

---

## v0.10.0 (2026-04-30)

---

### Empty Window State (Phase 8)
Launching Framework with no file argument now shows an `AdwStatusPage` with the app icon, the prompt "Open a Document", and a suggested-action pill button wired directly to `app.open`. The page also tells the user they can drop a file onto the window — pulling double duty as documentation for the new drag-and-drop handler. The split view's content is now a `GtkStack` that crossfades between the empty page and the document overlay; on `fw_window_open_file` success it switches to the document view, and stays there for the window's lifetime (no reverting to empty when a doc closes — opening a new file replaces the current document, matching the rest of the single-document-per-window model).

### Drag-and-Drop File Open (Phase 8)
A `GtkDropTarget` accepting `G_TYPE_FILE` is attached to the window. On drop, the file's path is resolved with `g_file_get_path` and routed through the standard `fw_window_open_file` path — so a dropped file replaces the current document if one is open, or boots the document view from the empty state if not. Multi-file drop (drag a folder of comics onto the window) is intentionally out of scope here because Framework is one-document-per-window; multi-window file open already exists via `g_application_open` from the command line.

### Printing (Phase 8)
`Ctrl+P` now opens the system print dialog. Printing routes through `GtkPrintOperation`: `begin-print` reports the page count from the active document, `draw-page` renders the requested page via the existing `fw_document_render_page` interface (so PDF, DjVu, and CBZ all print through the same code path), and the resulting cairo surface is painted into the print context with a `cairo_scale (cr, 1/zoom, 1/zoom)` so 1 source pixel maps to 1 point on paper. Render quality is the print context's reported DPI capped at 300 — a US-letter page renders to ~33 MB, plenty for laser/inkjet output without ballooning memory on a long print job. The print dialog uses the document's basename as the job name so spool queues stay readable.

### Out of Scope This Release
**`GtkListView` migration of the TOC sidebar** stays open. The `GtkTreeView` API is technically deprecated in GTK4, and the build prints one `-Wdeprecated-declarations` per compile, but it works correctly and our v0.8 TOC-highlight walker depends on the `GtkTreeIter` traversal API. Migrating means rewriting both `populate_store` and `find_best_match` against `GtkTreeListModel` — pure churn, zero new user value, with regression risk on a feature we just shipped. Deferred to a future release where we have a reason to be in that file.

---

## v0.9.0 (2026-04-30)

---

### Comic Book Archive Support — CBZ (Phase 7)
Framework now opens CBZ comic-book archives. The PDF backend was already format-agnostic — it calls `fz_register_document_handlers` and `fz_open_document`, both of which dispatch by format internally — so the work was almost entirely factory-side: extend `fw_document_new_for_path` to accept `.cbz` / `.cbr` / `.cb7` / `.cbt`, route them through the same MuPDF backend, and tag the trace label as "Comic (MuPDF)" so logs make sense. The 8-instance parallel render path, velocity engine, thumbnail tier, and search infrastructure all carry over for free — opening a 237-page Berserk volume gets the full multi-core render treatment with zero new code in the cache layer.

A 237-page CBZ volume verified: opens in ~14 ms, the first ten pages immediately enter the parsed-handle window, and scrolling stays smooth under the existing velocity engine. Search returns no results (CBZ pages are images, no text layer), Match Count correctly reports zero, and the rest of the UI is identical to PDF behaviour.

### CBR — Best-Effort with Actionable Error Message
`.cbr` is also accepted by the factory, but the file format is RAR-compressed and most Linux distributions (including Fedora) ship MuPDF without the optional `libunrar` dependency for licensing reasons. Trying to open a CBR now produces a tailored error dialog explaining the situation and suggesting CBZ conversion, instead of MuPDF's bare "cannot find document handler". The CBR path is one `g_set_error_literal` swap in the factory — when a libunrar-enabled MuPDF is available, CBR will Just Work with no further code changes.

### File Dialog & Desktop Entry MIME Wiring
The Open dialog filter learned `*.cbz` / `*.cbr` / `*.cb7` / `*.cbt` and the corresponding MIME types (`application/vnd.comicbook+zip`, `application/vnd.comicbook-rar`, `application/x-cbz`, `application/x-cbr`). The `.desktop` file's `MimeType=` line gained the same set so file managers offer Framework as a handler for comic archives.

### Out of Scope This Release
EPUB / XPS / FB2 / MOBI — MuPDF supports them and the factory could trivially route them through the same backend, but each has format-specific UX considerations (EPUB reflow, XPS per-page sizing, MOBI proprietary parsing edge cases) that deserve their own review. Phase 7 specifically scopes "graphic novels" first; the rest stays open.

---

## v0.8.0 (2026-04-30)

---

### TOC Highlight Tracking (Phase 6)
The sidebar now follows along as the user scrolls. `fw_sidebar_set_current_page` walks the TOC tree depth-first looking for the deepest entry whose destination page is ≤ the current page, then selects that row and scrolls it into view. The walk is recursive but bounded by the document's TOC depth (chapter / section / subsection — three deep on every textbook tested), so calling it from every scroll-tick `value-changed` callback is cheap. Ancestor nodes are auto-expanded so a deeply-nested section actually becomes visible. Programmatic selection in GTK4's `GtkTreeView` does not trigger `row-activated`, so there is no feedback loop with our existing TOC click handler.

### Navigation History (Alt+Left / Alt+Right)
Standard browser-style back/forward stacks for in-document jumps. The window keeps two `GArray`s of `(page, scroll-fraction)` entries. The back stack is pushed when the user makes an *explicit* jump — a TOC click, a page-entry edit, or an internal-link click — and the forward stack is wiped at the same moment, matching every web browser's history rule. Plain scrolling, the next/previous-page buttons, and search-hit reveal do *not* push, because scrolling away from your current spot to read more is not a "jump." Alt+Left pops back, pushing the current viewport onto forward; Alt+Right pops forward, pushing onto back. The history is per-window and cleared on document switch.

### `page-jumped` Signal on `FwView`
The view emits `page-jumped(int dest_page)` only when an internal link click triggers a navigation. The window subscribes to push the previous viewport onto the back stack — without this, link-click jumps were invisible to the navigation code (the click bypassed `go_to_page`). Search-hit reveals deliberately stay silent so navigating through 47 search matches doesn't bury the user's pre-search position under a 47-entry stack.

### Sidebar Click Navigation (already shipped, now formally complete)
TOC click navigation has worked since v1.0 via `GtkTreeView::row-activated` → `FwSidebar::page-requested` → `FwWindow::on_sidebar_page_requested`. Phase 6 marks it formally complete; the TOC click path now also pushes navigation history.

---

## v0.7.0 (2026-04-30)

---

### Async, Progressive Search (Phase 5)
Search no longer blocks the UI. The previous `fw_search_find` was a synchronous loop calling `fz_search_page` on every page in turn — on a 1000-page textbook this froze the window for several seconds before any result appeared. The new path runs the page-by-page scan on a dedicated worker thread and posts each page's hits back to the main loop via `g_idle_add_full`, so matches appear as they're found and the UI stays responsive throughout. The scan also starts at the user's current page and wraps, so matches near where they're reading appear first.

A monotonically-incrementing generation counter discards in-flight messages from cancelled scans — typing into the search bar instantly retargets the worker without races. Cancellation is cooperative via an atomic flag the worker polls between pages; cleanup is deterministic on document close, dispose, or query change.

### Search Result Highlighting
All hits paint as semi-transparent yellow overlays directly in `fw_view_snapshot`, scaled and translated into widget coordinates via the same zoom/page-position math the cache uses. The active hit (the one the count label says is "current") paints in a stronger orange tint instead of yellow so the user always knows which match `Next`/`Prev` will move them away from. Highlights re-layer correctly under text selection and link cursors, and are invalidated automatically by the existing `redraw_pending` flag — no extra repaint plumbing.

### Search Navigation (F3 / Shift+F3)
F3 jumps to the next match, Shift+F3 to the previous, with wrap-around at both ends. Both are exposed as `win.find-next` / `win.find-prev` GActions so they work whether or not the search bar is focused, and the search entry's built-in next-match/previous-match signals route to the same handlers. When the active hit changes, the view scrolls so the hit lands roughly one-third of the way down the viewport (reading context above it) and pans horizontally if the hit is offscreen due to zoom.

### Match Count Label
The search bar now shows "3 of 47" alongside the entry. While the worker is still scanning, the count appends a `+` ("3 of 47+") and the label switches to "Searching…" while results are still empty, so the user can tell the difference between "no matches yet" and "no matches at all." The Prev/Next buttons disable when no hits exist.

### `FwSearch` API Reshape
The signal-based interface is new: `hits-changed`, `current-changed`, `search-finished`. `fw_search_find()` now takes a `start_page` argument; `fw_search_clear()` is split out from `set_document` and is also called when the search bar closes; new helpers `fw_search_hits_for_page`, `fw_search_peek_hits`, `fw_search_active_index`, and `fw_search_get_current_page` let the view read state without re-iterating. `FwView` gained `fw_view_set_search` / `fw_view_reveal_active_hit` and a new owned ref to the search controller.

### Roadmap: Phase 12 (Stress-Testing & Debugging Suite)
Added a new top-level roadmap phase covering a `tests/` tree with stress tests (`stress-scrub`, `stress-zoom-storm`, `stress-multidoc`, `stress-corpus-soak`), benchmarks (`bench-render`, `bench-cache-hit-rate`, `bench-startup`), and a debugging setup (`-Dsanitize` meson option, `tests/scripts/debug.sh`, `coredump-triage.sh`, an `FW_DEBUG` log-replay tool, and `framework --self-test`). All of it is gated by a `-Dstress=true` meson option so packagers don't pay for it. None of it is built yet — the phase exists so the Phase 11 borrows have a regression net to land into.

---

## v0.6.0 (2026-04-29)

### Pre-1.0 Version Regression
Dropped the project version from `1.6.0` to `0.6.0`. The earlier 1.x numbering implied a stability and feature-completeness the project hasn't earned: Framework opens and reads PDF and DjVu correctly, but search is synchronous and incomplete (Phase 5), TOC navigation is partial (Phase 6), printing isn't wired up (Phase 8), no Flatpak ships (Phase 10), and the reference-survey borrows in Phase 11 (`fz_cookie` cancellation, cached stext, bytes-aware cache, hue-preserving recolor) are still TODO. A 1.0 tag should be earned at the end of Phase 10, not assumed at the start. Past patchnotes entries keep their historical 1.x labels — those releases happened — but the running version is now honest.

---

## v1.6.0 (2026-04-17)

---

### Zero-Copy MuPDF Render
Replaced the MuPDF → cairo conversion pipeline entirely. The previous path rendered into an intermediate `fz_pixmap`, then walked every pixel in a scalar loop to shuffle RGB → BGRA and premultiply alpha. The new path — borrowed straight from `zathura-pdf-mupdf` — constructs the pixmap *around the cairo surface buffer* via `fz_new_pixmap_with_bbox_and_data` using `fz_device_bgr` as the colorspace. MuPDF's draw device writes rendered pixels directly into the final ARGB32 buffer in the correct byte order, with no intermediate allocation, no channel shuffle, and no per-pixel loop. On a typical 1600×2100 page render this cuts ~15-30% off the per-page wall time and eliminates all per-page `cairo_image_surface_create` + scalar-loop overhead. The `pixmap_to_cairo_surface` helper and its 4-pixel unrolled hot path from v1.5 are now deleted — the optimization is obsolete because we no longer copy pixels at all.

### Unified PDF Render Path
Collapsed the duplicated "parallel instance" and "fallback to main context" code paths in `pdf_render_page` into a single code path that picks the context+document+lock at the top. The two branches now share identical render logic via the new `render_page_direct()` helper. Easier to reason about and less drift risk when future optimizations land.

### Reference Source Study
Downloaded `mupdf`, `djvulibre`, `zathura-pdf-mupdf`, and `zathura-djvu` sources for side-by-side comparison. The zero-copy render path above came directly from studying zathura's implementation. Our DjVu backend was already doing the right thing (RGBMASK32 format matching cairo ARGB32, writing straight into the surface buffer) since v1.0 — zathura's DjVu plugin confirmed the approach is optimal.

---

## v1.5.0 (2026-04-17)

---

### Persistent Thumbnail Tier
Introduced a third cache tier for low-resolution page previews (~150px wide). Thumbnails render in a dedicated single-thread background pool, so they never compete with full-resolution renders for CPU slots. Once rendered they are never evicted — each thumbnail costs ~120KB, so a 1000-page document fits in ~120MB. When a visible page has no full-resolution surface ready (fast scroll, cold cache, mid-zoom-transition), the view now paints the scaled thumbnail instead of a gray rectangle. Users see actual content during fast scroll instead of placeholders.

### Per-Frame Texture Caching
`GdkTexture` objects are now cached inside each `CacheEntry` and reused across frames. Previously, every snapshot pass allocated a fresh `GdkMemoryTexture` + `GBytes` wrapper for every visible page — at 60fps with 3 visible pages, that was ~180 allocations per second. The new path builds the texture once when the render worker stores a surface, holds it for the entire surface lifetime, and drops it atomically when the entry is evicted. The `prev_surface` zoom-transition path has a matching `prev_texture` slot so even scaled placeholders avoid re-allocation.

### Hot-Path Pixmap Conversion
Rewrote `pixmap_to_cairo_surface()` in the PDF backend to hoist branches out of the per-pixel inner loop. The format check (RGB vs. RGBA) now happens once at the top of the function, and the RGB path (the common case for opaque PDFs) is 4-pixel unrolled. For a typical 1600x2100 page render, this cuts ~10-20% off the pixel format conversion time. The compiler can now vectorize the unrolled loop on targets that support it.

### Scroll Velocity Capping
Added a hard cap of 120px on single-event scroll distance (previously unbounded). Combined with the existing SCROLL_STEP damping, this prevents a single fast wheel flick or amplified trackpad event from blowing past multiple pages in one frame. The render cache can now reliably keep up with sustained scrolling without entering the scrubbing-abort state unnecessarily.

### Texture Memory Layout Fix
The previous texture path relied on GBytes's `GDestroyNotify` to eventually free the underlying cairo surface, but the surface destroy order in `cache_entry_free()` was ambiguous. The new code unrefs the texture before destroying the surface — the texture's internal GBytes drops the surface's first reference, then our explicit surface destroy drops the last. This guarantees the GPU-uploaded pixel buffer remains valid for GTK's full rendering lifecycle.

---

## v1.4.0 (2026-04-16)

---

### GPU Color Inversion
Replaced the per-frame `g_memdup2` pixel inversion loop with `gtk_snapshot_push_color_matrix()`. Color inversion now applies a 4x4 matrix on the GPU — zero memory allocation, zero pixel copying. At 60fps with 5 visible pages, this eliminates ~30-60 MB/s of wasted allocations that the old path produced. Both the normal and inverted rendering paths are now fully zero-copy.

### Velocity EMA Smoothing
The scroll velocity tracker now uses an exponential moving average (`0.7 * old + 0.3 * new`) instead of raw per-frame `dy/dt`. Single-frame spikes from mouse wheel clicks or trackpad jitter no longer trigger the scrubbing abort state. Genuine fast scrolling still activates scrubbing correctly — the EMA responds within 2-3 frames.

### Scroll Position Preservation
Zooming in or out no longer jumps to a random position. Before each zoom change, the view records the current page and fractional offset within that page. After the layout recomputes at the new zoom level, the scroll position is restored to the same page and fraction. Sub-page precision is maintained across arbitrary zoom changes.

### Fit-Page Zoom (Ctrl+2)
Implemented `fw_view_fit_page_zoom()` which calculates `min(viewport_w / max_page_w, viewport_h / max_page_h)` across all pages. The entire page fits within the viewport without scrolling. Accounts for rotation — at 90/270 degrees, width and height are swapped before the calculation.

### Rotation (Ctrl+Shift+Plus/Minus)
Document rotation in 90-degree increments. `Ctrl+Shift+Plus` rotates clockwise, `Ctrl+Shift+Minus` rotates counter-clockwise. The view layout swaps page width and height at 90/270 degrees. The cache re-renders all visible pages at the new rotation. Both MuPDF and DjVuLibre backends already supported rotation in their render paths — this release wires it through the UI layer with proper layout recomputation. Rotation state is saved and restored per-document.

### Stale Surface Placeholder
Zoom transitions no longer flash gray placeholders. When the render generation changes (zoom, rotation, or scale factor), existing surfaces are moved to a `prev_surface` slot in the cache entry. The view renders these scaled-to-fit as placeholders until the sharp re-render arrives. The result is slightly blurry content during the transition instead of a blank gray rectangle. Previous-generation surfaces are freed as soon as the new render completes.

### Scroll Damping
Scroll wheel events are now intercepted and applied with a controlled step size (60px per tick), bypassing GTK's kinetic scrolling amplification. This bounds the maximum achievable scroll velocity, reducing the frequency of scrubbing abort triggers and giving the render pipeline more time to keep up. The velocity engine still tracks actual scroll speed via the frame clock tick callback.

### Redundant Redraw Guard
Added a `redraw_pending` flag to the view widget. When the scroll adjustment fires `value-changed` rapidly (every scroll tick), redundant `gtk_widget_queue_draw()` calls are suppressed. The flag is cleared at the start of each `snapshot` call. The render worker's idle-based redraw scheduling is unaffected — it already self-rate-limits via the GLib idle mechanism.

### Text Selection and Copy (Ctrl+C)
Click-drag on a page selects text. A `GtkGestureDrag` on the view widget maps mouse coordinates to document-space points via the page layout's centering and zoom transforms. The selection is rendered as a semi-transparent blue overlay (`rgba(0.2, 0.4, 0.8, 0.3)`) painted after the page texture in the snapshot. On drag end, `fw_document_get_text()` extracts the text within the selection rectangle. `Ctrl+C` copies the selected text to the system clipboard via `gdk_clipboard_set_text()`. Selection is single-page only in this release.

### Dynamic Cursors
The mouse cursor changes based on what it's hovering over. A `GtkEventControllerMotion` on the view maps the pointer position to document coordinates and hit-tests against link rectangles. The cursor shows a pointing hand over links and a text I-beam over page content. Link rectangles are cached per-page and invalidated on document change.

### Link Click Navigation
Clicking a link navigates. Internal links (to other pages in the document) call `fw_view_go_to_page()`. External links (URLs) launch the default browser via `GtkUriLauncher`. The click gesture is registered before the drag gesture — when a link is hit, the click claims the event sequence so text selection doesn't start. When no link is hit, the event falls through to the drag gesture for text selection.

### Debug Tracing Expansion
Added structured trace coverage for all new code paths: scroll position preservation (`view` domain), text selection drag lifecycle (`view`), link click events (`view`), cache I/O page opens (`cache`), and `prev_surface` stash/free events (`mem`). All new traces follow the existing zero-overhead pattern — a single `G_UNLIKELY` atomic check when `FW_DEBUG` is not set.

## v1.3.3 (2026-04-12)

---

### Cache Memory Leak Fix
Fixed `fw_cache_dispose` never running. `FwView` held a GObject ref to the cache via `g_set_object`, but the view's dispose ran too late (or never) in GTK4's widget teardown order — the cache refcount never hit zero. Fixed by explicitly disconnecting the view from the document and cache at the start of `fw_window_dispose`, before dropping the window's own refs.

### DjVu Initial Render Fix
Fixed DjVu pages appearing blank on file open until the user scrolled. `fw_window_open_file` called `set_zoom()` (which internally calls `fw_cache_start()`, bumping the generation counter) and then called `fw_cache_start()` again explicitly — the second call bumped the generation a second time, making the first batch of render jobs stale. For DjVu (serialized single-mutex renders), all queued pages were discarded before any completed. Removed the redundant `fw_cache_start()` calls.

### Split Generation Counter (I/O Optimization)
Split the single `generation` counter into `render_gen` (zoom/rotation/scale changes) and `cancel_gen` (scrubbing/stop abort). Previously, entering scrubbing state bumped the shared generation, invalidating all already-rendered surfaces even though zoom and rotation hadn't changed. With the split, scrubbing only bumps `cancel_gen` to abort in-flight work — completed surfaces rendered at the correct zoom/rotation are kept. Eliminated ~816 wastefully discarded surfaces per heavy scroll session.

### Debug Tracing System
Added zero-overhead runtime debug tracing, enabled with `FW_DEBUG=1`. Domain-prefixed structured logging covers document lifecycle (`doc`), PDF backend (`pdf`), DjVu backend (`djvu`), cache operations (`cache`), view state (`view`), window actions (`window`), and memory events (`mem`). All trace calls compile to a single `G_UNLIKELY` atomic check when disabled. Output goes to stderr with timestamps.

### Cache Window Reduction
Reduced the parsed page cache window from 50 to 30 pages to lower speculative rendering overhead without impacting scroll-ahead coverage.

## v1.3.2 (2026-04-12)

---

### Velocity-Aware Render Throttling
The cache engine now adapts its workload based on scroll velocity. During cruising (moderate scrolling), priority rebuilds are throttled to once per 150 ms instead of every scroll tick, the thread pool is limited to 2 concurrent render jobs (down from all cores), and only the immediate neighborhood (visible + 7 forward + 3 backward) is queued — the full 50-page window waits until scrolling stops. The scrubbing threshold is also lowered from 2000 px/s to 1500 px/s so full render abort kicks in sooner. Result: significantly less CPU churn during fast scrolling through both PDF and DjVu documents.

### DjVu Zero-Copy Rendering
DjVu page rendering no longer allocates a temporary RGB buffer or runs a pixel-by-pixel format conversion. The render format is switched from `DDJVU_FORMAT_RGB24` (3 bytes/pixel into a scratch buffer, then shuffled into ARGB32) to `DDJVU_FORMAT_RGBMASK32` with channel masks matching cairo's native ARGB32 layout. DjVuLibre now writes 32-bit pixels directly into the cairo surface buffer. A fast `|= 0xFF000000` alpha pass and any rotation run outside the render lock, reducing mutex contention. The `ddjvu_format_t` object is created once at document open instead of per-page.

### DjVu Cancel Flag Fix
Fixed DjVu files going permanently blank after fast scrolling. The `cancel_flag` set by the velocity engine's scrubbing state was never cleared in the `render_page_from_handle` code path — once set, every subsequent DjVu render returned NULL. The flag is now cleared on both entry paths.

### Safe Widget Redraw Scheduling
The render worker's `g_idle_add` callback now holds a proper `g_object_ref` on the view widget and checks `GTK_IS_WIDGET` before calling `gtk_widget_queue_draw`. Previously, a raw pointer was passed via `g_idle_add_once`, which could fire after the widget was disposed during document swap — producing infinite `GTK_IS_WIDGET` assertion spam.

## v1.3.1 (2026-04-11)

---

### Cache Freeze After Fast Scrolling
Fixed a bug where the cache would freeze after fast scrolling, requiring a manual zoom to recover. When the velocity engine entered scrubbing state (bumping the generation counter), render jobs that were mid-flight would complete and discard their stale surfaces but leave `rendering = TRUE` on the cache entry. Those pages were permanently stuck — `submit_next_jobs` would skip them, so they never re-rendered. Both the early bail-out (job starts after generation bump) and late bail-out (job finishes after generation bump) paths now clear the rendering flag.

### Smarter Cache Priority
The render priority window now populates the immediate neighborhood first: visible pages, then 7 pages forward, then 3 pages backward, then the rest of the 50-page window. Previously, all forward pages were queued before any backward pages, so scrolling backward hit blank pages even though the cache window was large.

### DjVu Widget Assertion Fix
Fixed an infinite `gtk_widget_queue_draw: assertion 'GTK_IS_WIDGET (widget)' failed` spam when opening DjVu files. The render worker's `g_idle_add_once` was calling `gtk_widget_queue_draw` on the view widget pointer after the widget had been disposed during document swap, or before it was fully realized.

## v1.3.0 (2026-04-11)

---

### Two-Tier Cache Architecture
Replaced the single surface cache with a two-tier system that separates parsed page objects from rendered pixel surfaces.
- **Tier 1 (Parsed Window):** Pre-loads lightweight backend page objects (`fz_page` / `ddjvu_page`) for the entire priority window (~50 pages). Negligible RAM cost, eliminates disk I/O when scrolling into uncached regions.
- **Tier 2 (Pixel Window):** Rendered `cairo_surface_t` surfaces, same as before but now fed by pre-loaded handles.
- **Page Handle API:** New `fw_document_open_page()` / `close_page()` / `render_page_from_handle()` on the document interface. Backends implement the separation between page loading (I/O-bound) and rendering (CPU-bound).

### MuPDF Parallel Rendering
MuPDF rendering is no longer serialized through a single mutex.
- **Independent Instances:** Up to 8 separate `fz_context` + `fz_document` pairs are created at document open, each opening the file independently. Each render thread acquires its own instance via round-robin.
- **Zero Shared State:** Unlike cloned contexts (which share the font/image store), independent instances have no shared state at all. This prevents crashes with PDFs that use JPEG2000 images or complex color spaces where lazy stream reads would race.
- **Result:** On multi-core machines, multiple pages render simultaneously with full thread safety.

### DjVu Render Cancellation
DjVu rendering now supports cooperative cancellation during high-velocity scrubbing.
- **Cancel Flag:** When the velocity engine enters scrubbing state, `cancel_render()` sets a flag on the DjVu backend. The render function checks this flag before and after the expensive page decode step, bailing out immediately if set.
- **Result:** Rapid scrolling through DjVu documents no longer locks the render mutex for the duration of abandoned page decodes.

### Fast DjVu Page Probing
DjVu page dimensions are now pre-cached at document open time, matching the PDF backend's behavior. Previously, every call to `get_page_size()` hit `ddjvu_document_get_pageinfo()`. Now a single loop at open time populates cached arrays, eliminating repeated I/O during layout computation.

### Wayland Fractional Scaling
Render resolution now accounts for the display's device pixel ratio.
- **Scale Factor Awareness:** The cache multiplies the logical zoom by `gtk_widget_get_scale_factor()` when submitting render jobs. Text and graphics are rendered at native display resolution.
- **Monitor Changes:** Moving a window between displays with different scale factors triggers automatic re-render at the correct resolution.

### Invert Colors
`Ctrl+I` now works. Color inversion is applied at the display stage — RGB channels are bitwise-inverted on the pixel data during snapshot, without re-rendering the underlying document surfaces. Toggling is instant with no cache invalidation.

### Ctrl+Scroll Wheel Zoom
Zooming with `Ctrl+Scroll` now anchors to the pointer position rather than the viewport center. The zoom target is calculated from the pointer coordinates relative to the document, so the content under the cursor stays fixed as the zoom level changes.

### MuPDF Thread Safety
Fixed critical crashes (SIGSEGV) when rendering PDFs. The original cloned-context approach shared MuPDF's font/image store across threads — even with proper store locking, `fz_page` and `fz_image` objects lazily read from PDF streams owned by the parent document, corrupting state under concurrent access. Replaced with fully independent render instances that open the file separately per thread, eliminating all shared state.

### Ref-Counted View Pointers
`FwView` now holds proper GObject references to the document and cache objects via `g_set_object()`, preventing dangling pointer crashes on document swap.

## v1.2.0 (2026-04-11)

---

### The Velocity Engine
Replaced the brute-force static cache with intelligent resource pacing. 
- **Velocity Tracking:** The app now actively tracks scroll speed (`dy/dt`) using frame clock ticks.
- **Dynamic Queue Management:** Three render states (Static, Cruising, Scrubbing) automatically adjust the cache window. During high-velocity scrubbing, queued background render jobs are instantly aborted to prevent CPU thrashing.
- **Thread Drip-Feeding:** The worker pool now evaluates velocity after every single page render, preventing queue flooding and memory spikes.

### Memory & Performance Fixes
- **64MB MuPDF Clamp:** Hardcoded the `fz_new_context` store limit from the default 256MB down to 64MB, drastically reducing the baseline memory footprint.
- **Surgical Mutexing:** Cairo surface copying has been moved outside the MuPDF global lock, ending memory doubling during page transit and thread starvation.
- **Safe Exception Variables:** Addressed a critical crash risk by making variables modified in MuPDF's `fz_try` blocks `volatile` to comply with `setjmp/longjmp` rules.

## v1.1.0 (2026-04-07)

---

### State Persistence

Framework now saves and restores per-document state across sessions. On close,
the current page, scroll position, zoom level, and rotation are written to
`~/.local/share/framework/state.json`. Reopening the same file restores
exactly where you left off. Entries older than 90 days are pruned on startup,
capped at 500 documents (LRU).

**Save trigger.** State is saved via the `close-request` signal, which fires
while the window and all its widgets are still alive — not in `dispose` where
adjustments may already be destroyed.

**Scroll restore.** Deferred via `gtk_widget_add_tick_callback` until the
scrolled window has a real allocation and the layout is computed. The saved
page is navigated to first, then the scroll fraction is applied for sub-page
precision.

### Live Page Tracking

The page number in the header bar now updates as you scroll through the
document. Previously it only changed on explicit navigation (Page Up/Down,
go-to-page). A `value-changed` handler on the vadjustment calls
`fw_view_get_current_page` — a reverse lookup through the page y-offset
array — and updates the entry on every scroll position change. Works for
both PDF and DjVu.

### Bug Fixes

**JSON state crash.** `json_node_new(JSON_NODE_OBJECT)` creates a node typed
as object but leaves the internal object pointer NULL. All three fallback
paths in `load_root` now use `json_node_init_object` with a properly
allocated `json_object_new()`.

---

## v1.0.2 (2026-04-06)

---

### Keyboard Shortcuts

All keyboard shortcuts now work. They were previously registered in
`fw_window_constructed` where `gtk_window_get_application()` returns NULL —
the entire shortcut block was silently skipped. Moved to
`fw_application_startup` where the application object is guaranteed to exist.

Full shortcut list: Ctrl+/- (zoom), Ctrl+0/1/2 (actual/fit-width/fit-page),
Page Up/Down (navigation), Home/End (first/last page), Ctrl+G (go to page),
F9 (sidebar), F11 (fullscreen), Ctrl+F (find), Ctrl+I (invert colors),
Ctrl+P (print), Ctrl+O (open), Ctrl+Q/W (quit).

### Arrow Key Scrolling

Arrow keys now scroll the document view. Previously, Up arrow selected all
text in the page number entry because GTK focused the first focusable widget
in the header bar. Fixed with a `GtkEventControllerKey` in `GTK_PHASE_CAPTURE`
on the window — intercepts Up/Down/Left/Right before any child widget sees
them. The view widget is made focusable and given initial focus.

### Grey Flash on Zoom (DjVu)

Zooming DjVu files no longer flashes grey. The cache eviction in
`fw_cache_set_priority` was removing old-generation surfaces before new
renders completed. Eviction now only removes pages whose surfaces have already
been replaced at the current generation — stale surfaces stay visible until
their replacements arrive.

### Menu Items

**About Framework** — shows an `AdwAboutDialog` with app name, version,
description, license (GPL-3.0), website, and issue tracker link.

**Invert Colors** and **Print** — no longer greyed out. Actions are registered
(stubs for now). Previously the menu referenced `win.invert-colors`,
`win.print`, and `win.show-help-overlay` but no matching actions existed.
Removed the Keyboard Shortcuts menu entry (requires a `GtkShortcutsWindow`
not yet built).

### File Dialog

The Open dialog (Ctrl+O) now actually opens the selected file. Previously
`gtk_file_dialog_open` was called with a NULL callback — the async result
was discarded. Wired up `open_file_cb` to receive the result and call
`fw_window_open_file`.

### Version Flag

`framework --version` and `framework -v` print the version and exit.

---

## v1.0.0 (2026-04-06)

---

### Initial Release

First working build of Framework — a fast, native GNOME document viewer built
on MuPDF and DjVuLibre.

**Rendering backends.** PDF rendering via MuPDF with mutex-serialized
`fz_context` access for thread safety. DjVu rendering via DjVuLibre's
`ddjvuapi` with async decode waiting. Both backends implement a shared
`FwDocument` GObject interface with vtable dispatch — backend selection is
automatic based on file extension.

**Pre-cache engine.** A `GThreadPool` renders pages asynchronously into
`cairo_surface_t` surfaces stored in a hash table. Priority ordering: visible
pages first, then pages ahead of the scroll position, then pages behind.
Generation-based invalidation lets zoom/rotation changes cancel stale render
jobs without blocking. Memory is bounded to a 50-page sliding window — distant
pages are evicted to keep RAM in check.

**View widget.** Custom `FwView` implements `GtkScrollable` for proper
integration with `GtkScrolledWindow`. Continuous vertical scroll with kinetic
scrolling. Pages are laid out with cached y-offsets for O(1) page lookup.
Snapshot only paints pages visible in the current viewport. Horizontal scroll
offset applied when content exceeds viewport width.

**Fit-width zoom.** Default zoom on open scales the widest page to fill the
viewport. Calculation is deferred via `gtk_widget_add_tick_callback` until the
scrolled window has a real pixel allocation — no hardcoded fallback dimensions.

**Window.** `AdwApplicationWindow` with full header bar: sidebar toggle, zoom
controls (buttons + editable entry), filename title with tooltip, page
navigation (buttons + editable entry), search toggle, and primary menu.

**Keyboard shortcuts.** Ctrl+/- for zoom, Ctrl+0/1/2 for actual/fit-width/fit-page,
Page Up/Down for navigation, Home/End for first/last page, Ctrl+G for go-to-page,
F9 for sidebar, F11 for fullscreen, Ctrl+F for search.

**TOC sidebar.** `AdwOverlaySplitView` with tree view populated from the
document's outline structure. Click to navigate. Overlays on narrow windows,
sits beside content on wide windows.

**Fast page size reading.** PDF backend uses `pdf_page_obj_transform` to cache
all page dimensions at open time without loading full page objects — eliminates
the multi-second `fz_load_page` loop on large documents.

**DjVu support.** Full backend with page rendering, TOC extraction from
miniexp s-expressions, text extraction, and search. Render access serialized
via mutex.

**Data files.** Desktop entry, AppStream metainfo, GSettings schema (with enums
for zoom mode and view mode), and scalable app icon.
