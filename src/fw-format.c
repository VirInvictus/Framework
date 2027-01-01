/* fw-format.c — Internal format classification (see fw-format.h)
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#define _GNU_SOURCE

#include "fw-format.h"

#include <fcntl.h>
#include <gio/gio.h>
#include <glib/gstdio.h>
#include <unistd.h>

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
static const char *const cb7_mimes[]       = { "application/x-cb7", NULL };
static const char *const cbt_patterns[]    = { "*.cbt", NULL };
static const char *const cbt_mimes[]       = { "application/x-cbt", NULL };
static const char *const xps_patterns[]    = { "*.xps", NULL };
static const char *const xps_mimes[]       = { "application/vnd.ms-xpsdocument",
                                               NULL };
static const char *const oxps_patterns[]   = { "*.oxps", NULL };
static const char *const oxps_mimes[]      = { "application/oxps", NULL };
static const char *const epub_patterns[]   = { "*.epub", NULL };
static const char *const epub_mimes[]      = { "application/epub+zip", NULL };
static const char *const fb2zip_patterns[] = { "*.fb2.zip", NULL };
static const char *const fb2zip_mimes[]    = { "application/x-zip-compressed-fb2",
                                               NULL };
static const char *const fb2_patterns[]    = { "*.fb2", NULL };
static const char *const fb2_mimes[]       = { "application/x-fictionbook+xml",
                                               NULL };
static const char *const mobi_patterns[]   = { "*.mobi", NULL };
static const char *const mobi_mimes[]      = { "application/x-mobipocket-ebook",
                                               NULL };
static const char *const prc_patterns[]    = { "*.prc", NULL };
static const char *const prc_mimes[]       = { "application/vnd.palm", NULL };
static const char *const azw_patterns[]    = { "*.azw", NULL };
static const char *const azw_mimes[]       = { "application/vnd.amazon.ebook",
                                               NULL };
static const char *const azw3_patterns[]   = { "*.azw3", NULL };
static const char *const azw3_mimes[]      = { "application/vnd.amazon.mobi8-ebook",
                                               NULL };
static const char *const txt_patterns[]    = { "*.txt", NULL };
static const char *const txt_mimes[]       = { "text/plain", NULL };
static const char *const md_patterns[]     = { "*.md", NULL };
static const char *const md_mimes[]        = { "text/markdown", NULL };
static const char *const markdown_patterns[] = { "*.markdown", NULL };
static const char *const markdown_mimes[]  = { "text/markdown", NULL };

static const FwFormatInfo FORMATS[] = {
  { pdf_patterns,    pdf_mimes,    FW_REFLOW_NONE, FW_FIXED_MUPDF_PDF },
  { djvu_patterns,   djvu_mimes,   FW_REFLOW_NONE, FW_FIXED_DJVU },
  { cbz_patterns,    cbz_mimes,    FW_REFLOW_NONE, FW_FIXED_MUPDF_COMIC },
  { cbr_patterns,    cbr_mimes,    FW_REFLOW_NONE, FW_FIXED_CBR },
  { cb7_patterns,    cb7_mimes,    FW_REFLOW_NONE, FW_FIXED_MUPDF_COMIC },
  { cbt_patterns,    cbt_mimes,    FW_REFLOW_NONE, FW_FIXED_MUPDF_COMIC },
  { xps_patterns,    xps_mimes,    FW_REFLOW_NONE, FW_FIXED_MUPDF_XPS },
  { oxps_patterns,   oxps_mimes,   FW_REFLOW_NONE, FW_FIXED_MUPDF_XPS },
  { epub_patterns,   epub_mimes,   FW_REFLOW_EPUB, FW_FIXED_MUPDF_REFLOWABLE },
  /* FB2.ZIP: reflow handles it; the fixed factory has no branch and
   * keeps its unsupported-extension error (behavior preserved). */
  { fb2zip_patterns, fb2zip_mimes, FW_REFLOW_FB2,  FW_FIXED_NONE },
  { fb2_patterns,    fb2_mimes,    FW_REFLOW_FB2,  FW_FIXED_MUPDF_REFLOWABLE },
  { mobi_patterns,   mobi_mimes,   FW_REFLOW_MOBI, FW_FIXED_MUPDF_REFLOWABLE },
  { prc_patterns,    prc_mimes,    FW_REFLOW_MOBI, FW_FIXED_MUPDF_REFLOWABLE },
  { azw_patterns,    azw_mimes,    FW_REFLOW_MOBI, FW_FIXED_MUPDF_REFLOWABLE },
  { azw3_patterns,   azw3_mimes,   FW_REFLOW_MOBI, FW_FIXED_MUPDF_REFLOWABLE },
  { txt_patterns,    txt_mimes,    FW_REFLOW_TXT,  FW_FIXED_NONE },
  { md_patterns,     md_mimes,     FW_REFLOW_MD,   FW_FIXED_NONE },
  { markdown_patterns, markdown_mimes, FW_REFLOW_MD, FW_FIXED_NONE },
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

/* MIME types the sniff fallback may act on. Generic types are
 * excluded on purpose (the recorded Option A decision): a guessed
 * text/plain must not silently open an arbitrary config file as TXT,
 * and a generic application/zip guess (GLib marks zip containers
 * uncertain) is never in a table row's list anyway, so the match loop
 * below rejects it by construction. */
static const char *const SNIFF_EXCLUDED_MIMES[] = {
  "text/plain", "application/zip", NULL,
};

static gboolean
mime_sniffable (const char *mime)
{
  if (!mime)
    return FALSE;
  for (gsize i = 0; SNIFF_EXCLUDED_MIMES[i]; i++)
    if (g_str_equal (mime, SNIFF_EXCLUDED_MIMES[i]))
      return FALSE;
  return TRUE;
}

const FwFormatInfo *
fw_format_classify_file (const char *path)
{
  /* Suffix classification first: every suffixed file keeps its exact
   * routing with zero extra I/O. */
  const FwFormatInfo *row = fw_format_classify (path);
  if (row)
    return row;
  if (!path || !*path)
    return NULL;

  /* Extensionless or misnamed fallback: sniff at most 4 KB of leading
   * bytes with GLib's content-type guesser and match the result
   * against the table's MIME lists. Unambiguous binary/container
   * magic (PDF, DjVu, EPUB, MOBI, FB2, XPS, RAR) routes to its row;
   * anything generic or unrecognized stays NULL so the caller reports
   * the same unsupported error as before. */
  int fd = g_open (path, O_RDONLY | O_CLOEXEC | O_NONBLOCK, 0);
  if (fd < 0)
    return NULL;
  char buf[4096];
  gssize len = read (fd, buf, sizeof buf);
  g_close (fd, NULL);
  if (len <= 0)
    return NULL;

  gboolean uncertain = FALSE;
  g_autofree char *ctype = g_content_type_guess (NULL,
                                                 (const guchar *) buf,
                                                 (gsize) len, &uncertain);
  if (!ctype)
    return NULL;
  g_autofree char *mime = g_content_type_get_mime_type (ctype);
  if (!mime_sniffable (mime))
    return NULL;

  for (gsize i = 0; i < G_N_ELEMENTS (FORMATS); i++) {
    const char *const *mimes = FORMATS[i].mimes;
    if (!mimes)
      continue;
    for (gsize j = 0; mimes[j]; j++)
      if (g_str_equal (mimes[j], mime))
        return &FORMATS[i];
  }
  return NULL;
}

gboolean
fw_format_has_fixed (const char *path)
{
  const FwFormatInfo *row = fw_format_classify_file (path);
  return row && row->fixed != FW_FIXED_NONE;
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
