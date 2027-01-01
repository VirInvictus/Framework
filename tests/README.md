<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Test corpus and stress suite

The stress and benchmark targets under `tests/stress/` run against real
documents. Those documents are copyrighted, so they are never committed;
they live in a gitignored `.testfiles/` directory at the repo root that
you populate yourself.

## Populating `.testfiles/`

Copy one file per format into `.testfiles/`, using these exact names
(the suite resolves them by name):

| Filename | Format | What it exercises |
|---|---|---|
| `effective-java.pdf` | PDF | Textbook baseline (~900 pages, font/code-heavy). Used by the scrub, zoom, and search-cache tests. |
| `visual-explanations-tufte.pdf` | PDF | Image-heavy PDF. |
| `on-growth-and-form.djvu` | DjVu | Scanned book (single-mutex DjVu path). |
| `playing-at-the-world-v2.epub` | EPUB | Reflow + search; image and footnote heavy. |
| `the-broken-god.mobi` | MOBI / KF7 | Reflow parser, filepos TOC. |
| `datapoint.azw3` | AZW3 / KF8 | Reflow parser, KF8 INDX/SKEL path. |
| `nausicaa-v01.cbz` | CBZ | ZIP comic via MuPDF. |
| `vagabond-v01.cbr` | CBR | RAR comic via libarchive. |

Any name can stand in for a different document of the same format; the
filenames just have to match. Missing samples are skipped with
`skip (missing)` lines, but silence stops there:

- the argv-targeted tests (`stress-scrub`, `stress-zoom-storm`,
  `stress-search-cache`, registered without arguments) resolve
  `effective-java.pdf` from the corpus root at runtime and fail if it
  is absent;
- the corpus-walking targets (`stress-multidoc`,
  `stress-corpus-soak`) skip individual missing files, but fail when
  nothing opened (an empty corpus) or when a present file fails to
  open;
- `stress-reflow` skips its three corpus samples and still runs its
  synthetic sections (scrub, TXT/FB2 formats, extraction caps, URI/CSS
  policy, negative paths), which is why CI runs it;
- CI runs the corpus-free subset (`regress-phase20`,
  `regress-final-audit`, `regress-webview-anchor`, `regress-selftest`,
  `stress-reflow`) in the required-check job, and the display-optional
  nets' GTK/WebKit cases again under Xvfb in the `display-backed net
  (Xvfb)` job (`regress-window-seams` stays out of that job; see the
  display-requirements list below).

To use a corpus elsewhere on disk (for example your full library, for a
heavier memory-pressure soak), set `FW_TEST_CORPUS_ROOT` to a directory
containing files with these names. The variable is read per invocation
at runtime (`g_getenv`) by every corpus-consuming target, including
the argv-driven trio, since the v1.0.9 Meson registration passes no
frozen path, so no reconfigure is needed; the fallback is the repo's
`.testfiles/`.

## Building and running

The suite is gated behind `-Dstress=true` (off by default):

```sh
meson setup builddir -Dstress=true
meson compile -C builddir
meson test -C builddir
```

### Registered Meson test names

These are the names `meson test` knows (check with
`meson test -C builddir --list`). The *executable* names under
`builddir/tests/stress/` differ from the registered names for the
corpus-driven trio: the executables are `stress-scrub`,
`stress-zoom-storm`, and `stress-search-cache`, but the registered test
names append the canonical corpus sample
(`stress-scrub-effective-java`, `stress-zoom-storm-effective-java`,
`stress-search-cache-effective-java`). Targeting one by its executable
name fails with "test name does not match any test":

```sh
# One stress target (registered name). The five corpus-driven targets
# (the scrub/zoom/search trio plus multidoc and corpus-soak) call
# gtk_init(): they need a GTK display (real session, Xvfb) as well as
# the corpus sample:
meson test -C builddir stress-scrub-effective-java

# Corpus-free subset (what CI's required check runs; runs anywhere):
meson test -C builddir regress-phase20 regress-final-audit \
    regress-webview-anchor regress-selftest stress-reflow

# The full suite (everything registered; the corpus five need corpus
# files, the display nets want a display):
meson test -C builddir
```

Display requirements, next to each name:

- **Corpus required, display-optional**:
  `stress-scrub-effective-java`,
  `stress-zoom-storm-effective-java`,
  `stress-search-cache-effective-java`, `stress-multidoc`,
  `stress-corpus-soak`. The cache-only binaries never create widgets;
  they start with `gtk_init_check()` and continue headless (v1.0.17;
  they used to abort on a bare `gtk_init()`).
- **Corpus-free, display-optional**: `stress-reflow` (runs
  everywhere; its corpus samples skip cleanly when absent),
  `regress-final-audit` (synthetic documents; skips the DjVu case
  without the corpus file), `regress-selftest` (strips the display
  variables itself and spawns the real binary headless).
- **Corpus-free, display-optional with two display caveats**:
  `regress-phase20` and `regress-webview-anchor` run their source-pin
  and non-display cases everywhere; the GTK/WebKit cases run when a
  display exists and skip cleanly without one. GTK's Vulkan renderer
  aborts on a headless Wayland compositor, so run those there with
  `GSK_RENDERER=cairo`; and WebKit's modifier-key query needs a
  display with an actual keyboard seat (Xvfb and real sessions have
  one; headless Wayland compositors do not). CI runs the GTK/WebKit
  cases under Xvfb in the `display-backed net (Xvfb)` job, where a
  missing display is a failed precondition instead of a green skip.
- **Display, seat for the reflow half** (`regress-window-seams`):
  the fixed-layout half runs under any GTK display; the WebKit-based
  reflow half needs a keyboard seat and skips on seatless displays.
  It is not in CI's Xvfb job (WebKit crashes inside the Actions
  docker container); run it on a desktop session.

### What each registered net pins

- `stress-scrub-effective-java` / `stress-zoom-storm-effective-java` /
  `stress-search-cache-effective-java`: the corpus trio (render
  lifecycle, zoom-storm eviction under the byte cap, search cache).
- `stress-multidoc` / `stress-corpus-soak`: corpus walking (multi-doc
  open churn; memory-pressure soak under the RSS cap).
- `stress-reflow`: the reflow pipeline (EPUB/MOBI/AZW3/FB2/TXT/MD
  backends, a synthetic valid KF7 MOBI, percent-URL handling, format
  routing incl. content-sniffed extensionless opens, extraction caps,
  URI/CSS policy, scrubbing, reading-css ids in every backend,
  bytes-to-UTF-8 NUL handling, SVG `<image>` rewrites, query-string
  publisher links, a namespaced `<opf:package>`, FB2 `<coverpage>`)
  at the document layer. Presentation
  (pagination, highlight rendering, themes, typography) happens inside
  the `WebKitWebView` (`fw-webview.c`) and is verified by running the
  app rather than here.
- `regress-phase20`: CBR cancel-generation semantics, the
  search-indicator clear, ComicInfo paths, the CBR probe's
  close-only cancellation contract (scrubbing must not kill it), the v1.0.7 byte-cap slot trim, the fw-state corrupt-
  entry guards, the on-save cap and legacy-key tolerance, the sidebar
  filter reveal, and the search-label format. The state checks isolate
  `XDG_DATA_HOME`; the redraw/sidebar checks need a display and skip
  without one.
- `regress-window-seams`: two paths. `/window/fixed-seams` is
  WebKit-free (empty-window action gates, fixed open/close, the #47
  auto-reload recovery net) and runs under any GTK display, including
  CI's Xvfb job (which selects it with `-p`). `/window/reflow-seams`
  needs a WebKit-capable display with a keyboard seat and skips on
  seatless ones; it is not in CI's Xvfb job (WebKit crashes inside
  the Actions docker container): run it on a desktop session.
- `regress-final-audit`: the 2026-09-13 final-audit fixes and their
  tracker follow-up (PDF metadata clamp, DjVu lock discipline, MOBI
  INDX zero-length and fixed-count guards).
- `regress-webview-anchor`: the reading-position restore policy:
  source inspection plus a real-WebKit integration net (anchor pick,
  three restore routes, vanished-anchor fallback, reflow Home,
  webview disposal during the async filter compile, and stale queued
  jumps dropped across loads).
- `regress-selftest`: the headless smoke gate (`--self-test`): valid
  input passes, a missing file exits 1, with display variables
  stripped.

The benchmarks (`bench-render`, `bench-startup`, `bench-cache-hit-rate`)
are built but not registered; invoke them directly.

## Sanitizers

```sh
meson configure builddir -Dsanitize=address,undefined
meson compile -C builddir
meson test -C builddir
meson configure builddir -Dsanitize=    # revert
```

Note: `stress-corpus-soak`'s RSS cap has little headroom under ASan. If
it is the only failure and reports `failures=0`, that is sanitizer
memory overhead, not a regression; confirm on a non-sanitized build.
