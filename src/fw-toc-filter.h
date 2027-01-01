/* fw-toc-filter.h — Shared TOC filter predicate
 *
 * One case-insensitive substring matcher behind both TOC sidebars'
 * live filters (fixed-layout FwSidebar and FwReflowSidebar). The two
 * copies used to drift (different placeholder and highlight-restore
 * behavior rode the same seam); the predicate is now one definition,
 * and the sidebar-specific wiring (bar setup, model rebuild) stays
 * per-widget.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <glib.h>

G_BEGIN_DECLS

/* Case-insensitive substring match of `text` inside `title` (both
 * UTF-8 casefolded). FALSE when either side is NULL or empty; the
 * empty-filter show-everything case is caller policy, not this
 * predicate's. */
gboolean fw_toc_filter_title_matches (const char *title,
                                      const char *text);

G_END_DECLS
