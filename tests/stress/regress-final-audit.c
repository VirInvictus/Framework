/* regress-final-audit.c — Regression net for THE FINAL AUDIT (2026-09-13)
 *
 * Document-layer tests (no display); synthetic documents are built in a
 * temp dir, so no corpus is needed:
 *
 *   1. PDF metadata clamp (HIGH): fz_lookup_metadata returns the
 *      UNTRUNCATED size per the MuPDF header; metadata_lookup must
 *      clamp it before trimming or a crafted PDF with a Title/Author/
 *      Keywords longer than 1023 bytes walks past the 1024-byte stack
 *      buffer via Document Properties.
 *   2. DjVu lock discipline (HIGH): the toc/text/links/search queries
 *      run against the shared ddjvu context under render_lock, racing
 *      render workers on the corpus DjVu (skipped when the corpus file
 *      is absent).
 *   3. MOBI INDX zero-length varlen (HIGH, v1.0.1): the while-value_bytes
 *      loop breaks instead of spinning on a zero-length varlen.
 *   4. MOBI INDX fixed-count guard (issue #3, v1.0.3): the fixed-count
 *      value loop breaks on a zero-length varlen instead of appending
 *      value_count*num_values zeroes that poison the KF8 TOC builder.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#define _GNU_SOURCE
#include "fw-document.h"
#include "fw-document-pdf.h"
#include "fw-mobi-parser.h"
#include "fw-sandbox.h"
#include "corpus-root.h"
#include "minimal-pdf.h"

#include <gio/gio.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <cairo.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>

#if defined(__linux__) && __has_include(<linux/landlock.h>)
#include <linux/landlock.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

/* ── Fixture byte helpers ──────────────────────────────────────────── */

static void
s_be16 (GString *s, guint v)
{
  g_string_append_c (s, (v >> 8) & 0xFF);
  g_string_append_c (s, v & 0xFF);
}

static void
s_be32 (GString *s, guint32 v)
{
  g_string_append_c (s, (v >> 24) & 0xFF);
  g_string_append_c (s, (v >> 16) & 0xFF);
  g_string_append_c (s, (v >> 8) & 0xFF);
  g_string_append_c (s, v & 0xFF);
}

static void
s_pad (GString *s, gsize n)
{
  for (gsize i = 0; i < n; i++)
    g_string_append_c (s, 0);
}

/* ── 1. PDF metadata clamp ─────────────────────────────────────────── */

/* Minimal one-page PDF whose Info dictionary carries a Title of
 * `title_len` bytes and an Author of `author_len` bytes. Xref offsets
 * are tracked as the objects are appended. */
static char *
write_pdf_with_long_info (const char *dir, const char *filename,
                          gsize title_len, gsize author_len)
{
  GString *s = g_string_new (NULL);
  gsize off[5] = { 0, 0, 0, 0, 0 };

  g_string_append (s, "%PDF-1.4\n");

  off[1] = s->len;
  g_string_append (s, "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");

  off[2] = s->len;
  g_string_append (s,
    "2 0 obj\n<< /Type /Pages /Kids [3 0 R] /Count 1 >>\nendobj\n");

  off[3] = s->len;
  g_string_append (s,
    "3 0 obj\n<< /Type /Page /Parent 2 0 R "
    "/MediaBox [0 0 200 200] >>\nendobj\n");

  off[4] = s->len;
  g_string_append (s, "4 0 obj\n<< /Title (");
  for (gsize i = 0; i < title_len; i++)
    g_string_append_c (s, 'A' + (i % 26));
  g_string_append (s, ") /Author (");
  for (gsize i = 0; i < author_len; i++)
    g_string_append_c (s, 'a' + (i % 26));
  g_string_append (s, ") >>\nendobj\n");

  gsize xref_off = s->len;
  g_string_append (s, "xref\n0 5\n0000000000 65535 f \n");
  for (int i = 1; i <= 4; i++)
    g_string_append_printf (s, "%010zu 00000 n \n", off[i]);
  g_string_append_printf (s,
    "trailer\n<< /Size 5 /Root 1 0 R /Info 4 0 R >>\n"
    "startxref\n%zu\n%%%%EOF\n", xref_off);

  char *path = g_build_filename (dir, filename, NULL);
  GError *error = NULL;
  g_file_set_contents (path, s->str, s->len, &error);
  g_assert_no_error (error);
  g_string_free (s, TRUE);
  return path;
}

static FwDocument *
open_doc (const char *path)
{
  GError *error = NULL;
  FwDocument *doc = fw_document_new_for_path (path, &error);
  g_assert_no_error (error);
  g_assert_nonnull (doc);
  return doc;
}

/* The crafted case: Title/Author far past the 1024-byte lookup buffer.
 * The metadata arrives truncated to 1023 bytes and the trim loop stays
 * inside the buffer (ASan flags the overrun the moment it does not). */
static void
test_pdf_metadata_long_values (const char *dir)
{
  g_test_message ("pdf: metadata longer than the 1024-byte lookup buffer");

  char *path = write_pdf_with_long_info (dir, "longinfo.pdf", 2048, 1536);
  FwDocument *doc = open_doc (path);

  GHashTable *meta = fw_document_get_metadata (doc);
  g_assert_nonnull (meta);

  const char *title = g_hash_table_lookup (meta, "title");
  g_assert_nonnull (title);
  g_assert_cmpuint (strlen (title), ==, 1023);
  g_assert_cmpint (title[0], ==, 'A');

  const char *author = g_hash_table_lookup (meta, "author");
  g_assert_nonnull (author);
  g_assert_cmpuint (strlen (author), ==, 1023);

  g_hash_table_unref (meta);
  g_object_unref (doc);
  g_free (path);
}

/* The ordinary case: short values round-trip whole, so the clamp only
 * ever bites past the buffer size. */
static void
test_pdf_metadata_short_values (const char *dir)
{
  g_test_message ("pdf: short metadata still round-trips");

  char *path = write_pdf_with_long_info (dir, "shortinfo.pdf", 8, 11);
  FwDocument *doc = open_doc (path);

  GHashTable *meta = fw_document_get_metadata (doc);
  g_assert_nonnull (meta);

  const char *title = g_hash_table_lookup (meta, "title");
  g_assert_nonnull (title);
  g_assert_cmpstr (title, ==, "ABCDEFGH");

  const char *author = g_hash_table_lookup (meta, "author");
  g_assert_nonnull (author);
  g_assert_cmpstr (author, ==, "abcdefghijk");

  g_hash_table_unref (meta);
  g_object_unref (doc);
  g_free (path);
}

/* ── 2. DjVu queries under the render lock ─────────────────────────── */

typedef struct {
  FwDocument *doc;
  int pages_done;
} DjvuRenderSpy;

static void *
djvu_render_thread (gpointer data)
{
  DjvuRenderSpy *spy = data;
  for (int i = 0; i < 8; i++) {
    cairo_surface_t *s = fw_document_render_page (spy->doc, i % 3, 1.0, 0);
    if (s)
      cairo_surface_destroy (s);
    spy->pages_done++;
  }
  return NULL;
}

/* The old code called the outline/pagetext/pageanno/pageinfo queries
 * with no render_lock, racing the render workers on the shared (and
 * non-thread-safe) ddjvu context; the text queries also pump the
 * context message queue concurrently with renders. Drive every query
 * path while a render worker spins. */
static void
test_djvu_locked_queries (const char *path)
{
  g_test_message ("djvu: toc/text/links/search hold render_lock");

  FwDocument *doc = open_doc (path);
  g_assert_cmpint (fw_document_get_page_count (doc), >, 0);

  FwTocNode *toc = fw_document_get_toc (doc);
  fw_toc_node_free (toc);

  DjvuRenderSpy spy = { .doc = doc, .pages_done = 0 };
  GThread *worker = g_thread_new ("djvu-render", djvu_render_thread, &spy);
  for (int page = 0; page < 3; page++) {
    char *text = fw_document_get_text (doc, page, 0, 0, 0, 0);
    g_free (text);

    GArray *links = fw_document_get_links (doc, page);
    if (links)
      g_array_unref (links);

    GArray *hits = fw_document_search (doc, "e", page);
    if (hits)
      g_array_unref (hits);
  }
  g_thread_join (worker);
  g_assert_cmpint (spy.pages_done, ==, 8);

  g_object_unref (doc);
}

static void
test_djvu_wrap (void)
{
  g_autofree char *root = fw_test_corpus_root ();
  g_autofree char *path = g_build_filename (root, "on-growth-and-form.djvu",
                                            NULL);
  if (!g_file_test (path, G_FILE_TEST_EXISTS)) {
    g_test_skip ("corpus .testfiles/on-growth-and-form.djvu not populated");
    return;
  }
  test_djvu_locked_queries (path);
}

/* ── 3. MOBI INDX: zero-length varlen must not spin the value loop ─── */

/* A minimal pure-KF8 (AZW3) file whose SKEL and FRAG indexes both point
 * at one poisoned INDX pair: the TAGX entry uses a two-bit mask, so the
 * entry's tag reads a variable-length byte count (127) from the last
 * byte of the record. The second pass then tries to consume 127 varlen
 * bytes past the record end, where read_var_len returns length 0 —
 * which used to advance neither pos nor count: an infinite loop
 * appending zeroes. Records: 0 = header, 1 = text, 2 = primary INDX
 * (with TAGX), 3 = secondary INDX (with the poison entry). */
static char *
write_mobi_indx_zero_len (const char *dir, const char *filename)
{
  /* Record 0: PalmDocHeader + MOBI header, 256 bytes so the KF8
   * skel/frag fields at 252/248 are readable. */
  GString *r0 = g_string_new (NULL);
  s_be16 (r0, 1);            /* compression: none */
  s_be16 (r0, 0);            /* unused */
  s_be32 (r0, 9);            /* text length */
  s_be16 (r0, 1);            /* text record count */
  s_be16 (r0, 4096);         /* record size */
  s_be16 (r0, 0);            /* encryption: none */
  s_be16 (r0, 0);            /* unknown — PalmDocHeader ends at 16 */
  g_string_append_len (r0, "MOBI", 4);
  s_be32 (r0, 232);          /* MOBI header length */
  s_be32 (r0, 2);            /* type: book */
  s_be32 (r0, 65001);        /* encoding: UTF-8 */
  s_be32 (r0, 7);            /* unique-id */
  s_be32 (r0, 8);            /* file version ≥ 8 → KF8 */
  s_pad (r0, 68);            /* 40 → 108 */
  s_be32 (r0, 0xFFFFFFFF);   /* resource start: none */
  s_pad (r0, 80);            /* 112 → 192 */
  s_be32 (r0, 0xFFFFFFFF);   /* FDST index: none */
  s_pad (r0, 44);            /* 196 → 240 */
  s_be32 (r0, 0);            /* trailing flags */
  s_be32 (r0, 0xFFFFFFFF);   /* NCX index: none */
  s_be32 (r0, 2);            /* FRAG index → record 2 */
  s_be32 (r0, 2);            /* SKEL index → record 2 */
  g_assert_cmpuint (r0->len, ==, 256);

  GString *r1 = g_string_new ("<p>hi</p>");

  /* Record 2: the primary INDX + TAGX. Header is 28 bytes so the
   * numRecords field at 24 stays intact, TAGX follows, and the record
   * is padded to the 60-byte minimum parse_indx enforces. */
  GString *r2 = g_string_new (NULL);
  g_string_append_len (r2, "INDX", 4);
  s_be32 (r2, 28);           /* header length */
  s_be32 (r2, 2);            /* index type */
  s_be32 (r2, 0);            /* idxt (unused in the primary) */
  s_be32 (r2, 0);            /* 16..20 */
  s_be32 (r2, 0);            /* 20..24 */
  s_be32 (r2, 1);            /* numRecords: one secondary INDX */
  g_string_append_len (r2, "TAGX", 4);
  s_be32 (r2, 20);           /* TAGX block length */
  s_be32 (r2, 1);            /* one control byte per entry */
  const guint8 tagx_a[4] = { 0x01, 0x01, 0x06, 0x00 };
  const guint8 tagx_b[4] = { 0x00, 0x00, 0x00, 0x01 };
  g_string_append_len (r2, (const gchar *) tagx_a, 4);
  g_string_append_len (r2, (const gchar *) tagx_b, 4);
  s_pad (r2, 12);            /* → 60 (parse_indx's minimum) */
  g_assert_cmpuint (r2->len, ==, 60);

  /* Record 3: the secondary INDX. One IDXT entry pointing at the
   * poison record tail: name "A", control byte 0x06 (matches the
   * two-bit mask), varlen 0xFF (= 127), then the record ends. */
  GString *r3 = g_string_new (NULL);
  g_string_append_len (r3, "INDX", 4);
  s_be32 (r3, 28);           /* header length */
  s_be32 (r3, 2);            /* index type */
  s_pad (r3, 4);             /* 12 → 16 */
  s_be32 (r3, 0);            /* 16..20 */
  s_be32 (r3, 28);           /* idxt offset */
  s_be32 (r3, 1);            /* numRecords: one entry */
  g_string_append_len (r3, "IDXT", 4);
  s_be16 (r3, 34);           /* entry offset */
  g_string_append_c (r3, 1); /* name length */
  g_string_append_c (r3, 'A');
  g_string_append_c (r3, 0x06);  /* control byte: tag 1 present via varlen */
  g_string_append_c (r3, (char) 0xFF);  /* varlen: value 127, record ends here */
  g_assert_cmpuint (r3->len, ==, 38);

  /* Assemble: PDB header, record table, then the records in order. */
  gsize rec0_off = 78 + 4 * 8;
  gsize rec1_off = rec0_off + r0->len;
  gsize rec2_off = rec1_off + r1->len;
  gsize rec3_off = rec2_off + r2->len;

  GString *s = g_string_new (NULL);
  s_pad (s, 60);                       /* name + metadata */
  g_string_append_len (s, "BOOK", 4);  /* type at 60 */
  g_string_append_len (s, "MOBI", 4);  /* creator at 64 */
  s_pad (s, 8);                        /* 68 → 76 (seed + next-list) */
  s_be16 (s, 4);                       /* record count */
  struct { gsize off; } recs[4] = {
    { rec0_off }, { rec1_off }, { rec2_off }, { rec3_off }
  };
  for (int i = 0; i < 4; i++) {
    s_be32 (s, (guint32) recs[i].off);
    g_string_append_c (s, 0);          /* attributes */
    g_string_append_c (s, 0);          /* unique id */
    g_string_append_c (s, 0);
    g_string_append_c (s, (gchar) i);
  }
  g_string_append_len (s, r0->str, r0->len);
  g_string_append_len (s, r1->str, r1->len);
  g_string_append_len (s, r2->str, r2->len);
  g_string_append_len (s, r3->str, r3->len);
  g_string_free (r0, TRUE);
  g_string_free (r1, TRUE);
  g_string_free (r2, TRUE);
  g_string_free (r3, TRUE);

  char *path = g_build_filename (dir, filename, NULL);
  GError *error = NULL;
  g_file_set_contents (path, s->str, s->len, &error);
  g_assert_no_error (error);
  g_string_free (s, TRUE);
  return path;
}

static void
test_mobi_indx_zero_len (const char *dir)
{
  g_test_message ("mobi: INDX value loop breaks on a zero-length varlen");

  char *path = write_mobi_indx_zero_len (dir, "indx-loop.azw3");
  GError *error = NULL;
  FwMobiParsed *parsed = fw_mobi_parse (path, &error);
  g_assert_no_error (error);
  g_assert_nonnull (parsed);
  g_assert_true (parsed->is_kf8);
  fw_mobi_parsed_free (parsed);
  g_free (path);
}

/* ── 4. MOBI INDX: the fixed-count loop must break on exhaustion ───── */

/* An AZW3 whose NCX index carries two entries: one valid (tag 6 = the
 * [fid, off] KF8 position [0, 0], tag 3 = the CNCX label offset 0) and
 * one poisoned, declaring the same fixed-count tag 6 from a record
 * exhausted at its control byte. read_var_len past the record end
 * returns length 0, so the unfixed loop never advances pos: it appends
 * value_count*num_values zeroes, and the zero-filled array passes the
 * TOC builder's pos->len >= 2 gate with fid=0/off=0. The CNCX table's
 * offset-0 label then turns the poisoned entry into a bogus second TOC
 * entry. With the guard the poisoned entry carries no positions and is
 * dropped, so exactly one TOC entry (the valid one) survives.
 *
 * Records: 0 = header, 1 = text, 2/3 = FRAG index (one valid fragment
 * so frag_offsets[0] exists), 4/5 = SKEL index (one section covering
 * the body), 6/7 = NCX index (valid entry + poison entry), 8 = CNCX
 * string table ("A" at offset 0). */
static char *
write_mobi_indx_fixed_count (const char *dir, const char *filename)
{
  /* Record 0: PalmDocHeader + MOBI header, 256 bytes (KF8 skel/frag
   * fields at 252/248, NCX at 244). SKEL/FRAG/NCX point at records
   * 4/2/6 (KF8-relative; kf8_start is 0 for a standalone AZW3). */
  GString *r0 = g_string_new (NULL);
  s_be16 (r0, 1);            /* compression: none */
  s_be16 (r0, 0);            /* unused */
  s_be32 (r0, 9);            /* text length */
  s_be16 (r0, 1);            /* text record count */
  s_be16 (r0, 4096);         /* record size */
  s_be16 (r0, 0);            /* encryption: none */
  s_be16 (r0, 0);            /* unknown — PalmDocHeader ends at 16 */
  g_string_append_len (r0, "MOBI", 4);
  s_be32 (r0, 232);          /* MOBI header length */
  s_be32 (r0, 2);            /* type: book */
  s_be32 (r0, 65001);        /* encoding: UTF-8 */
  s_be32 (r0, 7);            /* unique-id */
  s_be32 (r0, 8);            /* file version ≥ 8 → KF8 */
  s_pad (r0, 68);            /* 40 → 108 */
  s_be32 (r0, 0xFFFFFFFF);   /* resource start: none */
  s_pad (r0, 80);            /* 112 → 192 */
  s_be32 (r0, 0xFFFFFFFF);   /* FDST index: none */
  s_pad (r0, 44);            /* 196 → 240 */
  s_be32 (r0, 0);            /* trailing flags */
  s_be32 (r0, 6);            /* NCX index → record 6 */
  s_be32 (r0, 2);            /* FRAG index → record 2 */
  s_be32 (r0, 4);            /* SKEL index → record 4 */
  g_assert_cmpuint (r0->len, ==, 256);

  GString *r1 = g_string_new ("<p>hi</p>");

  /* Records 2/3: the FRAG index. Tag 6 carries the two-value [offset,
   * length]; one control byte, one entry whose fragment covers the
   * whole 9-byte body at insert offset 0. Varlen values need the MSB
   * set to terminate: 0x80 = 0, 0x89 = 9. */
  GString *r2 = g_string_new (NULL);
  g_string_append_len (r2, "INDX", 4);
  s_be32 (r2, 28);           /* header length */
  s_be32 (r2, 2);            /* index type */
  s_be32 (r2, 0);            /* idxt (unused in the primary) */
  s_be32 (r2, 0);            /* 16..20 */
  s_be32 (r2, 0);            /* 20..24 */
  s_be32 (r2, 1);            /* numRecords: one secondary INDX */
  g_string_append_len (r2, "TAGX", 4);
  s_be32 (r2, 20);           /* TAGX block length */
  s_be32 (r2, 1);            /* one control byte per entry */
  const guint8 frag_tagx[2][4] = {
    { 0x06, 0x02, 0x01, 0x00 },   /* tag 6: 2 values, single-bit mask */
    { 0x00, 0x00, 0x00, 0x01 },   /* end marker */
  };
  g_string_append_len (r2, (const gchar *) frag_tagx, 8);
  s_pad (r2, 12);            /* → 60 (parse_indx's minimum) */
  g_assert_cmpuint (r2->len, ==, 60);

  GString *r3 = g_string_new (NULL);
  g_string_append_len (r3, "INDX", 4);
  s_be32 (r3, 28);           /* header length */
  s_be32 (r3, 2);            /* index type */
  s_pad (r3, 4);             /* 12 → 16 */
  s_be32 (r3, 0);            /* 16..20 */
  s_be32 (r3, 28);           /* idxt offset */
  s_be32 (r3, 1);            /* numRecords: one entry */
  g_string_append_len (r3, "IDXT", 4);
  s_be16 (r3, 34);           /* entry offset */
  g_string_append_c (r3, 1); /* name length */
  g_string_append_c (r3, '0');
  g_string_append_c (r3, 0x01);  /* control byte: tag 6, fixed count */
  g_string_append_c (r3, (char) 0x80);  /* frag offset 0 */
  g_string_append_c (r3, (char) 0x89);  /* frag length 9 */
  g_assert_cmpuint (r3->len, ==, 39);

  /* Records 4/5: the SKEL index. Tag 1 (numFrag) and tag 6
   * [offset, length] each get their own control byte via end markers;
   * the section covers the whole body so the splice runs. */
  GString *r4 = g_string_new (NULL);
  g_string_append_len (r4, "INDX", 4);
  s_be32 (r4, 28);           /* header length */
  s_be32 (r4, 2);            /* index type */
  s_be32 (r4, 0);            /* idxt (unused in the primary) */
  s_be32 (r4, 0);            /* 16..20 */
  s_be32 (r4, 0);            /* 20..24 */
  s_be32 (r4, 1);            /* numRecords: one secondary INDX */
  g_string_append_len (r4, "TAGX", 4);
  s_be32 (r4, 28);           /* TAGX block length */
  s_be32 (r4, 2);            /* two control bytes per entry */
  const guint8 skel_tagx[4][4] = {
    { 0x01, 0x01, 0x01, 0x00 },   /* tag 1: 1 value, single-bit mask */
    { 0x00, 0x00, 0x00, 0x01 },   /* end marker */
    { 0x06, 0x02, 0x02, 0x00 },   /* tag 6: 2 values, single-bit mask */
    { 0x00, 0x00, 0x00, 0x01 },   /* end marker */
  };
  g_string_append_len (r4, (const gchar *) skel_tagx, 16);
  s_pad (r4, 4);             /* → 60 */
  g_assert_cmpuint (r4->len, ==, 60);

  GString *r5 = g_string_new (NULL);
  g_string_append_len (r5, "INDX", 4);
  s_be32 (r5, 28);           /* header length */
  s_be32 (r5, 2);            /* index type */
  s_pad (r5, 4);             /* 12 → 16 */
  s_be32 (r5, 0);            /* 16..20 */
  s_be32 (r5, 28);           /* idxt offset */
  s_be32 (r5, 1);            /* numRecords: one entry */
  g_string_append_len (r5, "IDXT", 4);
  s_be16 (r5, 34);           /* entry offset */
  g_string_append_c (r5, 3); /* name length */
  g_string_append_len (r5, "sec", 3);
  g_string_append_c (r5, 0x01);  /* control byte 1: tag 1, fixed count */
  g_string_append_c (r5, 0x02);  /* control byte 2: tag 6, fixed count */
  g_string_append_c (r5, (char) 0x81);  /* numFrag = 1 */
  g_string_append_c (r5, (char) 0x80);  /* skel offset 0 */
  g_string_append_c (r5, (char) 0x89);  /* skel length 9 */
  g_assert_cmpuint (r5->len, ==, 43);

  /* Records 6/7: the NCX index. The primary declares tag 6 (fixed 2
   * values) and tag 3 (fixed 1 value, the CNCX offset) with one
   * control byte each; its TAGX ends at 56, so the last end-marker
   * entry's bytes (00 00 00 01) double as num_cncx = 1 at 0x34. The
   * secondary carries the valid entry first, then the poison. */
  GString *r6 = g_string_new (NULL);
  g_string_append_len (r6, "INDX", 4);
  s_be32 (r6, 28);           /* header length */
  s_be32 (r6, 2);            /* index type */
  s_be32 (r6, 0);            /* idxt (unused in the primary) */
  s_be32 (r6, 0);            /* 16..20 */
  s_be32 (r6, 0);            /* 20..24 */
  s_be32 (r6, 1);            /* numRecords: one secondary INDX */
  g_string_append_len (r6, "TAGX", 4);
  s_be32 (r6, 28);           /* TAGX block length */
  s_be32 (r6, 2);            /* two control bytes per entry */
  const guint8 ncx_tagx[4][4] = {
    { 0x06, 0x02, 0x01, 0x00 },   /* tag 6: 2 values, single-bit mask */
    { 0x00, 0x00, 0x00, 0x01 },   /* end marker */
    { 0x03, 0x01, 0x02, 0x00 },   /* tag 3: 1 value, single-bit mask */
    { 0x00, 0x00, 0x00, 0x01 },   /* end marker (bytes at 0x34 double
                                   * as num_cncx = 1) */
  };
  g_string_append_len (r6, (const gchar *) ncx_tagx, 16);
  s_pad (r6, 4);             /* 56 → 60 */
  g_assert_cmpuint (r6->len, ==, 60);

  GString *r7 = g_string_new (NULL);
  g_string_append_len (r7, "INDX", 4);
  s_be32 (r7, 28);           /* header length */
  s_be32 (r7, 2);            /* index type */
  s_pad (r7, 4);             /* 12 → 16 */
  s_be32 (r7, 0);            /* 16..20 */
  s_be32 (r7, 28);           /* idxt offset */
  s_be32 (r7, 2);            /* numRecords: two entries */
  g_string_append_len (r7, "IDXT", 4);
  s_be16 (r7, 36);           /* entry 0 offset (the valid one) */
  s_be16 (r7, 43);           /* entry 1 offset (the poison; entry 0
                              * ends at 43) */
  g_string_append_c (r7, 1); /* name length */
  g_string_append_c (r7, 'y');
  g_string_append_c (r7, 0x01);  /* control byte 1: tag 6, fixed count */
  g_string_append_c (r7, 0x02);  /* control byte 2: tag 3, fixed count */
  g_string_append_c (r7, (char) 0x80);  /* fid 0 */
  g_string_append_c (r7, (char) 0x80);  /* off 0 */
  g_string_append_c (r7, (char) 0x80);  /* CNCX label offset 0 */
  g_string_append_c (r7, 1); /* name length */
  g_string_append_c (r7, 'x');
  g_string_append_c (r7, 0x01);  /* control byte 1: tag 6, fixed count */
  g_string_append_c (r7, 0x02);  /* control byte 2: tag 3 (unreachable:
                                  * the record ends here, so the value
                                  * reads start at rec_len) */
  g_assert_cmpuint (r7->len, ==, 47);

  /* Record 8: the CNCX string table. One label "A" whose table offset
   * is 0 (the key the poisoned entry's absent tag 3 resolves to). */
  GString *r8 = g_string_new (NULL);
  g_string_append_c (r8, (char) 0x81);  /* varlen: label length 1 */
  g_string_append_c (r8, 'A');

  /* Assemble: PDB header, record table, then the records in order. */
  enum { N_RECS = 9 };
  gsize offs[N_RECS];
  offs[0] = 78 + N_RECS * 8;   /* PDB header + one 8-byte entry per record */
  GString *recs[N_RECS] = { r0, r1, r2, r3, r4, r5, r6, r7, r8 };
  for (int i = 1; i < N_RECS; i++)
    offs[i] = offs[i - 1] + recs[i - 1]->len;

  GString *s = g_string_new (NULL);
  s_pad (s, 60);                       /* name + metadata */
  g_string_append_len (s, "BOOK", 4);  /* type at 60 */
  g_string_append_len (s, "MOBI", 4);  /* creator at 64 */
  s_pad (s, 8);                        /* 68 → 76 (seed + next-list) */
  s_be16 (s, N_RECS);                  /* record count */
  for (int i = 0; i < N_RECS; i++) {
    s_be32 (s, (guint32) offs[i]);
    g_string_append_c (s, 0);          /* attributes */
    g_string_append_c (s, 0);          /* unique id */
    g_string_append_c (s, 0);
    g_string_append_c (s, (gchar) i);
  }
  for (int i = 0; i < N_RECS; i++) {
    g_string_append_len (s, recs[i]->str, recs[i]->len);
    g_string_free (recs[i], TRUE);
  }

  char *path = g_build_filename (dir, filename, NULL);
  GError *error = NULL;
  g_file_set_contents (path, s->str, s->len, &error);
  g_assert_no_error (error);
  g_string_free (s, TRUE);
  return path;
}

static void
test_mobi_indx_fixed_count (const char *dir)
{
  g_test_message ("mobi: INDX fixed-count loop breaks on a zero-length varlen");

  char *path = write_mobi_indx_fixed_count (dir, "indx-count.azw3");
  GError *error = NULL;
  FwMobiParsed *parsed = fw_mobi_parse (path, &error);
  g_assert_no_error (error);
  g_assert_nonnull (parsed);
  g_assert_true (parsed->is_kf8);
  /* The splice ran (SKEL+FRAG parsed): skeleton 9 bytes + fragment 9
   * bytes inserted at 0. If this fails the fixture, not the guard, is
   * wrong. */
  g_assert_cmpuint (parsed->body_len, ==, 18);
  /* The poison: the second NCX entry's fixed-count tag 6 reads two
   * values from a record exhausted at its control byte. With the
   * guard the entry carries no positions and is dropped, so exactly
   * the valid entry survives. Without it the loop appended two
   * zeroes, passed the len >= 2 gate with fid=0/off=0, and emitted a
   * bogus second TOC entry via the offset-0 CNCX label. The
   * non-NULL, length-1 assertion also pins the NCX chain itself: a
   * parser regression that bailed out of build_kf8_toc entirely would
   * fail here instead of silently passing. */
  g_assert_nonnull (parsed->toc);
  g_assert_cmpuint (parsed->toc->len, ==, 1);
  const FwMobiTocEntry *te = &g_array_index (parsed->toc, FwMobiTocEntry, 0);
  g_assert_cmpstr (te->label, ==, "A");
  g_assert_cmpuint (te->body_offset, ==, 0);
  fw_mobi_parsed_free (parsed);
  g_free (path);
}

static void
test_mobi_header_stays_in_record (const char *dir)
{
  g_autoptr (GString) header = g_string_new (NULL);
  s_be16 (header, 1);         /* uncompressed */
  s_pad (header, 6);
  s_be16 (header, 1);         /* one text record */
  s_pad (header, 6);
  g_string_append (header, "MOBI");
  s_be32 (header, 24);
  s_be32 (header, 2);         /* book */
  s_be32 (header, 65001);     /* UTF-8 */
  s_be32 (header, 1);
  s_be32 (header, 6);         /* KF7 */
  g_assert_cmpuint (header->len, ==, 40);

  g_autofree char *path = g_build_filename (dir, "header.mobi", NULL);
  const gsize lengths[] = { header->len, 20, 39 };
  for (guint i = 0; i < G_N_ELEMENTS (lengths); i++) {
    gsize length = lengths[i];
    g_autoptr (GString) file = g_string_new (NULL);
    s_pad (file, 60);
    g_string_append (file, "BOOKMOBI");
    s_pad (file, 8);
    s_be16 (file, 2);
    s_be32 (file, 94);
    s_be32 (file, 1);
    s_be32 (file, 94 + length);
    s_be32 (file, 2);
    g_string_append_len (file, header->str, length);
    g_string_append (file, "<p>Regular text in the next record.</p>");

    g_autoptr (GError) error = NULL;
    g_assert_true (g_file_set_contents (path, file->str, file->len, &error));
    g_assert_no_error (error);
    FwMobiParsed *parsed = fw_mobi_parse (path, &error);
    if (length == header->len) {
      g_assert_no_error (error);
      g_assert_nonnull (parsed);
      fw_mobi_parsed_free (parsed);
    } else {
      /* The file has more bytes, but the parser must honor the
       * logical boundary before reading any fixed header fields. */
      g_assert_null (parsed);
      g_assert_error (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    }
  }
}

static void
test_pdf_unopened_render (void)
{
  g_autoptr (FwDocumentPdf) doc = fw_document_pdf_new ();
  g_assert_null (fw_document_render_page (FW_DOCUMENT (doc), 0, 1.0, 0));
}

static void
test_wide_toc_cleanup (void)
{
  FwTocNode *head = NULL;
  FwTocNode **next = &head;
  for (int i = 0; i < 100000; i++) {
    *next = fw_toc_node_new ("Section", i);
    next = &(*next)->next;
  }
  fw_toc_node_free (head);
}

static void
test_pdf_attachments (void)
{
  const char *objects[] = {
    "<< /Type /Catalog /Pages 2 0 R "
    "/Names << /EmbeddedFiles << /Names [(file.txt) 4 0 R] >> >> >>",
    "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
    "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] >>",
    "<< /Type /Filespec /F (file.txt) /EF << /F 5 0 R >> >>",
    "<< /Type /EmbeddedFile /Subtype /text#2Fplain /Length 11 >>\n"
    "stream\nhello world\nendstream",
  };
  g_autoptr (GString) pdf = g_string_new ("%PDF-1.4\n");
  gsize offsets[G_N_ELEMENTS (objects)];
  for (guint i = 0; i < G_N_ELEMENTS (objects); i++) {
    offsets[i] = pdf->len;
    g_string_append_printf (pdf, "%u 0 obj\n%s\nendobj\n", i + 1, objects[i]);
  }
  gsize xref = pdf->len;
  g_string_append (pdf, "xref\n0 6\n0000000000 65535 f \n");
  for (guint i = 0; i < G_N_ELEMENTS (objects); i++)
    g_string_append_printf (pdf, "%010zu 00000 n \n", offsets[i]);
  g_string_append_printf (pdf,
    "trailer\n<< /Size 6 /Root 1 0 R >>\nstartxref\n%zu\n%%%%EOF\n", xref);

  g_autoptr (GError) error = NULL;
  g_autofree char *dir = g_dir_make_tmp ("fw-attachments-XXXXXX", &error);
  g_assert_no_error (error);
  g_assert_nonnull (dir);
  g_autofree char *path = g_build_filename (dir, "sample.pdf", NULL);
  g_assert_true (g_file_set_contents (path, pdf->str, pdf->len, &error));
  g_assert_no_error (error);

  g_autoptr (FwDocument) doc = open_doc (path);
  g_autoptr (GArray) attachments = fw_document_get_attachments (doc);
  g_assert_nonnull (attachments);
  g_assert_cmpuint (attachments->len, ==, 1);
  FwAttachment *attachment = g_array_index (attachments, FwAttachment *, 0);
  g_assert_cmpstr (attachment->name, ==, "file.txt");
  g_autofree char *destination = g_build_filename (dir, attachment->name, NULL);
  const char *names[] = { "file.txt", "file (2).txt", "file (3).txt" };
  for (guint i = 0; i < G_N_ELEMENTS (names); i++) {
    g_assert_true (fw_document_save_attachment (doc, attachment, destination,
                                                &error));
    g_assert_no_error (error);
  }
  for (guint i = 0; i < G_N_ELEMENTS (names); i++) {
    g_autofree char *saved = g_build_filename (dir, names[i], NULL);
    g_autofree char *bytes = NULL;
    gsize length = 0;
    g_assert_true (g_file_get_contents (saved, &bytes, &length, &error));
    g_assert_no_error (error);
    g_assert_cmpmem (bytes, length, "hello world", 11);
    g_assert_cmpint (g_unlink (saved), ==, 0);
  }
  g_assert_cmpint (g_unlink (path), ==, 0);
  g_assert_cmpint (g_rmdir (dir), ==, 0);
}

static void
test_sandbox_child (gconstpointer disabled_data)
{
#ifdef SYS_landlock_create_ruleset
  if (syscall (SYS_landlock_create_ruleset, NULL, (size_t) 0,
               LANDLOCK_CREATE_RULESET_VERSION) < 1) {
    g_test_skip ("Landlock is unavailable on this kernel");
    return;
  }

  if (!g_test_subprocess ()) {
    g_test_trap_subprocess (NULL, 5 * G_USEC_PER_SEC, 0);
    g_test_trap_assert_passed ();
    return;
  }

  gboolean disabled = GPOINTER_TO_INT (disabled_data);
  if (disabled)
    g_setenv ("FW_NO_LANDLOCK", "1", TRUE);
  else
    g_unsetenv ("FW_NO_LANDLOCK");

  g_autofree char *dir = g_dir_make_tmp ("fw-landlock-XXXXXX", NULL);
  g_assert_nonnull (dir);
  g_autofree char *fifo_path = g_build_filename (dir, "fifo", NULL);
  g_assert_cmpint (mkfifo (fifo_path, 0600), ==, 0);
  g_assert_cmpint (g_unlink (fifo_path), ==, 0);
  fw_sandbox_drop_execute ();
  if (disabled) {
    g_assert_cmpint (mkfifo (fifo_path, 0600), ==, 0);
    g_assert_cmpint (g_unlink (fifo_path), ==, 0);
  } else {
    g_assert_cmpint (mkfifo (fifo_path, 0600), ==, -1);
    g_assert_cmpint (errno, ==, EACCES);
  }
  g_assert_cmpint (g_rmdir (dir), ==, 0);
#else
  (void) disabled_data;
  g_test_skip ("Built without Landlock support");
#endif
}

static void
test_djvu_search_case_mapping (void)
{
  g_autofree char *root = fw_test_corpus_root ();
  g_autofree char *path = g_build_filename (root, "on-growth-and-form.djvu", NULL);
  if (!g_file_test (path, G_FILE_TEST_EXISTS)) {
    g_test_skip ("corpus .testfiles/on-growth-and-form.djvu not populated");
    return;
  }

  g_autoptr (FwDocument) doc = open_doc (path);
  g_autoptr (GArray) empty = fw_document_search (doc, "", 0);
  g_assert_cmpuint (empty->len, ==, 0);

  guint found = 0;
  for (int page = 0; page < MIN (fw_document_get_page_count (doc), 20); page++) {
    g_autoptr (GArray) ascii = fw_document_search (doc, "k", page);
    g_autoptr (GArray) kelvin = fw_document_search (doc, "\u212a", page);
    g_assert_cmpuint (kelvin->len, ==, ascii->len);
    found += ascii->len;
  }
  g_assert_cmpuint (found, >, 0);
}

/* Multi-word DjVu search (#70): the hidden-text collector must emit
 * words space-separated, so a phrase spanning two words matches and
 * the unspaced concatenation does not produce false hits. */
static void
test_djvu_search_multiword (void)
{
  g_autofree char *root = fw_test_corpus_root ();
  g_autofree char *path = g_build_filename (root, "on-growth-and-form.djvu", NULL);
  if (!g_file_test (path, G_FILE_TEST_EXISTS)) {
    g_test_skip ("corpus .testfiles/on-growth-and-form.djvu not populated");
    return;
  }

  g_autoptr (FwDocument) doc = open_doc (path);
  int pages = MIN (fw_document_get_page_count (doc), 120);

  guint phrase_hits = 0;
  double max_box_w = 0, page_w_max = 0;
  for (int page = 0; page < pages; page++) {
    g_autoptr (GArray) hits = fw_document_search (doc, "surface tension", page);
    phrase_hits += hits->len;
    double pw, ph;
    fw_document_get_page_size (doc, page, &pw, &ph);
    if (pw > page_w_max) page_w_max = pw;
    for (guint h = 0; h < hits->len; h++) {
      FwSearchHit *hit = &g_array_index (hits, FwSearchHit, h);
      double w = hit->x1 - hit->x0;
      if (w > max_box_w) max_box_w = w;
    }
  }
  g_assert_cmpuint (phrase_hits, >, 0);

  /* Word-level boxes (#78): a two-word hit spans two adjacent words,
   * nowhere near the old whole-page rectangle (full page width). */
  g_assert_cmpfloat (max_box_w, <, page_w_max * 0.5);

  guint glued_hits = 0;
  for (int page = 0; page < pages; page++) {
    g_autoptr (GArray) hits = fw_document_search (doc, "surfacetension", page);
    glued_hits += hits->len;
  }
  g_assert_cmpuint (glued_hits, ==, 0);
}


/* ── Synthetic encrypted PDF (#83; headless) ──────────────────────── *
 *
 * write_minimal_pdf + qpdf --encrypt builds a user-password-encrypted
 * document; the factory must report the typed PASSWORD_REQUIRED error
 * on missing/wrong passwords and open cleanly with the right one. */

static void test_encrypted_pdf_factory (const char *dir);

static void
test_encrypted_pdf_wrap (gconstpointer data)
{
  /* qpdf is a test-only tool (builds the encrypted fixture); skip
   * cleanly where it is not installed. */
  gchar *path = g_find_program_in_path ("qpdf");
  if (!path) {
    g_test_skip ("qpdf not installed: cannot build the encrypted fixture");
    return;
  }
  g_free (path);
  test_encrypted_pdf_factory ((const char *) data);
}

static void
test_encrypted_pdf_factory (const char *dir)
{
  g_test_message ("pdf: encrypted factory contract (missing/wrong/right)");

  g_autofree char *plain = g_build_filename (dir, "enc-plain.pdf", NULL);
  write_minimal_pdf (plain, 1);
  g_autofree char *enc = g_build_filename (dir, "enc.pdf", NULL);
  /* qpdf encryption options must be terminated with "--" before the
   * positional files. */
  char *argv[] = { "qpdf", "--encrypt", "--user-password=secretpw",
                   "--owner-password=secretpw", "--bits=256", "--",
                   plain, enc, NULL };
  GSubprocessLauncher *launch = g_subprocess_launcher_new (0);
  g_subprocess_launcher_setenv (launch, "G_TEST_SRCDIR", "", TRUE);
  g_subprocess_launcher_setenv (launch, "G_TEST_BUILDDIR", "", TRUE);
  GError *error = NULL;
  g_autoptr (GSubprocess) sub = g_subprocess_launcher_spawnv (
    launch, (const gchar * const *) argv, &error);

  g_assert_no_error (error);
  g_assert_nonnull (sub);
  g_subprocess_wait (sub, NULL, &error);
  g_assert_no_error (error);
  /* Exit 3 = "succeeded with warnings": qpdf recovers the slightly-off
   * xref the minimal fixture carries (MuPDF tolerates the same). */
  int qexit = g_subprocess_get_exit_status (sub);
  g_assert_true (qexit == 0 || qexit == 3);
  g_clear_object (&launch);
  g_assert_true (g_file_test (enc, G_FILE_TEST_EXISTS));

  /* No password: typed PASSWORD_REQUIRED, not a generic failure. */
  error = NULL;
  FwDocument *doc = fw_document_new_for_path (enc, &error);
  g_assert_null (doc);
  g_assert_error (error, FW_DOCUMENT_ERROR,
                  FW_DOCUMENT_ERROR_PASSWORD_REQUIRED);
  g_clear_error (&error);

  /* Wrong password: same typed error (retryable prompt). */
  doc = fw_document_new_for_path_with_password (enc, "wrongpw", &error);
  g_assert_null (doc);
  g_assert_error (error, FW_DOCUMENT_ERROR,
                  FW_DOCUMENT_ERROR_PASSWORD_REQUIRED);
  g_clear_error (&error);

  /* Right password: opens, renders page 0. */
  doc = fw_document_new_for_path_with_password (enc, "secretpw", &error);
  g_assert_no_error (error);
  g_assert_nonnull (doc);
  g_assert_cmpint (fw_document_get_page_count (doc), ==, 1);
  cairo_surface_t *surf = fw_document_render_page (doc, 0, 1.0, 0);
  g_assert_nonnull (surf);
  cairo_surface_destroy (surf);
  g_object_unref (doc);

  /* A working password must authenticate every render instance: the
   * store-size probe runs all 8 instances at open, so reaching this
   * point already proves it. */

  (void) g_remove (plain);
  (void) g_remove (enc);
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
  fixture.dir = g_dir_make_tmp ("fw-finalaudit-XXXXXX", &error);
  g_assert_no_error (error);
}

static void
teardown (void)
{
  const char *files[] = { "longinfo.pdf", "shortinfo.pdf", "indx-loop.azw3",
                          "indx-count.azw3", "header.mobi" };
  for (size_t i = 0; i < G_N_ELEMENTS (files); i++) {
    char *path = g_build_filename (fixture.dir, files[i], NULL);
    g_remove (path);
    g_free (path);
  }
  g_rmdir (fixture.dir);
}

static void
test_pdf_long_wrap (void)   { test_pdf_metadata_long_values (fixture.dir); }
static void
test_pdf_short_wrap (void)  { test_pdf_metadata_short_values (fixture.dir); }
static void
test_mobi_wrap (void)       { test_mobi_indx_zero_len (fixture.dir); }
static void
test_mobi_count_wrap (void) { test_mobi_indx_fixed_count (fixture.dir); }

static void
test_mobi_header_wrap (void) { test_mobi_header_stays_in_record (fixture.dir); }

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);
  setup ();
  g_test_add_func ("/final-audit/pdf-metadata-clamp", test_pdf_long_wrap);
  g_test_add_func ("/final-audit/pdf-metadata-roundtrip", test_pdf_short_wrap);
  g_test_add_func ("/final-audit/djvu-locked-queries", test_djvu_wrap);
  g_test_add_func ("/final-audit/mobi-indx-zero-len", test_mobi_wrap);
  g_test_add_func ("/final-audit/mobi-indx-fixed-count", test_mobi_count_wrap);
  g_test_add_func ("/final-audit/mobi-header-record-boundary", test_mobi_header_wrap);
  g_test_add_func ("/final-audit/pdf-unopened-render", test_pdf_unopened_render);
  g_test_add_func ("/final-audit/pdf-attachment-save", test_pdf_attachments);
  g_test_add_data_func ("/final-audit/sandbox-enabled", GINT_TO_POINTER (FALSE),
                        test_sandbox_child);
  g_test_add_data_func ("/final-audit/sandbox-disabled", GINT_TO_POINTER (TRUE),
                        test_sandbox_child);
  g_test_add_func ("/final-audit/wide-toc-cleanup", test_wide_toc_cleanup);
  g_test_add_func ("/final-audit/djvu-search-case-mapping", test_djvu_search_case_mapping);
  g_test_add_func ("/final-audit/djvu-search-multiword", test_djvu_search_multiword);
  g_test_add_data_func ("/final-audit/encrypted-pdf-factory", fixture.dir, test_encrypted_pdf_wrap);
  int status = g_test_run ();
  teardown ();
  return status;
}
