# SPDX-License-Identifier: GPL-3.0-or-later

stress_scrub = executable(
  'stress-scrub',
  'stress-scrub.c',
  dependencies: framework_lib_dep,
  install: false,
)

stress_zoom_storm = executable(
  'stress-zoom-storm',
  'stress-zoom-storm.c',
  dependencies: framework_lib_dep,
  install: false,
)

stress_search_cache = executable(
  'stress-search-cache',
  'stress-search-cache.c',
  dependencies: framework_lib_dep,
  install: false,
)

stress_multidoc = executable(
  'stress-multidoc',
  'stress-multidoc.c',
  dependencies: framework_lib_dep,
  install: false,
)

stress_corpus_soak = executable(
  'stress-corpus-soak',
  'stress-corpus-soak.c',
  dependencies: framework_lib_dep,
  install: false,
)

stress_reflow = executable(
  'stress-reflow',
  'stress-reflow.c',
  dependencies: framework_lib_dep,
  install: false,
)

bench_render = executable(
  'bench-render',
  'bench-render.c',
  dependencies: framework_lib_dep,
  install: false,
)

bench_startup = executable(
  'bench-startup',
  'bench-startup.c',
  dependencies: framework_lib_dep,
  install: false,
)

bench_cache_hit_rate = executable(
  'bench-cache-hit-rate',
  'bench-cache-hit-rate.c',
  dependencies: framework_lib_dep,
  install: false,
)

# Register as a meson test. RSS cap of 800 MB by default; override with
# FW_STRESS_RSS_CAP_MB. The argv-driven targets pass no path here: they
# resolve the canonical sample from $FW_TEST_CORPUS_ROOT at runtime (per
# invocation, no reconfigure — see corpus-root.h), falling back to the
# repo's gitignored .testfiles/ directory (populate it per
# tests/README.md). This keeps the suite reproducible: the canonical
# samples live at known filenames under one root rather than scattered
# across a mutable library.

test('stress-scrub-effective-java',
  stress_scrub,
  env: ['G_TEST_SRCDIR=' + meson.project_source_root(),
        'G_TEST_BUILDDIR=' + meson.project_build_root()],
  timeout: 60,
  protocol: 'exitcode',
  is_parallel: false,
)

test('stress-zoom-storm-effective-java',
  stress_zoom_storm,
  env: ['G_TEST_SRCDIR=' + meson.project_source_root(),
        'G_TEST_BUILDDIR=' + meson.project_build_root()],
  timeout: 90,
  protocol: 'exitcode',
  is_parallel: false,
)

test('stress-search-cache-effective-java',
  stress_search_cache,
  env: ['G_TEST_SRCDIR=' + meson.project_source_root(),
        'G_TEST_BUILDDIR=' + meson.project_build_root()],
  timeout: 120,
  protocol: 'exitcode',
  is_parallel: false,
)

test('stress-multidoc',
  stress_multidoc,
  env: ['G_TEST_SRCDIR=' + meson.project_source_root(),
        'G_TEST_BUILDDIR=' + meson.project_build_root()],
  timeout: 180,
  protocol: 'exitcode',
  is_parallel: false,
)

# Soak walks the full corpus by stride=5; capped at 200 pages per doc
# so the run completes in well under the timeout. Bump FW_SOAK_MAX_PAGES
# to 0 for an unbounded soak (manual invocation only).
test('stress-corpus-soak',
  stress_corpus_soak,
  env: ['G_TEST_SRCDIR=' + meson.project_source_root(),
        'G_TEST_BUILDDIR=' + meson.project_build_root()],
  timeout: 300,
  protocol: 'exitcode',
  is_parallel: false,
)

# Reflow pipeline (parsers + v0.66 search core) — document layer only;
# no display needed. Fast, so a short timeout is plenty.
test('stress-reflow',
  stress_reflow,
  env: ['G_TEST_SRCDIR=' + meson.project_source_root(),
        'G_TEST_BUILDDIR=' + meson.project_build_root()],
  timeout: 60,
  protocol: 'exitcode',
  is_parallel: false,
)

# Phase 20 regression net: ComicInfo.xml metadata, the CBR cancel fix,
# and the search-indicator clear. Builds its own synthetic archives, so
# it needs no corpus and runs anywhere.
regress_phase20 = executable(
  'regress-phase20',
  'regress-phase20.c',
  dependencies: framework_lib_dep,
  install: false,
)

test('regress-phase20',
  regress_phase20,
  env: ['G_TEST_SRCDIR=' + meson.project_source_root(),
        'G_TEST_BUILDDIR=' + meson.project_build_root()],
  timeout: 60,
  # TAP: the binaries emit GLib TAP, so per-case SKIPs (display-gated
  # cases) surface in the Meson summary instead of vanishing into a
  # flat OK exit code.
  protocol: 'tap',
  is_parallel: false,
)

# Window action seams (#45 #47 #50): print/reload enabled state
# across the open transitions and the auto-reload watch recovery,
# driven through real FwWindow instances. The reflow half needs a
# WebKit-capable display with a keyboard seat; it runs on desktop
# sessions and seat-capable harnesses, NOT in CI's Xvfb job (WebKit
# crashes inside the Actions docker container even with a seat —
# tracked for a future container fix).
regress_window_seams = executable(
  'regress-window-seams',
  'regress-window-seams.c',
  dependencies: framework_lib_dep,
  install: false,
)

test('regress-window-seams',
  regress_window_seams,
  env: ['G_TEST_SRCDIR=' + meson.project_source_root(),
        'G_TEST_BUILDDIR=' + meson.project_build_root(),
        # FwWindow reads the app GSettings schema from the in-tree
        # compiled cache.
        'GSETTINGS_SCHEMA_DIR=' + meson.project_build_root() / 'data',
        # Keep FwWindow/FwView off the host user's live dconf: a host
        # prefer-fixed-layout=true would silently reroute the reflow
        # opens this test drives.
        'GSETTINGS_BACKEND=memory'],
  timeout: 180,
  protocol: 'tap',
  is_parallel: false,
)

# Headless smoke gate (2026-12-20): --self-test is documented as
# display-free but used to abort on gtk_init() before opening the
# document. This net generates a one-page PDF, runs the real binary
# with the display environment stripped, and asserts the pass and
# missing-file exits. Corpus-free; runs everywhere.
regress_selftest = executable(
  'regress-selftest',
  'regress-selftest.c',
  dependencies: framework_lib_dep,
  install: false,
)

test('regress-selftest',
  regress_selftest,
  env: ['G_TEST_SRCDIR=' + meson.project_source_root(),
        'G_TEST_BUILDDIR=' + meson.project_build_root(),
        'FW_TEST_BIN=' + meson.project_build_root() / 'src' / 'framework'],
  timeout: 60,
  protocol: 'tap',
)

# Final-audit regression net (2026-09-13): the HIGH fixes and the
# memory-safety family, each pinned against a synthetic document. No
# corpus needed; runs anywhere.
regress_final_audit = executable(
  'regress-final-audit',
  'regress-final-audit.c',
  dependencies: framework_lib_dep,
  install: false,
)

test('regress-final-audit',
  regress_final_audit,
  env: ['G_TEST_SRCDIR=' + meson.project_source_root(),
        'G_TEST_BUILDDIR=' + meson.project_build_root()],
  # 30 s is generous for a test that runs in well under a second; it
  # bounds the damage if the INDX loop ever regresses (it hangs hot).
  timeout: 30,
  protocol: 'tap',
  is_parallel: false,
)

# Position-reporter anchor guard, restore policy, and reflow Home jump.
# The injected <style id=fw-reading-css> in head once poisoned the saved
# anchor (every restore went to the top); the pick then meant "first id
# below the viewport top", which restored into the next chapter. The
# guard's shape stays pinned by source inspection, and the pick, restore
# policy, and Home jump run inside a real WebKitWebView when a display
# is available (they skip cleanly on headless CI until the display job
# lands; run locally under a private compositor for the full net).
regress_webview_anchor = executable(
  'regress-webview-anchor',
  'regress-webview-anchor.c',
  dependencies: framework_lib_dep,
  install: false,
)

test('regress-webview-anchor',
  regress_webview_anchor,
  env: ['G_TEST_SRCDIR=' + meson.project_source_root(),
        'G_TEST_BUILDDIR=' + meson.project_build_root()],
  # WebKit spawns its own UI/web processes on first use; give the
  # display-backed run room. Headless runs exit immediately.
  timeout: 180,
  protocol: 'tap',
  is_parallel: false,
)
