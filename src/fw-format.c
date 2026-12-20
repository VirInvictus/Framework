/* fw-format.c — Internal format classification (see fw-format.h)
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "fw-format.h"

/* One row per supported format. Pattern order matters only within a
 * row family: *.fb2.zip precedes *.fb2 so the compound suffix wins
 * (globs are exclusive about their tail, but explicit order documents
 * the intent). Backend choices mirror what shipped:
 *  - ebook formats carry BOTH pipelines: reflow first, MuPDF's own
 *    reflowable reader as the automatic fallback;
 *  - TXT / Markdown / bare-or-zipped FB2 are reflow-only (the fixed
 *    factory never had branches for them and reports the last
 *    extension — the documented diagnostic);
 *  - comics: ZIP-family via MuPDF for random access, RAR via
 *    libarchive (no central directory). */
static const char *const pdf_patterns[]    = { "*.pdf", NULL };
static const char *const pdf_mimes[]       = { "application/pdf", NULL };
static const char *const djvu_patterns[]   = { "*.djvu", "*.djv", NULL };
static const char *const djvu_mimes[]      = { "image/vnd.djvu",
                                               "image/x-djvu", NULL };
static const char *const cbz_patterns[]    = { "*.cbz", NULL };
static const char *const cbz_mimes[]       = { "application/vnd.comicbook+zip",
                                               "application/x-cbz", NULL };
static const char *const cbr_patterns[]    = { "*.cbr", NULL };
static const char *const cbr_mimes[]       = { "application/vnd.comicbook-rar",
                                               "application/x-cbr", NULL };
static const char *const cb7_patterns[]    = { "*.cb7", NULL };
static const char *const cbt_patterns[]    = { "*.cbt", NULL };
static const char *const xps_patterns[]    = { "*.xps", NULL };
static const char *const xps_mimes[]       = { "application/vnd.ms-xpsdocument",
                                               NULL };
static const char *const oxps_patterns[]   = { "*.oxps", NULL };
static const char *const oxps_mimes[]      = { "application/oxps", NULL };
static const char *const epub_patterns[]   = { "*.epub", NULL };
static const char *const epub_mimes[]      = { "application/epub+zip", NULL };
static const char *const fb2zip_patterns[] = { "*.fb2.zip", NULL };
static const char *const fb2_patterns[]    = { "*.fb2", NULL };
static const char *const mobi_patterns[]   = { "*.mobi", NULL };
static const char *const prc_patterns[]    = { "*.prc", NULL };
static const char *const azw_patterns[]    = { "*.azw", NULL };
static const char *const azw3_patterns[]   = { "*.azw3", NULL };
static const char *const txt_patterns[]    = { "*.txt", NULL };
static const char *const md_patterns[]     = { "*.md", NULL };
static const char *const markdown_patterns[] = { "*.markdown", NULL };

static const FwFormatInfo FORMATS[] = {
  { pdf_patterns,    pdf_mimes,    FW_REFLOW_NONE, FW_FIXED_MUPDF_PDF },
  { djvu_patterns,   djvu_mimes,   FW_REFLOW_NONE, FW_FIXED_DJVU },
  { cbz_patterns,    cbz_mimes,    FW_REFLOW_NONE, FW_FIXED_MUPDF_COMIC },
  { cbr_patterns,    cbr_mimes,    FW_REFLOW_NONE, FW_FIXED_CBR },
  { cb7_patterns,    NULL,         FW_REFLOW_NONE, FW_FIXED_MUPDF_COMIC },
  { cbt_patterns,    NULL,         FW_REFLOW_NONE, FW_FIXED_MUPDF_COMIC },
  { xps_patterns,    xps_mimes,    FW_REFLOW_NONE, FW_FIXED_MUPDF_XPS },
  { oxps_patterns,   oxps_mimes,   FW_REFLOW_NONE, FW_FIXED_MUPDF_XPS },
  { epub_patterns,   epub_mimes,   FW_REFLOW_EPUB, FW_FIXED_MUPDF_REFLOWABLE },
  /* FB2.ZIP: reflow handles it; the fixed factory has no branch and
   * keeps its unsupported-extension error (behavior preserved). */
  { fb2zip_patterns, NULL,         FW_REFLOW_FB2,  FW_FIXED_NONE },
  { fb2_patterns,    NULL,         FW_REFLOW_FB2,  FW_FIXED_MUPDF_REFLOWABLE },
  { mobi_patterns,   NULL,         FW_REFLOW_MOBI, FW_FIXED_MUPDF_REFLOWABLE },
  { prc_patterns,    NULL,         FW_REFLOW_MOBI, FW_FIXED_MUPDF_REFLOWABLE },
  { azw_patterns,    NULL,         FW_REFLOW_MOBI, FW_FIXED_MUPDF_REFLOWABLE },
  { azw3_patterns,   NULL,         FW_REFLOW_MOBI, FW_FIXED_MUPDF_REFLOWABLE },
  { txt_patterns,    NULL,         FW_REFLOW_TXT,  FW_FIXED_NONE },
  { md_patterns,     NULL,         FW_REFLOW_MD,   FW_FIXED_NONE },
  { markdown_patterns, NULL,       FW_REFLOW_MD,   FW_FIXED_NONE },
};

static gboolean
row_matches (const FwFormatInfo *row, const char *path_lower)
{
  for (gsize i = 0; row->patterns[i]; i++) {
    /* GLib 2.70+: the pattern-match family works on compiled specs.
     * Classification runs on opens, not in a hot loop, so compiling
     * per call is fine. */
    g_autoptr (GPatternSpec) spec = g_pattern_spec_new (row->patterns[i]);
    if (g_pattern_spec_match_string (spec, path_lower))
      return TRUE;
  }
  return FALSE;
}

const FwFormatInfo *
fw_format_classify (const char *path)
{
  if (!path || !*path)
    return NULL;
  /* Patterns are lowercase globs; match case-insensitively by folding
   * the path (ASCII — suffix spellings are ASCII by definition). */
  g_autofree char *lower = g_ascii_strdown (path, -1);
  for (gsize i = 0; i < G_N_ELEMENTS (FORMATS); i++)
    if (row_matches (&FORMATS[i], lower))
      return &FORMATS[i];
  return NULL;
}

gboolean
fw_format_is_reflow (const char *path)
{
  const FwFormatInfo *row = fw_format_classify (path);
  return row && row->reflow != FW_REFLOW_NONE;
}

static char **flat_list (gboolean mimes);

const char *const *
fw_format_all_patterns (void)
{
  static char **list;
  if (!list)
    list = flat_list (FALSE);
  return (const char *const *) list;
}

const char *const *
fw_format_all_mimes (void)
{
  static char **list;
  if (!list)
    list = flat_list (TRUE);
  return (const char *const *) list;
}

/* Union of every row's pattern (or MIME) list, deduped, order of
 * first appearance preserved. */
static char **
flat_list (gboolean mimes)
{
  GPtrArray *out = g_ptr_array_new ();
  for (gsize i = 0; i < G_N_ELEMENTS (FORMATS); i++) {
    const char *const *items = mimes ? FORMATS[i].mimes
                                     : FORMATS[i].patterns;
    if (!items)
      continue;
    for (gsize j = 0; items[j]; j++) {
      gboolean seen = FALSE;
      for (gsize k = 0; k < out->len; k++)
        if (g_str_equal (out->pdata[k], items[j])) { seen = TRUE; break; }
      if (!seen)
        g_ptr_array_add (out, (gpointer) items[j]);
    }
  }
  g_ptr_array_add (out, NULL);
  return (char **) g_ptr_array_free (out, FALSE);
}
