/* fw-format.h — Internal format classification
 *
 * One table describing every supported suffix and what each pipeline
 * can do with it. The reflow path probe, both backend factories, and
 * the file chooser derive from this data: adding a format is one row,
 * not a parallel list edit in three files.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <glib.h>

G_BEGIN_DECLS

/* Fixed-layout backend for a format (fw-document.c factory). */
typedef enum {
  FW_FIXED_NONE = 0,            /* no fixed-layout backend */
  FW_FIXED_MUPDF_PDF,
  FW_FIXED_MUPDF_COMIC,
  FW_FIXED_MUPDF_XPS,
  FW_FIXED_MUPDF_REFLOWABLE,    /* MuPDF's own reflowable reader: the
                                 * automatic fallback when the reflow
                                 * pipeline refuses the file */
  FW_FIXED_DJVU,
  FW_FIXED_CBR,
} FwFixedBackend;

/* Reflow backend for a format (fw-reflow-document.c factory). */
typedef enum {
  FW_REFLOW_NONE = 0,
  FW_REFLOW_TXT,
  FW_REFLOW_MD,
  FW_REFLOW_FB2,
  FW_REFLOW_EPUB,
  FW_REFLOW_MOBI,
} FwReflowBackend;

typedef struct {
  const char *const *patterns;  /* case-insensitive chooser globs, also
                                 * the suffix match (order matters only
                                 * where one extends another: *.fb2.zip
                                 * is listed before *.fb2); the list is
                                 * NULL-terminated */
  const char *const *mimes;     /* chooser MIME list, NULL-terminated */
  FwReflowBackend reflow;
  FwFixedBackend  fixed;
} FwFormatInfo;

/* The format entry whose pattern matches `path` (case-insensitive;
 * compound suffixes like .fb2.zip included), or NULL for an
 * unrecognized path. Suffix-only: no I/O. */
const FwFormatInfo *fw_format_classify (const char *path);

/* fw_format_classify with a content-sniffing fallback: when the
 * suffix classifies to nothing, up to 4 KB of leading bytes are
 * matched (via g_content_type_guess) against the table's unambiguous
 * MIME lists. Generic guesses (text/plain, plain zip) stay NULL so
 * arbitrary files never silently open as TXT and suffix routing is
 * never second-guessed. Reads the file only when the suffix fails. */
const FwFormatInfo *fw_format_classify_file (const char *path);

/* TRUE when the reflow pipeline claims this format (suffix-only). */
gboolean fw_format_is_reflow (const char *path);

/* TRUE when `path` has a fixed-layout backend in the table (the
 * prefer-fixed-layout gate: TXT, Markdown, and .fb2.zip have none and
 * must never be routed at MuPDF). */
gboolean fw_format_has_fixed (const char *path);

/* Every chooser pattern / MIME type in the table (NULL-terminated
 * arrays owned by the table; do not free). */
const char *const *fw_format_all_patterns (void);
const char *const *fw_format_all_mimes (void);

G_END_DECLS
