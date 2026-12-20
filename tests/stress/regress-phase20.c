/* regress-phase20.c — Regression net for the Phase 20 sweep
 *
 * The archives are synthetic, built in a temp dir with libarchive's
 * writer. The widget lifetime checks also need a GTK display.
 *
 *   1. ComicInfo.xml metadata (Phase 20 growth): parse, archive
 *      extraction, CBR get_metadata, CBZ merge, absent-sidecar → NULL.
 *   2. CBR cancellation (Phase 20 critical bug): cancel_render during
 *      an open document must not permanently break rendering.
 *   3. Search indicator (Phase 20 bug): a scan that finishes on its
 *      own must clear fw_search_is_running.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "fw-document.h"
#include "fw-comicinfo.h"
#include "fw-search.h"
#include "fw-cache.h"
#include "fw-state.h"
#include "fw-reflow-sidebar.h"
#include "fw-sidebar.h"
#include "fw-window.h"
#include "minimal-pdf.h"

#include <glib.h>
#include <glib/gstdio.h>
#include <archive.h>
#include <archive_entry.h>
#include <json-glib/json-glib.h>
#include <string.h>

static gboolean have_display;
/* Tmp $XDG_DATA_HOME for the fw-state tests; set in main() before GTK
 * resolves the dir (GLib caches it at first use) and removed at
 * teardown. Keeps the host's real state.json out of the suite. */
static char *state_isolation_dir;

/* 2x2 red PNG (valid image for MuPDF's decoder, 76 bytes). */
static const guint8 RED_PNG[] = {
  0x89,0x50,0x4E,0x47,0x0D,0x0A,0x1A,0x0A,0x00,0x00,0x00,0x0D,0x49,0x48,0x44,0x52,
  0x00,0x00,0x00,0x02,0x00,0x00,0x00,0x02,0x08,0x02,0x00,0x00,0x00,0xFD,0xD4,0x9A,
  0x73,0x00,0x00,0x00,0x13,0x49,0x44,0x41,0x54,0x78,0x9C,0x63,0xF8,0xCF,0xC0,0xF0,
  0x9F,0x01,0x8C,0xFF,0x33,0x30,0x00,0x00,0x1F,0xEE,0x03,0xFD,0x35,0x1B,0x00,0x33,
  0x00,0x00,0x00,0x00,0x49,0x45,0x4E,0x44,0xAE,0x42,0x60,0x82,
};

static const char COMICINFO_XML[] =
  "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
  "<ComicInfo xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\""
  " xmlns:xsd=\"http://www.w3.org/2001/XMLSchema\">\n"
  "  <Title>The Test Issue</Title>\n"
  "  <Series>Regression City</Series>\n"
  "  <Number>20</Number>\n"
  "  <Volume>2026</Volume>\n"
  "  <Writer>Ada Author</Writer>\n"
  "  <Penciller>Pablo Penciller</Penciller>\n"
  "  <Publisher>Sweep Comics</Publisher>\n"
  "  <Genre>Testing</Genre>\n"
  "</ComicInfo>\n";

/* ── Synthetic archive writer (libarchive, zip format) ─────────────── */

static void
write_entry (struct archive *a, const char *name,
             const void *data, size_t len)
{
  struct archive_entry *entry = archive_entry_new ();
  archive_entry_set_pathname (entry, name);
  archive_entry_set_size (entry, (gint64) len);
  archive_entry_set_filetype (entry, AE_IFREG);
  archive_entry_set_perm (entry, 0644);
  if (archive_write_header (a, entry) != ARCHIVE_OK)
    g_error ("archive_write_header(%s): %s", name, archive_error_string (a));
  if (len > 0 && archive_write_data (a, data, len) != (la_ssize_t) len)
    g_error ("archive_write_data(%s): %s", name, archive_error_string (a));
  archive_entry_free (entry);
}

/* Writes a two-page zip comic; `with_info` adds a ComicInfo.xml. */
static char *
write_comic_zip (const char *dir, const char *filename, gboolean with_info)
{
  char *path = g_build_filename (dir, filename, NULL);
  struct archive *a = archive_write_new ();
  g_assert_nonnull (a);
  archive_write_set_format_zip (a);
  /* Sparseness options don't matter; just take the defaults. */
  if (archive_write_open_filename (a, path) != ARCHIVE_OK)
    g_error ("archive_write_open_filename(%s): %s",
             path, archive_error_string (a));

  write_entry (a, "page001.png", RED_PNG, sizeof (RED_PNG));
  write_entry (a, "page002.png", RED_PNG, sizeof (RED_PNG));
  if (with_info)
    write_entry (a, "ComicInfo.xml", COMICINFO_XML,
                 strlen (COMICINFO_XML));

  if (archive_write_close (a) != ARCHIVE_OK ||
      archive_write_free (a) != ARCHIVE_OK)
    g_error ("archive write failed: %s", archive_error_string (a));
  return path;
}

/* ── 1. ComicInfo ──────────────────────────────────────────────────── */

static void
check_table (GHashTable *meta)
{
  g_assert_nonnull (meta);
  g_assert_cmpstr (g_hash_table_lookup (meta, "title"), ==,
                   "The Test Issue");
  g_assert_cmpstr (g_hash_table_lookup (meta, "series"), ==,
                   "Regression City");
  g_assert_cmpstr (g_hash_table_lookup (meta, "number"), ==, "20");
  g_assert_cmpstr (g_hash_table_lookup (meta, "volume"), ==, "2026");
  g_assert_cmpstr (g_hash_table_lookup (meta, "author"), ==, "Ada Author");
  g_assert_cmpstr (g_hash_table_lookup (meta, "penciller"), ==,
                   "Pablo Penciller");
  g_assert_cmpstr (g_hash_table_lookup (meta, "publisher"), ==,
                   "Sweep Comics");
  g_assert_cmpstr (g_hash_table_lookup (meta, "genre"), ==, "Testing");
}

static void
test_comicinfo (const char *dir)
{
  g_test_message ("comicinfo: parse + archive extraction");

  /* In-memory parse. */
  GHashTable *parsed = fw_comicinfo_parse (COMICINFO_XML,
                                           strlen (COMICINFO_XML));
  check_table (parsed);
  g_hash_table_unref (parsed);

  /* Garbage and empty inputs must not crash or produce tables. */
  g_assert_null (fw_comicinfo_parse ("not xml at all", 13));
  g_assert_null (fw_comicinfo_parse (NULL, 0));
  const char *wrong_root = "<?xml version=\"1.0\"?><NotComicInfo/>";
  g_assert_null (fw_comicinfo_parse (wrong_root, strlen (wrong_root)));

  /* Archive walk (ZIP via the same path CBZ uses). */
  char *cbz = write_comic_zip (dir, "regress.cbz", TRUE);
  GHashTable *meta = fw_comicinfo_extract_from_path (cbz);
  check_table (meta);
  g_hash_table_unref (meta);

  /* No sidecar → NULL, and no crash. */
  char *plain = write_comic_zip (dir, "noinfo.cbz", FALSE);
  g_assert_null (fw_comicinfo_extract_from_path (plain));
  g_assert_null (fw_comicinfo_extract_from_path ("/nonexistent.cbz"));

  /* CBZ through the MuPDF backend: fz knows nothing here, so the
   * merged table is the ComicInfo one and the format row is absent. */
  GError *error = NULL;
  FwDocument *cbz_doc = fw_document_new_for_path (cbz, &error);
  g_assert_no_error (error);
  g_assert_nonnull (cbz_doc);
  GHashTable *cbz_meta = fw_document_get_metadata (cbz_doc);
  check_table (cbz_meta);
  g_hash_table_unref (cbz_meta);
  g_object_unref (cbz_doc);

  g_free (cbz);
  g_free (plain);
}

static void
test_cbr_metadata (const char *dir)
{
  g_test_message ("comicinfo: CBR backend get_metadata");

  /* A .cbr path routes to the libarchive backend even though this
   * fixture is a zip — the backend's reader accepts both. */
  char *cbr = write_comic_zip (dir, "regress.cbr", TRUE);
  GError *error = NULL;
  FwDocument *doc = fw_document_new_for_path (cbr, &error);
  g_assert_no_error (error);
  g_assert_nonnull (doc);
  g_assert_cmpint (fw_document_get_page_count (doc), ==, 2);

  GHashTable *meta = fw_document_get_metadata (doc);
  check_table (meta);
  g_assert_cmpstr (g_hash_table_lookup (meta, "format"), ==,
                   "Comic (RAR)");
  g_hash_table_unref (meta);
  g_object_unref (doc);

  /* Without a sidecar: metadata stays NULL (interface contract). */
  char *plain = write_comic_zip (dir, "noinfo.cbr", FALSE);
  FwDocument *doc2 = fw_document_new_for_path (plain, &error);
  g_assert_no_error (error);
  g_assert_null (fw_document_get_metadata (doc2));
  g_object_unref (doc2);

  g_free (cbr);
  g_free (plain);
}

/* ── 2. CBR cancellation must not be sticky ────────────────────────── */

static void
test_cbr_cancel_not_sticky (const char *dir)
{
  g_test_message ("cbr: cancel_render must not kill future renders");

  char *cbr = write_comic_zip (dir, "cancel.cbr", FALSE);
  GError *error = NULL;
  FwDocument *doc = fw_document_new_for_path (cbr, &error);
  g_assert_no_error (error);
  g_assert_nonnull (doc);

  /* Baseline render, then a scrub-style cancel, then render again.
   * The Phase 20 bug: the second render returned NULL forever. */
  cairo_surface_t *first = fw_document_render_page (doc, 0, 1.0, 0);
  g_assert_nonnull (first);
  cairo_surface_destroy (first);

  fw_document_cancel_render (doc);

  cairo_surface_t *after = fw_document_render_page (doc, 0, 1.0, 0);
  g_assert_nonnull (after);
  cairo_surface_destroy (after);

  /* And one through the handle path the cache actually uses. */
  gpointer handle = fw_document_open_page (doc, 1);
  g_assert_nonnull (handle);
  cairo_surface_t *via_handle =
    fw_document_render_page_from_handle (doc, handle, 1.0, 0);
  g_assert_nonnull (via_handle);
  cairo_surface_destroy (via_handle);
  fw_document_close_page (doc, handle);

  g_object_unref (doc);
  g_free (cbr);
}

/* ── 3. Search indicator clears when the scan finishes ─────────────── */

typedef struct {
  gboolean finished;
} SearchSpy;

static void
on_search_finished (FwSearch *s G_GNUC_UNUSED, gpointer user_data)
{
  SearchSpy *spy = user_data;
  spy->finished = TRUE;
}

static void
test_search_indicator_clears (const char *dir)
{
  g_test_message ("search: is_running clears after a natural finish");

  char *cbz = write_comic_zip (dir, "search.cbz", FALSE);
  GError *error = NULL;
  FwDocument *doc = fw_document_new_for_path (cbz, &error);
  g_assert_no_error (error);
  g_assert_nonnull (doc);

  FwSearch *search = fw_search_new ();
  fw_search_set_document (search, doc);

  SearchSpy spy = { .finished = FALSE };
  g_signal_connect (search, "search-finished",
                    G_CALLBACK (on_search_finished), &spy);

  fw_search_find (search, "zz-nothing", 0);
  g_assert_true (fw_search_is_running (search));

  /* Pump the main loop until the finished message lands (it is posted
   * via g_idle_add from the worker) with a wall-clock guard. */
  GTimer *timer = g_timer_new ();
  while (!spy.finished && g_timer_elapsed (timer, NULL) < 10.0)
    g_main_context_iteration (NULL, TRUE);
  g_timer_destroy (timer);

  g_assert_true (spy.finished);
  /* The Phase 20 bug: this stayed TRUE forever after a natural finish. */
  g_assert_false (fw_search_is_running (search));

  g_object_unref (search);
  g_object_unref (doc);
  g_free (cbz);
}

static void
wait_for_release (GWeakRef *weak)
{
  gint64 deadline = g_get_monotonic_time () + G_TIME_SPAN_SECOND;
  for (;;) {
    while (g_main_context_iteration (NULL, FALSE)) {}
    g_autoptr (GObject) alive = g_weak_ref_get (weak);
    if (!alive)
      return;
    g_assert_cmpint (g_get_monotonic_time (), <, deadline);
    g_usleep (1000);
  }
}

static void
count_geometry_changes (FwDocument *doc G_GNUC_UNUSED, guint *count)
{
  (*count)++;
}

static void
test_cbr_cancel_probe (const char *dir)
{
  g_autofree char *path = write_comic_zip (dir, "probe.cbr", FALSE);
  g_autoptr (GError) error = NULL;
  FwDocument *doc = fw_document_new_for_path (path, &error);
  g_assert_no_error (error);
  g_assert_nonnull (doc);

  guint changes = 0;
  g_signal_connect (doc, "geometry-changed",
                    G_CALLBACK (count_geometry_changes), &changes);
  fw_document_cancel_render (doc);
  GWeakRef weak;
  g_weak_ref_init (&weak, doc);
  g_object_unref (doc);
  wait_for_release (&weak);
  g_weak_ref_clear (&weak);
  g_assert_cmpuint (changes, ==, 0);
}

static void
test_search_clear_during_scan (const char *dir)
{
  g_autofree char *path = write_comic_zip (dir, "search.cbz", FALSE);
  g_autoptr (GError) error = NULL;
  g_autoptr (FwDocument) doc = fw_document_new_for_path (path, &error);
  g_assert_no_error (error);

  for (int i = 0; i < 30; i++) {
    FwSearch *search = fw_search_new ();
    fw_search_set_document (search, doc);
    fw_search_find (search, "first", 0);
    fw_search_find (search, "replacement", 1);
    fw_search_clear (search);
    fw_search_set_document (search, NULL);
    g_assert_false (fw_search_is_running (search));

    GWeakRef weak;
    g_weak_ref_init (&weak, search);
    g_object_unref (search);

    wait_for_release (&weak);
    g_weak_ref_clear (&weak);
  }
}

static void
test_cache_redraw_lifetime (const char *dir)
{
  if (!have_display) {
    g_test_skip ("GTK display unavailable");
    return;
  }

  g_autofree char *path = write_comic_zip (dir, "redraw.cbz", FALSE);
  g_autoptr (GError) error = NULL;
  g_autoptr (FwDocument) doc = fw_document_new_for_path (path, &error);
  g_assert_no_error (error);
  g_autoptr (GtkWidget) widget =
    g_object_ref_sink (gtk_box_new (GTK_ORIENTATION_VERTICAL, 0));
  FwCache *cache = fw_cache_new (doc, widget);

  /* Leave the redraw idle pending by waiting without dispatching the
   * main context. A ready thumbnail tells us the worker queued it. */
  gint64 deadline = g_get_monotonic_time () + G_TIME_SPAN_SECOND;
  while (!fw_cache_get_thumbnail (cache, 0, 2, 2)) {
    g_assert_cmpint (g_get_monotonic_time (), <, deadline);
    g_usleep (1000);
  }

  gpointer alive = cache;
  g_object_add_weak_pointer (G_OBJECT (cache), &alive);
  fw_cache_stop (cache);
  g_object_unref (cache);
  g_assert_null (alive);
}

/* ── Byte-cap slot trim (#19 pin) ──────────────────────────────────── *
 *
 * The byte-cap pass must trim in-priority pages' old-zoom slots once
 * the outside-priority victim pass is exhausted: a zoom storm over a
 * visible page used to retain every demoted surface forever (1.3+ GB,
 * failing stress-zoom-storm). The fixture renders one real-sized page
 * (600x600) under a 2 MB cap so a single demote + re-render overflows
 * it deterministically; the 2x2 RED_PNG fixture pages are far too small
 * to ever cross the cap. */

static guint32
png_crc32 (const guint8 *data, gsize len)
{
  guint32 crc = 0xFFFFFFFF;
  for (gsize i = 0; i < len; i++) {
    crc ^= data[i];
    for (int k = 0; k < 8; k++)
      crc = (crc >> 1) ^ (0xEDB88320u & (guint32) (-(gint32) (crc & 1)));
  }
  return crc ^ 0xFFFFFFFF;
}

static guint32
png_adler32 (const guint8 *data, gsize len)
{
  guint32 a = 1, b = 0;
  for (gsize i = 0; i < len; i++) {
    a = (a + data[i]) % 65521;
    b = (b + a) % 65521;
  }
  return (b << 16) | a;
}

static void
png_chunk (GByteArray *out, const char *type, const guint8 *data, gsize len)
{
  guint8 be[4];
  be[0] = (guint8) (len >> 24);
  be[1] = (guint8) (len >> 16);
  be[2] = (guint8) (len >> 8);
  be[3] = (guint8) len;
  g_byte_array_append (out, be, 4);
  g_byte_array_append (out, (const guint8 *) type, 4);
  g_byte_array_append (out, data, len);
  GByteArray *tmp = g_byte_array_new ();
  g_byte_array_append (tmp, (const guint8 *) type, 4);
  g_byte_array_append (tmp, data, len);
  guint32 crc = png_crc32 (tmp->data, tmp->len);
  g_byte_array_unref (tmp);
  be[0] = (guint8) (crc >> 24);
  be[1] = (guint8) (crc >> 16);
  be[2] = (guint8) (crc >> 8);
  be[3] = (guint8) crc;
  g_byte_array_append (out, be, 4);
}

/* A W×H solid-color 8-bit RGB PNG whose IDAT carries stored
 * (uncompressed) deflate blocks: valid zlib with no zlib dependency in
 * the test itself (the decoder still inflates, but stored blocks are
 * trivially valid input). */
static guint8 *
build_solid_png (int w, int h, gsize *out_len)
{
  gsize stride = 1 + (gsize) w * 3;   /* filter byte + RGB */
  gsize raw_len = (gsize) h * stride;
  guint8 *raw = g_malloc0 (raw_len);  /* filter bytes stay 0 = none */

  GByteArray *idat = g_byte_array_new ();
  g_byte_array_append (idat, (const guint8 *) "\x78\x01", 2);
  gsize off = 0;
  do {
    gsize n = raw_len - off > 65535 ? 65535 : raw_len - off;
    guint8 hdr[5] = {
      (guint8) ((off + n) == raw_len ? 1 : 0),  /* BFINAL, BTYPE=00 */
      (guint8) (n & 0xff), (guint8) ((n >> 8) & 0xff),
      (guint8) (~n & 0xff), (guint8) ((~n >> 8) & 0xff),
    };
    g_byte_array_append (idat, hdr, 5);
    g_byte_array_append (idat, raw + off, n);
    off += n;
  } while (off < raw_len);
  guint32 ad = png_adler32 (raw, raw_len);
  guint8 ad_be[4] = {
    (guint8) (ad >> 24), (guint8) (ad >> 16), (guint8) (ad >> 8), (guint8) ad,
  };
  g_byte_array_append (idat, ad_be, 4);
  g_free (raw);

  GByteArray *png = g_byte_array_new ();
  g_byte_array_append (png, (const guint8 *) "\x89PNG\r\n\x1a\n", 8);
  guint8 ihdr[13] = {
    (guint8) (w >> 24), (guint8) (w >> 16), (guint8) (w >> 8), (guint8) w,
    (guint8) (h >> 24), (guint8) (h >> 16), (guint8) (h >> 8), (guint8) h,
    8,   /* bit depth */
    2,   /* color type: truecolor RGB */
    0, 0, 0,
  };
  png_chunk (png, "IHDR", ihdr, sizeof ihdr);
  png_chunk (png, "IDAT", idat->data, idat->len);
  png_chunk (png, "IEND", (const guint8 *) "", 0);
  g_byte_array_unref (idat);
  *out_len = png->len;
  return g_byte_array_free (png, FALSE);
}

/* One 600x600 page: a single-page document keeps every store on page 0,
 * so no second page's parallel render can race the byte measurements.
 * One rendered surface at zoom 1 is ~1.4 MB, so a 2 MB cap overflows
 * after a single demote plus re-render. */
static void
write_big_comic_zip (const char *dir, const char *filename)
{
  gsize len = 0;
  guint8 *png = build_solid_png (600, 600, &len);
  char *path = g_build_filename (dir, filename, NULL);
  struct archive *a = archive_write_new ();
  g_assert_nonnull (a);
  archive_write_set_format_zip (a);
  g_assert_cmpint (archive_write_open_filename (a, path), ==, ARCHIVE_OK);
  write_entry (a, "page001.png", png, (gint64) len);
  g_assert_cmpint (archive_write_close (a), ==, ARCHIVE_OK);
  g_assert_cmpint (archive_write_free (a), ==, ARCHIVE_OK);
  g_free (png);
  g_free (path);
}

static void
test_cache_bytes_cap_trims_prev_slots (const char *dir)
{
  if (!have_display) {
    g_test_skip ("GTK display unavailable");
    return;
  }

  /* Read at fw_cache_new: 2 MB, under one zoom-1 surface (~1.4 MB) plus
   * one demoted slot. */
  g_setenv ("FW_CACHE_BYTES_CAP_MB", "2", TRUE);

  write_big_comic_zip (dir, "cap.cbz");
  char *cbz = g_build_filename (dir, "cap.cbz", NULL);
  g_autoptr (GError) error = NULL;
  g_autoptr (FwDocument) doc = fw_document_new_for_path (cbz, &error);
  g_assert_no_error (error);
  g_free (cbz);
  g_autoptr (GtkWidget) widget =
    g_object_ref_sink (gtk_box_new (GTK_ORIENTATION_VERTICAL, 0));
  FwCache *cache = fw_cache_new (doc, widget);

  int vis[1] = { 0 };
  double pw = 0, ph = 0;
  fw_document_get_page_size (doc, 0, &pw, &ph);
  g_assert_cmpfloat (pw, >, 0);
  g_assert_cmpfloat (ph, >, 0);
  /* ARGB32 surface bytes at zoom 1 and zoom 2 (scale factor 1 here);
   * thresholds derive from these instead of assuming MuPDF's DPI. */
  gsize surf1 = (gsize) (4.0 * pw * ph);
  gsize surf2 = (gsize) (4.0 * pw * ph * 4.0);

  fw_cache_start (cache, 1.0, 0);
  fw_cache_set_priority (cache, vis, 1);

  /* Wait for the zoom-1 render of page 0 to land. */
  gint64 deadline = g_get_monotonic_time () + 30 * G_TIME_SPAN_SECOND;
  while (fw_cache_get_cached_bytes (cache) < surf1 * 3 / 4) {
    g_assert_cmpint (g_get_monotonic_time (), <, deadline);
    g_usleep (20000);
  }

  /* Demote: fw_cache_start keeps the zoom-1 surface as a slot, and the
   * zoom-2 re-render lands a ~4x bigger current surface on top. Poll
   * until that store happens — with a single-page document, every store
   * is page 0's, so this readback has no race against a sibling render. */
  fw_cache_start (cache, 2.0, 0);
  fw_cache_set_priority (cache, vis, 1);
  gsize one_slot = fw_cache_get_cached_bytes (cache);
  deadline = g_get_monotonic_time () + 30 * G_TIME_SPAN_SECOND;
  gsize now;
  while ((now = fw_cache_get_cached_bytes (cache))
         < one_slot + surf2 * 3 / 4) {
    g_assert_cmpint (g_get_monotonic_time (), <, deadline);
    g_usleep (20000);
  }

  /* The eviction pass: page 0 is the only entry and it is in-priority,
   * so the outside-priority victim pass is empty and the cap can only
   * be approached by trimming the page's old-zoom slots. */
  gsize before = fw_cache_get_cached_bytes (cache);
  fw_cache_set_priority (cache, vis, 1);
  gsize after = fw_cache_get_cached_bytes (cache);

  g_assert_cmpuint (after, <, before);
  g_assert_cmpuint (before - after, >=, surf1 / 2);
  /* The visible page's live current surface must have survived. */
  g_assert_nonnull (fw_cache_get_texture (cache, 0));

  fw_cache_stop (cache);
  g_object_unref (cache);
  g_unsetenv ("FW_CACHE_BYTES_CAP_MB");
}

/* ── fw-state corrupt-entry guards (#18 pin) ──────────────────────── *
 *
 * A non-object entry in state.json (null / string / array / number)
 * used to feed json_object_get_object_member's criticals straight into
 * cascading NULL reads — aborting under G_DEBUG=fatal-criticals. Load
 * and prune must treat such entries as absent/invalid without emitting
 * a single critical: this test promotes criticals to fatal, so one
 * slip anywhere in the state layer kills the suite. Isolates
 * XDG_DATA_HOME at a tmp dir so the host's real state file is never
 * touched. */

/* ── fw-state on-save cap (#38 pin) ───────────────────────────────── *
 *
 * The documented 500-entry bound was only enforced by the startup
 * prune: a single session saving past 500 distinct documents grew the
 * file past the cap (and paid the growing serialization cost on every
 * save after). The cap is now enforced inside fw_state_save. Seeded
 * timestamps are staggered by whole seconds so the eviction victim is
 * deterministic. */

static void
test_state_cap_on_save (void)
{
  g_assert_true (g_str_has_prefix (g_get_user_data_dir (),
                                   state_isolation_dir));

  g_autofree char *state_dir =
    g_build_filename (g_get_user_data_dir (), "framework", NULL);
  g_mkdir_with_parents (state_dir, 0755);
  g_autofree char *state_path =
    g_build_filename (state_dir, "state.json", NULL);
  g_autoptr (GError) error = NULL;

  /* Seed 500 entries with distinct whole-second timestamps:
   * /tmp/cap-doc-000.pdf is the oldest. */
  GString *seed = g_string_new ("{\n");
  for (int i = 0; i < 500; i++) {
    g_autoptr (GDateTime) t =
      g_date_time_new_from_unix_utc (1700000000 + (gint64) i);
    g_autofree char *ts = g_date_time_format_iso8601 (t);
    g_string_append_printf (seed,
      "  \"/tmp/cap-doc-%03d.pdf\": { \"page\": 1, "
      "\"zoom_mode\": \"manual\", "
      "\"last_opened\": \"%s\" }%s\n",
      i, ts, i < 499 ? "," : "");
  }
  g_string_append (seed, "}\n");
  g_assert_true (g_file_set_contents (state_path, seed->str, -1, NULL));
  g_string_free (seed, TRUE);

  /* The 501st distinct save must evict the oldest entry. */
  FwDocumentState st = { .page = 7, .scroll_position = 0.25,
                         .zoom_level = 1.0,
                         .zoom_mode = (char *) "manual",
                         .rotation = 0 };
  fw_state_save ("/tmp/cap-doc-new.pdf", &st);

  g_autoptr (JsonParser) parser = json_parser_new ();
  g_assert_true (json_parser_load_from_file (parser, state_path, &error));
  g_assert_no_error (error);
  JsonObject *root = json_node_get_object (json_parser_get_root (parser));
  g_assert_nonnull (root);
  g_assert_cmpuint (g_list_length (json_object_get_members (root)), ==, 500);
  g_assert_false (json_object_has_member (root, "/tmp/cap-doc-000.pdf"));
  g_assert_true (json_object_has_member (root, "/tmp/cap-doc-001.pdf"));
  g_assert_true (json_object_has_member (root, "/tmp/cap-doc-new.pdf"));

  /* Re-saving an entry that already exists at the cap evicts nothing. */
  fw_state_save ("/tmp/cap-doc-new.pdf", &st);
  g_autoptr (JsonParser) parser2 = json_parser_new ();
  g_assert_true (json_parser_load_from_file (parser2, state_path, &error));
  g_assert_no_error (error);
  JsonObject *root2 = json_node_get_object (json_parser_get_root (parser2));
  g_assert_nonnull (root2);
  g_assert_cmpuint (g_list_length (json_object_get_members (root2)), ==, 500);
  g_assert_true (json_object_has_member (root2, "/tmp/cap-doc-001.pdf"));
  g_assert_true (json_object_has_member (root2, "/tmp/cap-doc-new.pdf"));
}

/* ── legacy view_mode key (#46 pin) ──────────────────────────────── *
 *
 * The dormant view_mode field was removed from FwDocumentState and new
 * saves omit the key; entries written by older builds must still load
 * with their real fields intact. */

static void
test_state_legacy_view_mode_tolerated (void)
{
  g_assert_true (g_str_has_prefix (g_get_user_data_dir (),
                                   state_isolation_dir));

  g_autofree char *state_dir =
    g_build_filename (g_get_user_data_dir (), "framework", NULL);
  g_mkdir_with_parents (state_dir, 0755);
  g_autofree char *state_path =
    g_build_filename (state_dir, "state.json", NULL);
  g_autoptr (GError) error = NULL;

  g_autoptr (GDateTime) now = g_date_time_new_now_utc ();
  g_autofree char *ts = g_date_time_format_iso8601 (now);
  g_autofree char *legacy = g_strdup_printf (
    "{\n"
    "  \"/tmp/legacy.pdf\": {\n"
    "    \"page\": 42,\n"
    "    \"scroll_position\": 0.6,\n"
    "    \"zoom_level\": 1.5,\n"
    "    \"zoom_mode\": \"fit-width\",\n"
    "    \"view_mode\": \"continuous\",\n"
    "    \"rotation\": 0,\n"
    "    \"last_opened\": \"%s\"\n"
    "  }\n"
    "}\n", ts);
  g_assert_true (g_file_set_contents (state_path, legacy, -1, NULL));

  /* A pre-v1.0.13 entry loads, view_mode key ignored, rest intact. */
  FwDocumentState *loaded = fw_state_load ("/tmp/legacy.pdf");
  g_assert_nonnull (loaded);
  g_assert_cmpint (loaded->page, ==, 42);
  g_assert_cmpfloat (loaded->scroll_position, >=, 0.59);
  g_assert_cmpfloat (loaded->scroll_position, <=, 0.61);
  g_assert_cmpstr (loaded->zoom_mode, ==, "fit-width");
  fw_document_state_free (loaded);

  /* New saves omit the key while retaining the other fields. */
  FwDocumentState st = { .page = 3, .scroll_position = 0.4,
                         .zoom_level = 2.0,
                         .zoom_mode = (char *) "manual",
                         .rotation = 90 };
  fw_state_save ("/tmp/legacy.pdf", &st);

  g_autoptr (JsonParser) parser = json_parser_new ();
  g_assert_true (json_parser_load_from_file (parser, state_path, &error));
  g_assert_no_error (error);
  JsonObject *root = json_node_get_object (json_parser_get_root (parser));
  JsonObject *entry = json_object_get_object_member (root, "/tmp/legacy.pdf");
  g_assert_nonnull (entry);
  g_assert_false (json_object_has_member (entry, "view_mode"));
  g_assert_cmpint ((int) json_object_get_int_member (entry, "page"), ==, 3);
  g_assert_cmpint ((int) json_object_get_int_member (entry, "rotation"), ==, 90);
}

static void
test_state_corrupt_entries (void)
{
  /* Promote criticals to abort for this whole run: the invariant under
   * test is "no criticals", and this makes any violation loud. */
  g_log_set_always_fatal (G_LOG_LEVEL_CRITICAL);

  /* $XDG_DATA_HOME is isolated in main() before GTK resolves it (GLib
   * caches the dir at first use, so a test-time setenv is too late).
   * Verify the isolation actually took before writing anything. */
  g_assert_true (g_str_has_prefix (g_get_user_data_dir (),
                                   state_isolation_dir));

  g_autofree char *state_dir =
    g_build_filename (g_get_user_data_dir (), "framework", NULL);
  g_mkdir_with_parents (state_dir, 0755);
  g_autofree char *state_path =
    g_build_filename (state_dir, "state.json", NULL);
  g_autoptr (GError) error = NULL;

  g_autoptr (GDateTime) now = g_date_time_new_now_utc ();
  g_autofree char *ts = g_date_time_format_iso8601 (now);
  g_autofree char *corrupt = g_strdup_printf (
    "{\n"
    "  \"/tmp/null-entry.pdf\": null,\n"
    "  \"/tmp/string-entry.pdf\": \"hello\",\n"
    "  \"/tmp/array-entry.pdf\": [1, 2, 3],\n"
    "  \"/tmp/number-entry.pdf\": 42,\n"
    "  \"/tmp/valid.pdf\": {\n"
    "    \"page\": 3,\n"
    "    \"scroll_position\": 0.5,\n"
    "    \"zoom_level\": 1.25,\n"
    "    \"zoom_mode\": \"fit-page\",\n"
    "    \"view_mode\": \"continuous\",\n"
    "    \"rotation\": 90,\n"
    "    \"last_opened\": \"%s\"\n"
    "  }\n"
    "}\n", ts);
  g_assert_true (g_file_set_contents (state_path, corrupt, -1, NULL));

  /* Load: corrupt entries read as absent; the valid entry round-trips
   * (zoom_mode included — the field v1.0.8 starts honoring). */
  const char *corrupt_keys[] = {
    "/tmp/null-entry.pdf", "/tmp/string-entry.pdf",
    "/tmp/array-entry.pdf", "/tmp/number-entry.pdf",
  };
  for (gsize i = 0; i < G_N_ELEMENTS (corrupt_keys); i++)
    g_assert_null (fw_state_load (corrupt_keys[i]));
  FwDocumentState *valid = fw_state_load ("/tmp/valid.pdf");
  g_assert_nonnull (valid);
  g_assert_cmpint (valid->page, ==, 3);
  g_assert_cmpfloat (valid->zoom_level, >=, 1.24);
  g_assert_cmpfloat (valid->zoom_level, <=, 1.26);
  g_assert_cmpstr (valid->zoom_mode, ==, "fit-page");
  g_assert_cmpint (valid->rotation, ==, 90);
  fw_document_state_free (valid);

  /* Prune: the four corrupt entries are invalid (no readable
   * timestamp) and must be dropped quietly; the fresh valid entry
   * stays. */
  fw_state_prune ();

  g_assert_true (g_file_test (state_path, G_FILE_TEST_EXISTS));
  g_autoptr (JsonParser) parser = json_parser_new ();
  g_assert_true (json_parser_load_from_file (parser, state_path, &error));
  g_assert_no_error (error);
  JsonNode *root_node = json_parser_get_root (parser);
  g_assert_nonnull (root_node);
  g_assert_true (JSON_NODE_HOLDS_OBJECT (root_node));
  JsonObject *root = json_node_get_object (root_node);
  g_assert_nonnull (root);
  g_assert_false (json_object_has_member (root, "/tmp/null-entry.pdf"));
  g_assert_false (json_object_has_member (root, "/tmp/string-entry.pdf"));
  g_assert_false (json_object_has_member (root, "/tmp/array-entry.pdf"));
  g_assert_false (json_object_has_member (root, "/tmp/number-entry.pdf"));
  g_assert_true (json_object_has_member (root, "/tmp/valid.pdf"));
}

/* ── F9 filter reveal (#42 pin) ───────────────────────────────────── *
 *
 * Opening the TOC sidebars exposes a live filter entry — but both
 * GtkSearchBars shipped with search-mode FALSE, so the (visible) entry
 * never mapped and could not be clicked or reached by keyboard; the
 * reflow sidebar additionally had no key-capture fallback. set_toc now
 * opens the bar whenever a TOC exists and closes it for TOC-less
 * documents, and the reflow sidebar captures keys like the fixed one. */

static void
pump_main (guint ms)
{
  gint64 deadline = g_get_monotonic_time () + (gint64) ms * 1000;
  GMainContext *mc = g_main_context_default ();
  while (g_get_monotonic_time () < deadline)
    {
      while (g_main_context_pending (mc))
        g_main_context_iteration (mc, FALSE);
      g_usleep (10000);
    }
}

static void
test_sidebar_filter_revealed (void)
{
  if (!have_display) {
    g_test_skip ("GTK display unavailable");
    return;
  }

  /* Fixed-layout sidebar: populated TOC opens the bar and the entry
   * actually maps. */
  GtkWidget *win = gtk_window_new ();
  gtk_window_set_default_size (GTK_WINDOW (win), 400, 600);
  FwSidebar *fixed = FW_SIDEBAR (g_object_ref_sink (fw_sidebar_new ()));
  gtk_window_set_child (GTK_WINDOW (win), GTK_WIDGET (fixed));

  FwTocNode *toc = fw_toc_node_new ("Chapter 1", 0);
  toc->next = fw_toc_node_new ("Chapter 2", 5);
  fw_sidebar_set_toc (fixed, toc);
  fw_toc_node_free (toc);

  gtk_window_present (GTK_WINDOW (win));
  pump_main (200);

  GtkWidget *content = gtk_widget_get_first_child (GTK_WIDGET (fixed));
  GtkWidget *bar = gtk_widget_get_first_child (content);
  GtkWidget *entry = gtk_search_bar_get_child (GTK_SEARCH_BAR (bar));
  g_assert_nonnull (entry);
  if (!gtk_widget_get_visible (entry) ||
      !gtk_search_bar_get_search_mode (GTK_SEARCH_BAR (bar)) ||
      !gtk_widget_get_mapped (entry))
    {
      g_test_fail ();
      g_test_message ("fixed sidebar: visible=%d mode=%d mapped=%d",
                      gtk_widget_get_visible (entry),
                      gtk_search_bar_get_search_mode (GTK_SEARCH_BAR (bar)),
                      gtk_widget_get_mapped (entry));
    }

  fw_sidebar_set_toc (fixed, NULL);
  g_assert_false (gtk_widget_get_visible (entry));
  g_assert_false (gtk_search_bar_get_search_mode (GTK_SEARCH_BAR (bar)));
  gtk_window_destroy (GTK_WINDOW (win));
  g_object_unref (fixed);

  /* Reflow sidebar: same contract, plus the key-capture fallback. */
  GtkWidget *rwin = gtk_window_new ();
  gtk_window_set_default_size (GTK_WINDOW (rwin), 400, 600);
  FwReflowSidebar *reflow =
    FW_REFLOW_SIDEBAR (g_object_ref_sink (fw_reflow_sidebar_new ()));
  gtk_window_set_child (GTK_WINDOW (rwin), GTK_WIDGET (reflow));

  GListStore *store = g_list_store_new (FW_TYPE_REFLOW_TOC_ITEM);
  g_list_store_append (store, fw_reflow_toc_item_new ("One", "s0"));
  g_list_store_append (store, fw_reflow_toc_item_new ("Two", "s1"));
  fw_reflow_sidebar_set_toc (reflow, G_LIST_MODEL (store));
  g_object_unref (store);

  gtk_window_present (GTK_WINDOW (rwin));
  pump_main (200);

  GtkWidget *rcontent = gtk_widget_get_first_child (GTK_WIDGET (reflow));
  GtkWidget *rbar = gtk_widget_get_first_child (rcontent);
  GtkWidget *rentry = gtk_search_bar_get_child (GTK_SEARCH_BAR (rbar));
  g_assert_nonnull (rentry);
  if (!gtk_widget_get_visible (rentry) ||
      !gtk_search_bar_get_search_mode (GTK_SEARCH_BAR (rbar)) ||
      !gtk_widget_get_mapped (rentry))
    {
      g_test_fail ();
      g_test_message ("reflow sidebar: visible=%d mode=%d mapped=%d",
                      gtk_widget_get_visible (rentry),
                      gtk_search_bar_get_search_mode (GTK_SEARCH_BAR (rbar)),
                      gtk_widget_get_mapped (rentry));
    }
  if (gtk_search_bar_get_key_capture_widget (GTK_SEARCH_BAR (rbar)) !=
      GTK_WIDGET (reflow))
    {
      g_test_fail ();
      g_test_message ("reflow sidebar lost its key-capture widget");
    }

  fw_reflow_sidebar_set_toc (reflow, NULL);
  g_assert_false (gtk_widget_get_visible (rentry));
  g_assert_false (gtk_search_bar_get_search_mode (GTK_SEARCH_BAR (rbar)));
  gtk_window_destroy (GTK_WINDOW (rwin));
  g_object_unref (reflow);
}

/* ── search-count label modes (#39 pin) ──────────────────────────── *
 *
 * The reflow branch used to pin a fake ordinal (current = 0) into the
 * "N of M" formatter, so every reflow search claimed "1 of N" no
 * matter which match was active. The formatter is extracted into
 * fw_search_format_label: fixed layout keeps the ordinal, reflow shows
 * the honest total. */

static void
test_search_label_format (void)
{
  char buf[64];

  /* Reflow: the total only, cycling or not. */
  fw_search_format_label (buf, sizeof buf, -1, 3, FALSE, FALSE);
  g_assert_cmpstr (buf, ==, "3");
  fw_search_format_label (buf, sizeof buf, -1, 3, FALSE, TRUE);
  g_assert_cmpstr (buf, ==, "3+");

  /* Fixed layout: the real ordinal. */
  fw_search_format_label (buf, sizeof buf, 1, 5, TRUE, FALSE);
  g_assert_cmpstr (buf, ==, "2 of 5");
  fw_search_format_label (buf, sizeof buf, 0, 5, TRUE, TRUE);
  g_assert_cmpstr (buf, ==, "1 of 5+");

  /* Nothing yet. */
  fw_search_format_label (buf, sizeof buf, -1, 0, FALSE, TRUE);
  g_assert_cmpstr (buf, ==, "Searching…");
  fw_search_format_label (buf, sizeof buf, -1, 0, TRUE, FALSE);
  g_assert_cmpstr (buf, ==, "");

  /* Wiring pin: the reflow branch in fw-window.c must request no
   * ordinal, and the fake-ordinal pin must stay gone. */
  const char *srcdir = g_getenv ("G_TEST_SRCDIR");
  g_autofree char *path =
    srcdir && srcdir[0]
      ? g_build_filename (srcdir, "src", "fw-window.c", NULL)
      : g_strdup ("src/fw-window.c");
  g_autofree char *text = NULL;
  if (!g_file_get_contents (path, &text, NULL, NULL))
    {
      g_test_skip ("src/fw-window.c not found (run via meson test)");
      return;
    }
  if (!strstr (text, "has_ordinal = FALSE;"))
    {
      g_test_fail ();
      g_test_message ("the reflow branch must pass has_ordinal = FALSE");
    }
  if (strstr (text, "current = count > 0 ? 0 : -1;"))
    {
      g_test_fail ();
      g_test_message ("the fake reflow ordinal returned");
    }
}

static void
test_sidebar_models_released (void)
{
  if (!have_display) {
    g_test_skip ("GTK display unavailable");
    return;
  }

  GtkWidget *fixed = g_object_ref_sink (GTK_WIDGET (fw_sidebar_new ()));
  /* Structure (v1.0.11): sidebar → content box (filter bar + scroll) |
   * placeholder; the model chain under the list view is unchanged
   * (selection → tree model → root store). */
  GtkWidget *fixed_content = gtk_widget_get_first_child (fixed);
  GtkWidget *fixed_bar = gtk_widget_get_first_child (fixed_content);
  GtkWidget *fixed_scroll = gtk_widget_get_next_sibling (fixed_bar);
  GtkWidget *fixed_list = gtk_scrolled_window_get_child (GTK_SCROLLED_WINDOW (fixed_scroll));
  GtkSelectionModel *fixed_selection = gtk_list_view_get_model (GTK_LIST_VIEW (fixed_list));
  gpointer tree = gtk_single_selection_get_model (GTK_SINGLE_SELECTION (fixed_selection));
  gpointer root = gtk_tree_list_model_get_model (GTK_TREE_LIST_MODEL (tree));
  g_object_add_weak_pointer (G_OBJECT (tree), &tree);
  g_object_add_weak_pointer (G_OBJECT (root), &root);

  GtkWidget *reflow = g_object_ref_sink (GTK_WIDGET (fw_reflow_sidebar_new ()));
  /* Structure (v1.0.11): sidebar → content box (filter bar + scroll);
   * the model chain under the list view is unchanged (selection →
   * filter model → store). */
  GtkWidget *reflow_box = gtk_widget_get_first_child (reflow);
  GtkWidget *reflow_bar = gtk_widget_get_first_child (reflow_box);
  GtkWidget *reflow_scroll = gtk_widget_get_next_sibling (reflow_bar);
  GtkWidget *reflow_list = gtk_scrolled_window_get_child (GTK_SCROLLED_WINDOW (reflow_scroll));
  gpointer reflow_selection = gtk_list_view_get_model (GTK_LIST_VIEW (reflow_list));
  g_object_add_weak_pointer (G_OBJECT (reflow_selection), &reflow_selection);

  g_object_unref (fixed);
  g_object_unref (reflow);
  g_assert_null (tree);
  g_assert_null (root);
  g_assert_null (reflow_selection);
}

/* ── Window action seams (#45, #47, #50 pins) ─────────────────────── *
 *
 * Print is a fixed-layout-only capability: it must be genuinely
 * DISABLED on empty and reflow windows (the honest disable, not a
 * silent no-op) and enabled on fixed-layout ones. Reload must be
 * enabled for any open document. The observables are the actions'
 * enabled state; print doubles as the "is a document alive" probe for
 * the auto-reload recovery net: a failed auto-reload must keep the
 * file watch armed so the next valid replacement reopens (#47). */

static gboolean
window_action_enabled (FwWindow *win, const char *action)
{
  return g_action_group_get_action_enabled (G_ACTION_GROUP (win), action);
}

static gboolean
wait_window_action (FwWindow *win, const char *action, gboolean want,
                    guint timeout_ms)
{
  GTimer *t = g_timer_new ();
  GMainContext *mc = g_main_context_default ();
  while (g_timer_elapsed (t, NULL) < timeout_ms / 1000.0)
    {
      if (window_action_enabled (win, action) == want)
        {
          g_timer_destroy (t);
          return TRUE;
        }
      while (g_main_context_pending (mc))
        g_main_context_iteration (mc, FALSE);
      g_usleep (20000);
    }
  g_timer_destroy (t);
  return FALSE;
}

static void
test_window_print_reload_seams (void)
{
  if (!have_display) {
    g_test_skip ("GTK display unavailable");
    return;
  }

  FwWindow *win = FW_WINDOW (g_object_ref_sink (fw_window_new (NULL)));
  gtk_window_present (GTK_WINDOW (win));
  pump_main (200);

  /* Empty window: both actions disabled (#45). */
  g_assert_false (window_action_enabled (win, "print"));
  g_assert_false (window_action_enabled (win, "reload"));

  g_autofree char *dir = g_dir_make_tmp ("fw-regress-winseam-XXXXXX", NULL);
  g_autofree char *pdf = g_build_filename (dir, "doc.pdf", NULL);
  g_autofree char *txt = g_build_filename (dir, "doc.txt", NULL);
  g_assert_true (g_file_set_contents (txt,
    "# Seam fixture\n\nPlain reflow body.\n", -1, NULL));

  /* Fixed-layout open: both enabled. */
  write_minimal_pdf (pdf, 1);
  fw_window_open_file (win, pdf);
  pump_main (300);
  g_assert_true (window_action_enabled (win, "print"));
  g_assert_true (window_action_enabled (win, "reload"));

  /* Reflow open: Print honestly disabled, Reload available (#45).
   * WebKit's activity timer queries the display's keyboard seat when a
   * WebView exists, and a headless compositor announces no seat, so
   * this half of the pin needs a seat-capable display; the fixed-
   * layout half below runs anywhere. */
  gboolean has_seat =
    gdk_display_get_default_seat (gdk_display_get_default ()) != NULL;
  if (has_seat)
    {
      fw_window_open_file (win, txt);
      pump_main (300);
      g_assert_false (window_action_enabled (win, "print"));
      g_assert_true (window_action_enabled (win, "reload"));
    }
  else
    g_test_message ("reflow print-disable pin skipped: no keyboard seat "
                    "on this display");

  /* #47: the file watch must survive a failed auto-reload. Switch
     back to the PDF, overwrite it with garbage (an editor mid-write),
     and let the auto-reload drop the window to empty — then a valid
     replacement at the SAME path must reopen automatically, twice. */
  fw_window_open_file (win, pdf);
  pump_main (300);
  g_assert_true (window_action_enabled (win, "print"));

  /* The reload attempt on garbage makes MuPDF emit a warning through
     the backend's callback; this binary makes warnings fatal (g_test),
     so drop the always-fatal mask to the default for the failure
     cycles and restore it after. */
  GLogLevelFlags saved_fatal = g_log_set_always_fatal (G_LOG_FATAL_MASK);
  for (int cycle = 0; cycle < 2; cycle++)
    {
      g_assert_true (g_file_set_contents (pdf, "not a pdf", -1, NULL));
      if (!wait_window_action (win, "print", FALSE, 8000))
        {
          g_test_fail ();
          g_test_message ("cycle %d: auto-reload of garbage did not "
                          "drop the window to empty", cycle);
          break;
        }
      /* The stale monitor from before the failed attempt must still
         be armed: the next valid write reopens. */
      g_autofree char *tmp = g_strdup_printf ("%s.replacement", pdf);
      write_minimal_pdf (tmp, cycle + 1);
      g_assert_true (g_rename (tmp, pdf) == 0);
      if (!wait_window_action (win, "print", TRUE, 8000))
        {
          g_test_fail ();
          g_test_message ("cycle %d: the file watch died after the "
                          "failed auto-reload (#47)", cycle);
          break;
        }
    }
  g_log_set_always_fatal (saved_fatal);

  gtk_window_destroy (GTK_WINDOW (win));
  g_object_unref (win);
  (void) g_remove (pdf);
  (void) g_remove (txt);
  g_rmdir (dir);
}

/* ── Harness ───────────────────────────────────────────────────────── */

typedef struct {
  const char *dir;
} Fixture;

static Fixture fixture;

static void
setup (void)
{
  GError *error = NULL;
  fixture.dir = g_dir_make_tmp ("fw-regress-XXXXXX", &error);
  g_assert_no_error (error);
}

static void
teardown (void)
{
  const char *files[] = { "regress.cbz", "noinfo.cbz", "regress.cbr",
                          "noinfo.cbr", "cancel.cbr", "search.cbz", "redraw.cbz", "probe.cbr",
                          "cap.cbz" };
  for (size_t i = 0; i < G_N_ELEMENTS (files); i++) {
    char *path = g_build_filename (fixture.dir, files[i], NULL);
    g_remove (path);
    g_free (path);
  }
  g_rmdir (fixture.dir);

  /* The isolated state root: state.json + the framework/ dir inside. */
  if (state_isolation_dir) {
    char *sj = g_build_filename (state_isolation_dir, "framework",
                                 "state.json", NULL);
    g_remove (sj);
    g_free (sj);
    char *sd = g_build_filename (state_isolation_dir, "framework", NULL);
    g_rmdir (sd);
    g_free (sd);
    g_rmdir (state_isolation_dir);
    g_clear_pointer (&state_isolation_dir, g_free);
  }
}

static void
test_comicinfo_wrap (void)      { test_comicinfo (fixture.dir); }
static void
test_cbr_metadata_wrap (void)   { test_cbr_metadata (fixture.dir); }
static void
test_cbr_cancel_wrap (void)     { test_cbr_cancel_not_sticky (fixture.dir); }
static void
test_search_wrap (void)         { test_search_indicator_clears (fixture.dir); }

static void
test_search_clear_wrap (void) { test_search_clear_during_scan (fixture.dir); }

static void
test_cbr_probe_wrap (void) { test_cbr_cancel_probe (fixture.dir); }

static void
test_cache_redraw_wrap (void) { test_cache_redraw_lifetime (fixture.dir); }

static void
test_cache_bytes_cap_wrap (void) { test_cache_bytes_cap_trims_prev_slots (fixture.dir); }

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);

  /* Isolate $XDG_DATA_HOME before anything resolves it. */
  state_isolation_dir = g_dir_make_tmp ("fw-regress-state-XXXXXX", NULL);
  g_assert_nonnull (state_isolation_dir);
  g_setenv ("XDG_DATA_HOME", state_isolation_dir, TRUE);

  have_display = gtk_init_check ();
  setup ();
  g_test_add_func ("/phase20/comicinfo", test_comicinfo_wrap);
  g_test_add_func ("/phase20/cbr-metadata", test_cbr_metadata_wrap);
  g_test_add_func ("/phase20/cbr-cancel-not-sticky", test_cbr_cancel_wrap);
  g_test_add_func ("/phase20/search-indicator", test_search_wrap);
  g_test_add_func ("/phase20/search-clear-during-scan", test_search_clear_wrap);
  g_test_add_func ("/phase20/cbr-cancel-probe", test_cbr_probe_wrap);
  g_test_add_func ("/phase20/cache-redraw-lifetime", test_cache_redraw_wrap);
  g_test_add_func ("/phase20/cache-bytes-cap-trims-prev-slots",
                   test_cache_bytes_cap_wrap);
  g_test_add_func ("/phase20/state-corrupt-entries",
                   test_state_corrupt_entries);
  g_test_add_func ("/phase20/state-cap-on-save", test_state_cap_on_save);
  g_test_add_func ("/phase20/state-legacy-view-mode-tolerated",
                   test_state_legacy_view_mode_tolerated);
  g_test_add_func ("/phase20/sidebar-models-released", test_sidebar_models_released);
  g_test_add_func ("/phase20/sidebar-filter-revealed", test_sidebar_filter_revealed);
  g_test_add_func ("/phase20/search-label-format", test_search_label_format);
  g_test_add_func ("/phase20/window-print-reload-seams",
                   test_window_print_reload_seams);
  int status = g_test_run ();
  teardown ();
  return status;
}
