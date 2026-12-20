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
- CI runs the three corpus-free regress targets (`regress-phase20`,
  `regress-final-audit`, `regress-webview-anchor`) plus
  `stress-reflow`.

To use a corpus elsewhere on disk (for example your full library, for a
heavier memory-pressure soak), set `FW_TEST_CORPUS_ROOT` to a directory
containing files with these names. The variable is read per invocation
at runtime (`g_getenv`) by every corpus-consuming target — including
the argv-driven trio, since the v1.0.9 Meson registration passes no
frozen path — so no reconfigure is needed; the fallback is the repo's
`.testfiles/`.

## Building and running

The suite is gated behind `-Dstress=true` (off by default):

```sh
meson setup builddir -Dstress=true
meson compile -C builddir
meson test -C builddir
```

Registered tests: `stress-scrub`, `stress-zoom-storm`,
`stress-search-cache`, `stress-multidoc`, `stress-corpus-soak`,
`stress-reflow`, `regress-phase20` (pins the Phase 20 fixes: CBR
cancel-generation semantics, the search-indicator clear, and the
ComicInfo paths, against synthetic comic archives. It also covers search
cancellation, comic probe cancellation, the v1.0.7 byte-cap slot trim
under a 2 MB cap on a hand-written 600x600 PNG comic, and the v1.0.8
fw-state corrupt-entry guards. The redraw, sidebar teardown, and
byte-cap checks need a GTK display and are skipped without one; the
state checks isolate XDG_DATA_HOME and run everywhere),
`regress-final-audit` (pins the 2026-09-13 final-audit fixes and their
tracker follow-up: the PDF metadata clamp, the DjVu lock discipline,
the MOBI INDX zero-length guard, and the MOBI INDX fixed-count guard
(issue #3, v1.0.3); builds synthetic documents, and skips the DjVu
case when the corpus file is absent), and `regress-webview-anchor`
(pins the reading-position restore policy: source inspection plus a
real-WebKit integration net that runs when a display is available and
skips cleanly without one) and `regress-selftest` (spawns the real
binary with `--self-test`, display variables stripped, against a
generated one-page PDF: valid input passes, a missing file exits 1).
The
benchmarks (`bench-render`, `bench-startup`,
`bench-cache-hit-rate`) are built but not registered; invoke them
directly.

`stress-reflow` covers the reflow pipeline (the EPUB/MOBI/AZW3/FB2/TXT/MD
backends and the search core) at the document layer: parsing,
`produce_html` output, and content scrubbing. Presentation (pagination,
highlight rendering, themes, typography) happens inside the
`WebKitWebView` (`fw-webview.c`), so it is verified by running the app
rather than in the headless suite.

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
