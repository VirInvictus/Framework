/* tests/stress/stress-reflow.c — reflow pipeline regression test
 *
 * Every other stress test drives FwDocument + FwCache, i.e. the
 * fixed-layout (MuPDF / DjVu / libarchive) pipeline. None of them touch
 * the reflow pipeline: the EPUB / MOBI / AZW3 parsers behind
 * FwReflowDocument. This test does.
 *
 * Scope is the document layer only. Reflow formats render in a
 * WebKitWebView (FwWebView), which needs a display, so the rendered
 * output is verified by running the app rather than here. What this
 * catches: parser regressions in produce_html (empty / structurally
 * broken HTML), ownership bugs in the image table (the per-load
 * GHashTable<gchar*, GBytes*> handed to the WebView), and ownership bugs
 * in the get_toc / get_metadata accessors. ASan reports leaks; the
 * harness reports crashes.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "fw-reflow-document.h"
#include "fw-reflow-html.h"
#include "fw-format.h"
#include "fw-document.h"
#include "minimal-pdf.h"
#include "corpus-root.h"

#include <glib.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>

#include <archive.h>
#include <archive_entry.h>

typedef struct {
  const char *file;
  const char *needle;   /* a lowercase word that should appear in prose */
} ReflowSample;

static const ReflowSample SAMPLES[] = {
  { "playing-at-the-world-v2.epub", "the" },  /* EPUB */
  { "the-broken-god.mobi",          "the" },  /* MOBI / KF7 */
  { "datapoint.azw3",               "the" },  /* AZW3 / KF8 */
};
static const int N_SAMPLES = (int) (sizeof (SAMPLES) / sizeof (SAMPLES[0]));

/* Returns the number of failures for this sample (0 = pass). A missing
 * file is skipped, not a failure, so a partial corpus still runs. */
static int
test_one (const char *root, const ReflowSample *s)
{
  g_autofree char *path = g_build_filename (root, s->file, NULL);
  if (!g_file_test (path, G_FILE_TEST_EXISTS)) {
    printf ("  skip (missing): %s\n", s->file);
    return 0;
  }

  g_autoptr (GError) error = NULL;
  FwReflowDocument *doc = fw_reflow_document_new_for_path (path, &error);
  if (!doc) {
    fprintf (stderr, "  FAIL open %s: %s\n", s->file,
             error ? error->message : "(null)");
    return 1;
  }

  int fail = 0;

  /* produce_html is the live render path: parse the whole document and
   * stitch it into one HTML string plus an image table. */
  char *html = NULL;
  GHashTable *images = NULL;
  if (!fw_reflow_document_produce_html (doc, "stress", &html, &images, &error)) {
    fprintf (stderr, "  FAIL produce_html %s: %s\n", s->file,
             error ? error->message : "(null)");
    g_object_unref (doc);
    return 1;
  }

  /* FW_STRESS_DUMP_HTML=<dir>: write each sample's stitched HTML out
   * for eyeball inspection (publisher CSS links, id namespacing, href
   * rewrites).  Debugging affordance, not an assertion. */
  const char *dump_dir = g_getenv ("FW_STRESS_DUMP_HTML");
  if (dump_dir && html) {
    g_autofree char *out_path =
      g_strdup_printf ("%s/%s.html", dump_dir, s->file);
    g_file_set_contents (out_path, html, -1, NULL);
  }

  gsize html_len = html ? strlen (html) : 0;
  if (html_len == 0) {
    fprintf (stderr, "  FAIL %s: produce_html returned empty HTML\n", s->file);
    fail = 1;
  } else {
    /* Structural sanity: a stitched document has a body and closes. */
    if (!strstr (html, "<body") || !strstr (html, "</html>")) {
      fprintf (stderr, "  FAIL %s: HTML missing <body>/</html>\n", s->file);
      fail = 1;
    }
    /* Content smoke: a common word should survive into the rendered
     * HTML. Soft (WARN) — case / markup can hide it in edge cases. */
    g_autofree char *low = g_ascii_strdown (html, -1);
    if (!strstr (low, s->needle))
      fprintf (stderr, "  WARN %s: needle '%s' not found in HTML\n",
               s->file, s->needle);
  }

  /* The image table is optional, but when present every value must be a
   * non-empty GBytes (catches type / ownership bugs in the resolver). */
  guint n_images = 0;
  if (images) {
    GHashTableIter it;
    gpointer k, v;
    g_hash_table_iter_init (&it, images);
    while (g_hash_table_iter_next (&it, &k, &v)) {
      GBytes *b = v;
      if (!b || g_bytes_get_size (b) == 0) {
        fprintf (stderr, "  FAIL %s: image '%s' has no bytes\n",
                 s->file, (const char *) k);
        fail = 1;
        break;
      }
      n_images++;
    }
    g_hash_table_unref (images);
  }
  g_free (html);

  /* TOC (transfer-none, do not unref) + metadata (transfer-full, unref)
   * smoke: just call them and let ASan catch ownership bugs. */
  (void) fw_reflow_document_get_toc (doc);
  GHashTable *meta = fw_reflow_document_get_metadata (doc);
  if (meta) g_hash_table_unref (meta);

  printf ("  %s: html=%zu bytes images=%u %s\n",
          s->file, html_len, n_images, fail ? "FAIL" : "ok");

  g_object_unref (doc);
  return fail;
}

/* ── Active-content scrub (synthetic hostile EPUB) ──────────────────
 *
 * fw_reflow_html_process must strip <script>/<iframe>/<object>/<embed>,
 * inline on* handlers, and javascript:-scheme URLs from ebook markup —
 * the WebView runs with JavaScript enabled, so any survivor executes.
 * The fixture is built in-test (libarchive zip writer, same library the
 * EPUB backend reads with), so this section needs no corpus. */

static gboolean
zip_add (struct archive *a, const char *name, const char *data)
{
  size_t len = strlen (data);
  struct archive_entry *e = archive_entry_new ();
  archive_entry_set_pathname (e, name);
  archive_entry_set_size (e, (la_int64_t) len);
  archive_entry_set_filetype (e, AE_IFREG);
  archive_entry_set_perm (e, 0644);
  gboolean ok = archive_write_header (a, e) == ARCHIVE_OK &&
                archive_write_data (a, data, len) == (la_ssize_t) len;
  archive_entry_free (e);
  return ok;
}

static const char HOSTILE_CONTAINER[] =
  "<?xml version=\"1.0\"?>\n"
  "<container version=\"1.0\" "
    "xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">\n"
  "  <rootfiles><rootfile full-path=\"OEBPS/content.opf\" "
    "media-type=\"application/oebps-package+xml\"/></rootfiles>\n"
  "</container>\n";

static const char HOSTILE_OPF[] =
  "<?xml version=\"1.0\"?>\n"
  "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" "
    "unique-identifier=\"uid\">\n"
  "  <metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">\n"
  "    <dc:identifier id=\"uid\">urn:uuid:fw-stress-hostile</dc:identifier>\n"
  "    <dc:title>Hostile Markup Fixture</dc:title>\n"
  /* Language carries a markup breakout; XML-escaped here so the parsed
   * metadata value is `en"><script>top.location=…</script>` and the
   * emit layer must escape it again (a raw interpolation would inject
   * script through the <html lang="…"> attribute). */
  "    <dc:language>en&quot;&gt;&lt;script&gt;top.location="
    "\"https://evil.example/lang\"&lt;/script&gt;</dc:language>\n"
  "  </metadata>\n"
  "  <manifest>\n"
  "    <item id=\"ch1\" href=\"ch1.xhtml\" "
    "media-type=\"application/xhtml+xml\"/>\n"
  "  </manifest>\n"
  "  <spine><itemref idref=\"ch1\"/></spine>\n"
  "</package>\n";

static const char HOSTILE_CHAPTER[] =
  "<html><head><title>hostile</title></head><body>\n"
  "<p onclick=\"alert(1)\">Benign paragraph survives.</p>\n"
  "<p><em>inline kept</em></p>\n"
  "<img src=\"missing.png\" onerror=\"alert(2)\" onload=\"alert(3)\">\n"
  "<a href=\"javascript:alert(4)\">plain</a>\n"
  "<a href=\"java&#x0A;script:alert(5)\">split scheme</a>\n"
  "<a href=\"  JaVaScRiPt:alert(6)\">cased + padded</a>\n"
  "<a href=\"https://example.org/ok\">normal link kept</a>\n"
  "<iframe src=\"https://evil.example/\"></iframe>\n"
  "<object data=\"x.swf\"></object>\n"
  "<embed src=\"x.swf\">\n"
  "<script>alert(7)</script>\n"
  /* Publisher-CSS collection guard: an uppercase close must not break
   * out of the emitted <style> block (or the block must be skipped). */
  "<style>p{}</STYLE><script>top.location='https://evil.example/css'</script>\n"
  /* Self-navigating elements: none of these belong in a book. */
  "<meta http-equiv=\"refresh\" "
    "content=\"0;url=data:text/html;base64,PHNjcmlwdD4=\">\n"
  "<base href=\"https://evil.example/\">\n"
  "<form action=\"data:text/html,<b>form target</b>\">"
    "<input type=\"submit\"></form>\n"
  /* SVG: script-scheme xlink:href plus SMIL animation smuggling hrefs. */
  "<svg><a xlink:href=\"javascript:alert(11)\"><text>svg link</text></a>\n"
  "<animate attributeName=\"href\" to=\"javascript:alert(12)\" dur=\"1s\"/>\n"
  "<set attributeName=\"href\" to=\"javascript:alert(12)\"/>\n"
  "</svg>\n"
  "<noscript>Unrendered fallback text.</noscript>\n"
  "<!-- discarded comment --><?test discarded instruction?>\n"
  "<link rel=\"alternate stylesheet\" href=\"alternate.css\">\n"
  "<link rel=\"preload\" href=\"preloaded.png\">\n"
  "<svg viewBox=\"0 0 10 10\"><rect id=\"square\" width=\"10\" height=\"10\"/>"
  "<use href=\"#square\"/><foreignObject><p>Nested HTML</p></foreignObject>"
  "</svg>\n"
  "</body></html>\n";

static int
check_absent (const char *low, const char *needle, const char *what)
{
  if (strstr (low, needle)) {
    fprintf (stderr, "  FAIL scrub: %s survived ('%s' found in HTML)\n",
             what, needle);
    return 1;
  }
  return 0;
}

static int
test_scrub (void)
{
  g_autoptr (GError) error = NULL;
  g_autofree char *dir = g_dir_make_tmp ("fw-stress-reflow-XXXXXX", &error);
  if (!dir) {
    fprintf (stderr, "  FAIL scrub: tmp dir: %s\n",
             error ? error->message : "(null)");
    return 1;
  }
  g_autofree char *path = g_build_filename (dir, "hostile.epub", NULL);

  struct archive *a = archive_write_new ();
  archive_write_set_format_zip (a);
  gboolean wrote =
    archive_write_open_filename (a, path) == ARCHIVE_OK &&
    zip_add (a, "mimetype", "application/epub+zip") &&
    zip_add (a, "META-INF/container.xml", HOSTILE_CONTAINER) &&
    zip_add (a, "OEBPS/content.opf", HOSTILE_OPF) &&
    zip_add (a, "OEBPS/ch1.xhtml", HOSTILE_CHAPTER);
  archive_write_free (a);
  if (!wrote) {
    fprintf (stderr, "  FAIL scrub: could not write fixture zip\n");
    return 1;
  }

  int fail = 0;
  FwReflowDocument *doc = fw_reflow_document_new_for_path (path, &error);
  char *html = NULL;
  GHashTable *images = NULL;
  if (!doc ||
      !fw_reflow_document_produce_html (doc, "scrub", &html, &images, &error)) {
    fprintf (stderr, "  FAIL scrub: open/produce_html: %s\n",
             error ? error->message : "(null)");
    fail = 1;
  } else {
    g_autofree char *low = g_ascii_strdown (html, -1);
    fail += check_absent (low, "<script",     "script element");
    fail += check_absent (low, "<iframe",     "iframe element");
    fail += check_absent (low, "<object",     "object element");
    fail += check_absent (low, "<embed",      "embed element");
    fail += check_absent (low, "onclick",     "onclick handler");
    fail += check_absent (low, "onerror",     "onerror handler");
    fail += check_absent (low, "onload",      "onload handler");
    fail += check_absent (low, "javascript",  "javascript: URL");
    fail += check_absent (low, "alert(",      "script payload");
    fail += check_absent (low, "http-equiv",  "meta refresh");
    fail += check_absent (low, "<base",       "base element");
    fail += check_absent (low, "<form",       "form element");
    fail += check_absent (low, "<animate",    "svg animate element");
    fail += check_absent (low, "xlink:href",  "svg xlink:href");
    fail += check_absent (low, "<noscript",   "noscript element");
    fail += check_absent (low, "discarded comment", "HTML comment");
    fail += check_absent (low, "discarded instruction", "processing instruction");
    fail += check_absent (low, "alternate.css", "alternate stylesheet");
    fail += check_absent (low, "preloaded.png", "body preload link");
    fail += check_absent (low, "<use", "SVG use element");
    fail += check_absent (low, "<foreignobject", "SVG foreignObject element");
    if (!strstr (low, "<rect ") || !strstr (low, "width=\"10\"")) {
      fprintf (stderr, "  FAIL scrub: benign SVG rectangle was lost\n");
      fail++;
    }
    /* Raw (unescaped) attribute breakouts: the lang metadata must never
     * appear as live markup, and the skipped hostile style block must
     * leave no trace of its payload (its URL is unique to that block —
     * the escaped lang attribute legitimately still mentions its own). */
    fail += check_absent (low, "\"><script",   "lang breakout");
    fail += check_absent (low, "evil.example/css", "style-close breakout");
    fail += check_absent (low, "form target",  "form element");
    if (!strstr (low, "benign paragraph survives")) {
      fprintf (stderr, "  FAIL scrub: benign prose was lost\n");
      fail++;
    }
    if (!strstr (low, "https://example.org/ok")) {
      fprintf (stderr, "  FAIL scrub: benign href was lost\n");
      fail++;
    }
  }
  g_free (html);
  if (images) g_hash_table_unref (images);
  if (doc) g_object_unref (doc);

  (void) g_unlink (path);
  (void) g_rmdir (dir);

  printf ("  hostile.epub (synthetic): %s\n", fail ? "FAIL" : "ok");
  return fail ? 1 : 0;
}

static int
test_scrub_xml_nodes (void)
{
  xmlNodePtr body = xmlNewNode (NULL, BAD_CAST "body");
  xmlAddChild (body, xmlNewText (BAD_CAST "Keep this text"));
  xmlAddChild (body, xmlNewComment (BAD_CAST "Comment"));
  xmlAddChild (body, xmlNewPI (BAD_CAST "test", BAD_CAST "Instruction"));
  xmlAddChild (body, xmlNewCDataBlock (NULL, BAD_CAST "CDATA", 5));

  fw_reflow_html_process (body, "test", NULL, NULL);
  xmlNodePtr text = body->children;
  gboolean ok = text && !text->next && text->type == XML_TEXT_NODE &&
                xmlStrEqual (text->content, BAD_CAST "Keep this text");
  xmlFreeNode (body);

  if (!ok)
    fprintf (stderr, "  FAIL scrub: expected only the original XML text node\n");
  return ok ? 0 : 1;
}

/* ── Shared URI / CSS policy helpers (unit checks) ────────────────── */

static int
check_policy (gboolean got, gboolean want, const char *what)
{
  if (got != want) {
    fprintf (stderr, "  FAIL policy: %s = %d, want %d\n", what, got, want);
    return 1;
  }
  return 0;
}

/* ── TXT backend formats (synthetic, corpus-free) ─────────────────── *
 *
 * The TXT reflow backend handles UTF-8 (with or without BOM), UTF-16LE
 * /BE (BOM-driven unwrap), and a Latin-1 fallback; paragraphs split on
 * blank lines and plain text is HTML-escaped (a literal <script> in a
 * .txt must stay inert text). None of this had any test before v1.0.9. */

static guint8 *
txt_utf16 (const char *utf8, gboolean big_endian, gsize *out_len)
{
  glong src_len = (glong) strlen (utf8);
  GError *err = NULL;
  g_autofree char *converted = g_convert (utf8, src_len,
                                          big_endian ? "UTF-16BE"
                                                     : "UTF-16LE",
                                          "UTF-8", NULL, out_len, &err);
  g_assert_no_error (err);
  gsize out = *out_len;
  guint8 *buf = g_malloc (out + 2);
  buf[0] = big_endian ? 0xFE : 0xFF;
  buf[1] = big_endian ? 0xFF : 0xFE;
  memcpy (buf + 2, converted, out);
  *out_len = out + 2;
  return buf;
}

static int
expect_true (gboolean cond, const char *what)
{
  if (!cond) {
    fprintf (stderr, "  FAIL %s\n", what);
    return 1;
  }
  return 0;
}

static int
count_substrings (const char *haystack, const char *needle)
{
  int n = 0;
  const char *p = haystack;
  gsize nl = strlen (needle);
  while ((p = strstr (p, needle)) != NULL) {
    n++;
    p += nl;
  }
  return n;
}

static int
produce_and_check (const char *path, const char *label,
                   const char *const *needles_absent,
                   const char *const *needles_present,
                   const char *min_paragraph_marker)
{
  g_autoptr (GError) error = NULL;
  FwReflowDocument *doc = fw_reflow_document_new_for_path (path, &error);
  char *html = NULL;
  GHashTable *images = NULL;
  if (!doc ||
      !fw_reflow_document_produce_html (doc, label, &html, &images,
                                        &error)) {
    fprintf (stderr, "  FAIL %s: open/produce_html: %s\n",
             label, error ? error->message : "(null)");
    if (doc) g_object_unref (doc);
    g_free (html);
    if (images) g_hash_table_unref (images);
    return 1;
  }
  int fail = 0;
  g_autofree char *low = g_ascii_strdown (html, -1);
  for (gsize i = 0; needles_absent && needles_absent[i]; i++) {
    g_autofree char *low_needle = g_ascii_strdown (needles_absent[i], -1);
    fail += check_absent (low, low_needle, label);
  }
  for (gsize i = 0; needles_present && needles_present[i]; i++) {
    g_autofree char *low_needle =
      g_ascii_strdown (needles_present[i], -1);
    if (!strstr (low, low_needle)) {
      fprintf (stderr, "  FAIL %s: expected '%s' in output\n",
               label, needles_present[i]);
      fail++;
    }
  }
  if (min_paragraph_marker &&
      count_substrings (low, min_paragraph_marker) < 2) {
    fprintf (stderr, "  FAIL %s: expected >= 2 '%s' elements\n",
             label, min_paragraph_marker);
    fail++;
  }
  if (fail) {
    /* Debug affordance: keep the failing output for eyeballing. */
    g_autofree char *dump = g_strdup_printf ("/tmp/fw-fail-%s.html", label);
    g_file_set_contents (dump, html, -1, NULL);
    fprintf (stderr, "  (dumped output to %s)\n", dump);
  }
  g_free (html);
  if (images) g_hash_table_unref (images);
  g_object_unref (doc);
  printf ("  %s (synthetic): %s\n", label, fail ? "FAIL" : "ok");
  return fail ? 1 : 0;
}

static int
test_txt_formats (void)
{
  g_autoptr (GError) error = NULL;
  g_autofree char *dir = g_dir_make_tmp ("fw-stress-txt-XXXXXX", &error);
  if (!dir) {
    fprintf (stderr, "  FAIL txt: tmp dir: %s\n",
             error ? error->message : "(null)");
    return 1;
  }
  int fail = 0;

  /* Plain UTF-8: two paragraphs, a literal script tag as text. */
  {
    static const char CONTENT[] =
      "First paragraph with real prose.\n"
      "\n"
      "Second paragraph mentions <script>alert(40)</script> plainly.\n";
    g_autofree char *path = g_build_filename (dir, "plain.txt", NULL);
    g_file_set_contents (path, CONTENT, -1, NULL);
    /* The literal script tag must survive only as escaped, inert text
     * (NOHTML-style escaping is the TXT backend's defense), so a raw
     * "<script" element must be absent while the prose is present. The
     * escaped payload itself ("alert(40)") legitimately remains as
     * visible text, same rule as the Markdown fixture. */
    static const char *const absent[] = { "<script", NULL };
    static const char *const present[] = {
      "first paragraph", "second paragraph", NULL,
    };
    fail += produce_and_check (path, "txt-utf8", absent, present, "<p>");
  }

  /* UTF-16LE with BOM. */
  {
    gsize len = 0;
    g_autofree guint8 *bytes = txt_utf16 ("Utf sixteen lead text", FALSE,
                                          &len);
    g_autofree char *path = g_build_filename (dir, "utf16le.txt", NULL);
    g_file_set_contents (path, (const char *) bytes, (gssize) len, NULL);
    static const char *const present[] = { "utf sixteen lead text", NULL };
    fail += produce_and_check (path, "txt-utf16le", NULL, present, NULL);
  }

  /* UTF-16BE with BOM. */
  {
    gsize len = 0;
    g_autofree guint8 *bytes = txt_utf16 ("Utf sixteen big text", TRUE,
                                         &len);
    g_autofree char *path = g_build_filename (dir, "utf16be.txt", NULL);
    g_file_set_contents (path, (const char *) bytes, (gssize) len, NULL);
    static const char *const present[] = { "utf sixteen big text", NULL };
    fail += produce_and_check (path, "txt-utf16be", NULL, present, NULL);
  }

  /* Latin-1 fallback: 0xE9 is 'é' in Latin-1 and never valid UTF-8. */
  {
    static const char CONTENT[] =
      "A caf\xe9 paragraph in latin one. One more sentence to keep the "
      "decoder honest.";
    g_autofree char *path = g_build_filename (dir, "latin1.txt", NULL);
    g_file_set_contents (path, CONTENT, -1, NULL);
    static const char *const present[] = { "caf\xc3\xa9 paragraph", NULL };
    fail += produce_and_check (path, "txt-latin1", NULL, present, NULL);
  }

  const char *txt_files[] = { "plain.txt", "utf16le.txt", "utf16be.txt",
                              "latin1.txt" };
  for (gsize i = 0; i < G_N_ELEMENTS (txt_files); i++) {
    g_autofree char *p = g_build_filename (dir, txt_files[i], NULL);
    (void) g_unlink (p);
  }
  (void) g_rmdir (dir);
  return fail ? 1 : 0;
}

/* ── FB2 backend (synthetic, corpus-free) ─────────────────────────── *
 *
 * Covers description/title-info metadata, section/title walking, the
 * image pipeline (<image l:href="#id"> → framework-img:// over decoded
 * <binary> bytes), and the l:href script-scheme guard. Also exercised
 * zipped (.fb2.zip), since that dispatches through a different open
 * path (v0.67). */

static const char MINIMAL_FB2[] =
  "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
  "<FictionBook xmlns=\"http://www.gribuser.ru/xml/fictionbook/2.0\"\n"
  "             xmlns:l=\"http://www.gribuser.ru/xml/fictionbook/2.0/link\">\n"
  "  <description><title-info>"
  "<book-title>Fixture FB2 Book</book-title>"
  "<coverpage><image l:href=\"#img1.png\"/></coverpage>"
  "</title-info></description>\n"
  "  <body>\n"
  "    <section>\n"
  "      <title><p>Chapter One</p></title>\n"
  "      <p>FB2 prose paragraph survives.</p>\n"
  "      <p><a l:href=\"javascript:alert(41)\">bad fb2 link</a></p>\n"
  "      <p><a l:href=\"#chap2\">internal fb2 link</a></p>\n"
  "      <image l:href=\"#img1.png\"/>\n"
  "    </section>\n"
  "    <section id=\"chap2\"><p>Second section body.</p></section>\n"
  "  </body>\n"
  "  <binary id=\"img1.png\" content-type=\"image/png\">"
  "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQ"
  "GAhKmMIQAAAABJRU5ErkJggg==</binary>\n"
  "</FictionBook>\n";

static int
test_fb2_document (void)
{
  g_autoptr (GError) error = NULL;
  g_autofree char *dir = g_dir_make_tmp ("fw-stress-fb2-XXXXXX", &error);
  if (!dir) {
    fprintf (stderr, "  FAIL fb2: tmp dir: %s\n",
             error ? error->message : "(null)");
    return 1;
  }
  g_autofree char *path = g_build_filename (dir, "book.fb2", NULL);
  g_file_set_contents (path, MINIMAL_FB2, -1, NULL);

  int fail = 0;
  FwReflowDocument *doc = fw_reflow_document_new_for_path (path, &error);
  char *html = NULL;
  GHashTable *images = NULL;
  if (!doc ||
      !fw_reflow_document_produce_html (doc, "fb2", &html, &images,
                                        &error)) {
    fprintf (stderr, "  FAIL fb2: open/produce_html: %s\n",
             error ? error->message : "(null)");
    fail = 1;
  } else {
    g_autofree char *low = g_ascii_strdown (html, -1);
    fail += check_absent (low, "javascript", "fb2 script-scheme href");
    fail += check_absent (low, "alert(", "fb2 script payload");
    fail += expect_true (strstr (low, "fb2 prose paragraph survives") != NULL,
                         "fb2 prose lost");
    fail += expect_true (strstr (low, "chapter one") != NULL, "fb2 section title lost");
    fail += expect_true (strstr (html, "framework-img://") != NULL,
                         "fb2 image was not rewritten to the framework-img scheme");
    fail += expect_true (images && g_hash_table_size (images) > 0,
                         "fb2 binary image missing from the image table");
    /* The reading stylesheet carries its publisher-styles toggle id in
       every backend (#68), and a description/coverpage image leads
       the book as a cover section (#78). */
    fail += expect_true (strstr (html, "<style id=\"fw-reading-css\">") != NULL,
                         "fb2 reading-css id missing");
    fail += expect_true (strstr (html, "class=\"cover\"") != NULL,
                         "fb2 coverpage did not produce a cover section");
    GHashTable *meta = fw_reflow_document_get_metadata (doc);
    if (!meta || !g_hash_table_lookup (meta, "title") ||
        strcmp (g_hash_table_lookup (meta, "title"),
                "Fixture FB2 Book") != 0)
      fail += expect_true (meta && g_hash_table_lookup (meta, "title") && strcmp (g_hash_table_lookup (meta, "title"), "Fixture FB2 Book") == 0, "fb2 book-title metadata missing");
    if (meta) g_hash_table_unref (meta);
  }
  if (fail && html)
    g_file_set_contents ("/tmp/fw-fail-fb2.html", html, -1, NULL);
  g_free (html);
  if (images) g_hash_table_unref (images);
  if (doc) g_object_unref (doc);

  (void) g_unlink (path);
  (void) g_rmdir (dir);
  printf ("  book.fb2 (synthetic): %s\n", fail ? "FAIL" : "ok");
  return fail ? 1 : 0;
}

static int
test_fb2_zip (void)
{
  g_autoptr (GError) error = NULL;
  g_autofree char *dir = g_dir_make_tmp ("fw-stress-fb2z-XXXXXX", &error);
  if (!dir) {
    fprintf (stderr, "  FAIL fb2.zip: tmp dir: %s\n",
             error ? error->message : "(null)");
    return 1;
  }
  g_autofree char *path = g_build_filename (dir, "book.fb2.zip", NULL);
  struct archive *a = archive_write_new ();
  archive_write_set_format_zip (a);
  gboolean wrote =
    archive_write_open_filename (a, path) == ARCHIVE_OK &&
    zip_add (a, "book.fb2", MINIMAL_FB2);
  archive_write_free (a);
  if (!wrote) {
    fprintf (stderr, "  FAIL fb2.zip: could not write fixture\n");
    return 1;
  }

  int fail = 0;
  FwReflowDocument *doc = fw_reflow_document_new_for_path (path, &error);
  char *html = NULL;
  GHashTable *images = NULL;
  if (!doc ||
      !fw_reflow_document_produce_html (doc, "fb2zip", &html, &images,
                                        &error)) {
    fprintf (stderr, "  FAIL fb2.zip: open/produce_html: %s\n",
             error ? error->message : "(null)");
    fail = 1;
  } else {
    g_autofree char *low = g_ascii_strdown (html, -1);
    fail += expect_true (strstr (low, "fb2 prose paragraph survives") != NULL,
                         "fb2.zip prose lost");
  }
  g_free (html);
  if (images) g_hash_table_unref (images);
  if (doc) g_object_unref (doc);

  (void) g_unlink (path);
  (void) g_rmdir (dir);
  printf ("  book.fb2.zip (synthetic): %s\n", fail ? "FAIL" : "ok");
  return fail ? 1 : 0;
}

/* ── Reflow negative paths (synthetic, corpus-free) ───────────────── */

static int
test_reflow_negatives (void)
{
  g_autoptr (GError) error = NULL;
  g_autofree char *dir = g_dir_make_tmp ("fw-stress-neg-XXXXXX", &error);
  if (!dir) {
    fprintf (stderr, "  FAIL negatives: tmp dir: %s\n",
             error ? error->message : "(null)");
    return 1;
  }
  int fail = 0;

  /* Empty (0-byte) TXT: opens, produces structurally valid HTML. */
  {
    g_autofree char *path = g_build_filename (dir, "empty.txt", NULL);
    g_file_set_contents (path, "", -1, NULL);
    g_clear_error (&error);
    FwReflowDocument *doc = fw_reflow_document_new_for_path (path, &error);
    char *html = NULL;
    GHashTable *images = NULL;
    if (!doc || !fw_reflow_document_produce_html (doc, "neg", &html,
                                                  &images, &error)) {
      fprintf (stderr, "  FAIL negatives: empty txt must open and "
                       "produce: %s\n", error ? error->message : "(null)");
      fail++;
    } else if (!strstr (html, "<body")) {
      fprintf (stderr, "  FAIL negatives: empty txt output has no body\n");
      fail++;
    }
    g_free (html);
    if (images) g_hash_table_unref (images);
    if (doc) g_object_unref (doc);
  }

  /* Missing file: NULL with a populated GError. */
  {
    g_clear_error (&error);
    g_autofree char *path = g_build_filename (dir, "missing.md", NULL);
    FwReflowDocument *doc = fw_reflow_document_new_for_path (path, &error);
    if (doc || !error) {
      fprintf (stderr, "  FAIL negatives: missing file must fail with "
                       "an error set\n");
      fail++;
      if (doc) g_object_unref (doc);
    }
  }

  /* Unsupported extension: NULL with a populated GError. */
  {
    g_clear_error (&error);
    g_autofree char *path = g_build_filename (dir, "nothing.xyz", NULL);
    g_file_set_contents (path, "x", -1, NULL);
    FwReflowDocument *doc = fw_reflow_document_new_for_path (path, &error);
    if (doc || !error) {
      fprintf (stderr, "  FAIL negatives: unsupported extension must "
                       "fail with an error set\n");
      fail++;
      if (doc) g_object_unref (doc);
    }
  }

  const char *neg_files[] = { "empty.txt", "missing.md", "nothing.xyz" };
  for (gsize i = 0; i < G_N_ELEMENTS (neg_files); i++) {
    g_autofree char *p = g_build_filename (dir, neg_files[i], NULL);
    (void) g_unlink (p);
  }
  (void) g_rmdir (dir);
  printf ("  reflow negatives (synthetic): %s\n", fail ? "FAIL" : "ok");
  return fail ? 1 : 0;
}

static int
test_uri_policy (void)
{
  static const struct { const char *uri; gboolean external; } uris[] = {
    { "https://example.org/",        TRUE  },
    { "HTTPS://EXAMPLE.ORG/Path",    TRUE  },   /* scheme parse is case-free */
    { "http://example.org/",         TRUE  },
    { "mailto:someone@example.org",  TRUE  },
    { "MailTo:someone@example.org",  TRUE  },
    { "file:///etc/passwd",          FALSE },
    { "smb://host/share",            FALSE },
    { "javascript:alert(1)",         FALSE },
    { "vbscript:x",                  FALSE },
    { "data:text/html,<b>x</b>",     FALSE },
    { "ftp://example.org/",          FALSE },
    { "custom-scheme://x",           FALSE },
    { "relative/page.xhtml",         FALSE },
    { "#fragment",                   FALSE },
    { "",                            FALSE },
    { NULL,                          FALSE },
  };
  static const struct { const char *css; gboolean safe; } css[] = {
    { "p { color: red }",            TRUE  },
    { "a:hover { text-decoration: underline }", TRUE },
    { "</style",                     FALSE },
    { "</STYLE>",                    FALSE },
    { "p{}</StYlE><script>",         FALSE },
    { "x</styleee",                  FALSE },   /* prefix match on purpose */
    { "",                            FALSE },
    { NULL,                          FALSE },
  };

  int fail = 0;
  for (gsize i = 0; i < G_N_ELEMENTS (uris); i++) {
    char *what = g_strdup_printf ("fw_reflow_uri_is_external('%s')",
                                  uris[i].uri ? uris[i].uri : "(null)");
    fail += check_policy (fw_reflow_uri_is_external (uris[i].uri),
                          uris[i].external, what);
    g_free (what);
  }
  for (gsize i = 0; i < G_N_ELEMENTS (css); i++) {
    char *what = g_strdup_printf ("fw_reflow_css_block_is_safe('%s')",
                                  css[i].css ? css[i].css : "(null)");
    fail += check_policy (fw_reflow_css_block_is_safe (css[i].css),
                          css[i].safe, what);
    g_free (what);
  }
  printf ("  uri/css policy (synthetic): %s\n", fail ? "FAIL" : "ok");
  return fail ? 1 : 0;
}

/* ── Markdown link scrub (synthetic hostile .md) ──────────────────── *
 *
 * MD_FLAG_NOHTML escapes raw HTML, but Markdown link syntax is not raw
 * HTML: `[x](javascript:…)` used to reach the WebView as a live anchor.
 * The produce_html scrub pass must neutralize it. */

static const char HOSTILE_MD[] =
  "# Hostile Markdown\n\n"
  "[click me](javascript:alert(20))\n\n"
  "[padded](  JaVaScRiPt:alert(21) )\n\n"
  "<script>alert(22)</script>\n\n"
  "Benign markdown prose survives.\n\n"
  "[normal](https://example.org/ok)\n";

static int
test_md_scrub (void)
{
  g_autoptr (GError) error = NULL;
  g_autofree char *dir = g_dir_make_tmp ("fw-stress-md-XXXXXX", &error);
  if (!dir) {
    fprintf (stderr, "  FAIL md-scrub: tmp dir: %s\n",
             error ? error->message : "(null)");
    return 1;
  }
  g_autofree char *path = g_build_filename (dir, "hostile.md", NULL);
  if (g_file_set_contents (path, HOSTILE_MD, -1, NULL) != TRUE) {
    fprintf (stderr, "  FAIL md-scrub: could not write fixture\n");
    return 1;
  }

  int fail = 0;
  FwReflowDocument *doc = fw_reflow_document_new_for_path (path, &error);
  char *html = NULL;
  GHashTable *images = NULL;
  if (!doc ||
      !fw_reflow_document_produce_html (doc, "mdscrub", &html, &images,
                                        &error)) {
    fprintf (stderr, "  FAIL md-scrub: open/produce_html: %s\n",
             error ? error->message : "(null)");
    fail = 1;
  } else {
    g_autofree char *low = g_ascii_strdown (html, -1);
    /* The fix under test: script-scheme hrefs must not survive as link
     * attributes. (NOHTML deliberately escapes raw HTML to inert text,
     * so escaped `alert(` payloads in prose are fine and not asserted.) */
    fail += check_absent (low, "href=\"javascript", "javascript: href");
    fail += check_absent (low, "<script",    "script element");
    if (!strstr (low, "benign markdown prose survives")) {
      fprintf (stderr, "  FAIL md-scrub: benign prose was lost\n");
      fail++;
    }
    if (!strstr (low, "click me") || !strstr (low, "normal")) {
      fprintf (stderr, "  FAIL md-scrub: anchor text was lost\n");
      fail++;
    }
    if (!strstr (low, "https://example.org/ok")) {
      fprintf (stderr, "  FAIL md-scrub: benign href was lost\n");
      fail++;
    }
  }
  g_free (html);
  if (images) g_hash_table_unref (images);
  if (doc) g_object_unref (doc);

  (void) g_unlink (path);
  (void) g_rmdir (dir);

  printf ("  hostile.md (synthetic): %s\n", fail ? "FAIL" : "ok");
  return fail ? 1 : 0;
}

/* ── EPUB extraction caps (synthetic oversized archives) ──────────── *
 *
 * read_zip_entries must not trust header-declared sizes for one upfront
 * allocation: the streamed read tracks real bytes against a per-entry
 * cap (256 MB — oversized entries are skipped) and a total cap (1 GB —
 * tripping it fails the open instead of buffering toward OOM). */

static gboolean
zip_add_zeros (struct archive *a, const char *name, gint64 size)
{
  static char zero_chunk[1 << 20];   /* zero-initialized */
  struct archive_entry *e = archive_entry_new ();
  archive_entry_set_pathname (e, name);
  archive_entry_set_size (e, size);
  archive_entry_set_filetype (e, AE_IFREG);
  archive_entry_set_perm (e, 0644);
  gboolean ok = archive_write_header (a, e) == ARCHIVE_OK;
  while (ok && size > 0) {
    gsize n = size > (gint64) sizeof zero_chunk
                ? sizeof zero_chunk : (gsize) size;
    ok = archive_write_data (a, zero_chunk, n) == (la_ssize_t) n;
    size -= (gint64) n;
  }
  archive_entry_free (e);
  return ok;
}

static int
test_epub_caps (void)
{
  g_autoptr (GError) error = NULL;
  g_autofree char *dir = g_dir_make_tmp ("fw-stress-caps-XXXXXX", &error);
  if (!dir) {
    fprintf (stderr, "  FAIL epub-caps: tmp dir: %s\n",
             error ? error->message : "(null)");
    return 1;
  }
  int fail = 0;
  int fail_a = 0;
  int fail_b = 0;

  /* Fixture A: an entry claiming (and holding) 300 MB — over the
   * per-entry cap, so it is skipped and the rest of the book opens. */
  {
    g_autofree char *path = g_build_filename (dir, "oversize.epub", NULL);
    struct archive *a = archive_write_new ();
    archive_write_set_format_zip (a);
    gboolean wrote =
      archive_write_open_filename (a, path) == ARCHIVE_OK &&
      zip_add (a, "mimetype", "application/epub+zip") &&
      zip_add (a, "META-INF/container.xml", HOSTILE_CONTAINER) &&
      zip_add (a, "OEBPS/content.opf", HOSTILE_OPF) &&
      zip_add (a, "OEBPS/ch1.xhtml",
               "<html><body><p>tiny chapter</p></body></html>") &&
      zip_add_zeros (a, "OEBPS/big.bin", (gint64) 300 * 1024 * 1024);
    archive_write_free (a);
    if (!wrote) {
      fprintf (stderr, "  FAIL epub-caps: could not write oversize zip\n");
      fail_a = 1;
    } else {
      FwReflowDocument *doc = fw_reflow_document_new_for_path (path, &error);
      if (!doc) {
        fprintf (stderr, "  FAIL epub-caps: oversize entry must be "
                         "skipped, not fail the open: %s\n",
                 error ? error->message : "(null)");
        fail_a = 1;
      } else {
        char *html = NULL;
        GHashTable *images = NULL;
        if (!fw_reflow_document_produce_html (doc, "caps", &html,
                                              &images, &error)) {
          fprintf (stderr, "  FAIL epub-caps: produce_html after skip: %s\n",
                   error ? error->message : "(null)");
          fail_a = 1;
        } else {
          g_autofree char *low = g_ascii_strdown (html, -1);
          if (strstr (low, "big.bin")) {
            fprintf (stderr, "  FAIL epub-caps: skipped entry leaked into "
                             "the document\n");
            fail_a = 1;
          }
        }
        g_free (html);
        if (images) g_hash_table_unref (images);
        g_object_unref (doc);
      }
    }
    (void) g_unlink (path);
    printf ("  epub oversize-entry skip (synthetic): %s\n",
            fail_a ? "FAIL" : "ok");
  }

  fail += fail_a;

  /* Fixture B: five 220 MB entries — each under the per-entry cap but
   * 1.1 GB together, over the 1 GB total cap. The open must fail with
   * the cap error instead of buffering toward OOM. No container/opf:
   * the cap trips before the OPF stage. */
  {
    g_clear_error (&error);
    g_autofree char *path = g_build_filename (dir, "totalcap.epub", NULL);
    struct archive *a = archive_write_new ();
    archive_write_set_format_zip (a);
    gboolean wrote = archive_write_open_filename (a, path) == ARCHIVE_OK;
    for (int i = 0; wrote && i < 5; i++) {
      char *name = g_strdup_printf ("blob%d.bin", i);
      wrote = zip_add_zeros (a, name, (gint64) 220 * 1024 * 1024);
      g_free (name);
    }
    archive_write_free (a);
    if (!wrote) {
      fprintf (stderr, "  FAIL epub-caps: could not write total-cap zip\n");
      fail_b += 1;
    } else {
      FwReflowDocument *doc = fw_reflow_document_new_for_path (path, &error);
      if (doc) {
        fprintf (stderr, "  FAIL epub-caps: open must fail past the "
                         "total cap\n");
        g_object_unref (doc);
        fail_b += 1;
      } else if (!error || !strstr (error->message, "cap")) {
        fprintf (stderr, "  FAIL epub-caps: expected the cap error, got: %s\n",
                 error ? error->message : "(null)");
        fail_b += 1;
      }
    }
    (void) g_unlink (path);
    printf ("  epub total-cap open (synthetic): %s\n",
            fail_b ? "FAIL" : "ok");
  }

  fail += fail_b;

  (void) g_rmdir (dir);
  return fail ? 1 : 0;
}

/* ── Publisher CSS + links + font de-obfuscation (synthetic EPUB) ────
 *
 * Covers the v0.79 Phase 17.x work: stylesheet <link>s served through
 * /res/, per-chapter id namespacing, cross-chapter href rewriting, TOC
 * anchor translation to DOM ids, and IDPF font de-obfuscation. */

static const char PUB_UID[] = "urn:uuid:12345678-1234-1234-1234-123456789abc";

/* Namespace-prefixed tags (opf:), a whitespace-delimited properties
 * token ("nav" inside "navdoc toc"? no: "nav toc navdoc" would match
 * all three; use exactly that to prove token matching), and an SVG
 * cover image (#78). */
static const char PUB_OPF[] =
  "<?xml version=\"1.0\"?>\n"
  "<opf:package xmlns:opf=\"http://www.idpf.org/2007/opf\" version=\"2.0\" "
    "unique-identifier=\"uid\">\n"
  "  <opf:metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">\n"
  "    <dc:identifier id=\"uid\">urn:uuid:12345678-1234-1234-1234-123456789abc</dc:identifier>\n"
  "    <dc:title>Publisher CSS Fixture</dc:title>\n"
  "  </opf:metadata>\n"
  "  <opf:manifest>\n"
  "    <opf:item id=\"ch1\" href=\"ch1.xhtml\" media-type=\"application/xhtml+xml\"/>\n"
  "    <opf:item id=\"ch2\" href=\"ch2.xhtml\" media-type=\"application/xhtml+xml\"/>\n"
  "    <opf:item id=\"css\" href=\"styles/main.css\" media-type=\"text/css\"/>\n"
  "    <opf:item id=\"fnt\" href=\"fonts/test.otf\" media-type=\"font/otf\"/>\n"
  "    <opf:item id=\"ncx\" href=\"toc.ncx\" media-type=\"application/x-dtbncx+xml\"/>\n"
  "    <opf:item id=\"svgcov\" href=\"cover.svg\" media-type=\"image/svg+xml\"/>\n"
  "    <opf:item id=\"nav\" href=\"toc.xhtml\" media-type=\"application/xhtml+xml\" "
      "properties=\"nav navdoc\"/>\n"
  "  </opf:manifest>\n"
  "  <opf:spine toc=\"ncx\"><opf:itemref idref=\"ch1\"/>"
      "<opf:itemref idref=\"ch2\"/></opf:spine>\n"
  "</opf:package>\n";

static const char PUB_NCX[] =
  "<?xml version=\"1.0\"?>\n"
  "<ncx xmlns=\"http://www.daisy.org/z3986/2005/ncx/\" version=\"2005-1\">\n"
  "  <navMap>\n"
  "    <navPoint id=\"n1\"><navLabel><text>Target Section</text></navLabel>"
      "<content src=\"ch2.xhtml#target\"/></navPoint>\n"
  "    <navPoint id=\"n2\"><navLabel><text>Chapter One</text></navLabel>"
      "<content src=\"ch1.xhtml\"/></navPoint>\n"
  "  </navMap>\n"
  "</ncx>\n";

static const char PUB_CH1[] =
  "<html><head>"
  "<link rel=\"stylesheet prefetch\" href=\"styles/main.css?v=4.7.0\"/>"
  "</head><body>\n"
  "<p id=\"note1\">Note one target.</p>\n"
  "<a href=\"#note1\">same-file link</a>\n"
  "<a href=\"ch2.xhtml#target\">cross-file fragment</a>\n"
  "<a href=\"ch2.xhtml\">cross-file chapter</a>\n"
  "<svg width=\"1\" height=\"1\"><image xlink:href=\"cover.svg\"/></svg>\n"
  "</body></html>\n";

static const char PUB_CH2[] =
  "<html><head>"
  "<link rel=\"stylesheet\" href=\"styles/main.css\"/>"
  "</head><body>\n"
  "<h1 id=\"target\">Target</h1>\n"
  "<a href=\"ch1.xhtml#note1\">back-reference</a>\n"
  "</body></html>\n";

static const char PUB_CSS[] =
  "@font-face { font-family: T; src: url(../fonts/test.otf); }\n"
  "p { color: teal; }\n";

static const char PUB_ENCRYPTION[] =
  "<?xml version=\"1.0\"?>\n"
  "<encryption xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\""
  " xmlns:enc=\"http://www.w3.org/2001/04/xmlenc#\">\n"
  "  <enc:EncryptedData>\n"
  "    <enc:EncryptionMethod Algorithm=\"http://www.idpf.org/2008/embedding\"/>\n"
  "    <enc:CipherData><enc:CipherReference URI=\"OEBPS/fonts/test.otf\"/></enc:CipherData>\n"
  "  </enc:EncryptedData>\n"
  "</encryption>\n";

/* IDPF-obfuscate `data` in place: XOR the first 1040 bytes with the
 * cycled SHA-1 of the whitespace-stripped unique identifier — the same
 * derivation the backend must invert. */
static void
idpf_obfuscate (guint8 *data, gsize len, const char *ident)
{
  guint8 key[20];
  gsize klen = sizeof key;
  GChecksum *ck = g_checksum_new (G_CHECKSUM_SHA1);
  g_checksum_update (ck, (const guchar *) ident, -1);   /* no ws in fixture */
  g_checksum_get_digest (ck, key, &klen);
  g_checksum_free (ck);
  gsize limit = MIN (len, (gsize) 1040);
  for (gsize i = 0; i < limit; i++)
    data[i] ^= key[i % sizeof key];
}

static int
pub_check (gboolean ok, const char *what)
{
  if (!ok)
    fprintf (stderr, "  FAIL publisher-css: %s\n", what);
  return ok ? 0 : 1;
}

static guint
count_occurrences (const char *hay, const char *needle)
{
  guint n = 0;
  for (const char *p = hay; (p = strstr (p, needle)) != NULL;
       p += strlen (needle))
    n++;
  return n;
}

static int
test_publisher_css (void)
{
  g_autoptr (GError) error = NULL;
  g_autofree char *dir = g_dir_make_tmp ("fw-stress-pubcss-XXXXXX", &error);
  if (!dir) {
    fprintf (stderr, "  FAIL publisher-css: tmp dir: %s\n",
             error ? error->message : "(null)");
    return 1;
  }
  g_autofree char *path = g_build_filename (dir, "pubcss.epub", NULL);

  /* Font plaintext: a recognizable 2 KB pattern (longer than the 1040
   * XOR window, so the tail must round-trip untouched too). */
  gsize font_len = 2048;
  g_autofree guint8 *font_plain = g_malloc (font_len);
  for (gsize i = 0; i < font_len; i++)
    font_plain[i] = (guint8) (i * 7 + 13);
  g_autofree guint8 *font_obf = g_memdup2 (font_plain, font_len);
  idpf_obfuscate (font_obf, font_len, PUB_UID);

  struct archive *a = archive_write_new ();
  archive_write_set_format_zip (a);
  gboolean wrote =
    archive_write_open_filename (a, path) == ARCHIVE_OK &&
    zip_add (a, "mimetype", "application/epub+zip") &&
    zip_add (a, "META-INF/container.xml", HOSTILE_CONTAINER) &&
    zip_add (a, "META-INF/encryption.xml", PUB_ENCRYPTION) &&
    zip_add (a, "OEBPS/content.opf", PUB_OPF) &&
    zip_add (a, "OEBPS/toc.ncx", PUB_NCX) &&
    zip_add (a, "OEBPS/ch1.xhtml", PUB_CH1) &&
    zip_add (a, "OEBPS/ch2.xhtml", PUB_CH2) &&
    zip_add (a, "OEBPS/cover.svg",
             "<svg xmlns='http://www.w3.org/2000/svg'></svg>") &&
    zip_add (a, "OEBPS/styles/main.css", PUB_CSS);
  if (wrote) {
    struct archive_entry *e = archive_entry_new ();
    archive_entry_set_pathname (e, "OEBPS/fonts/test.otf");
    archive_entry_set_size (e, (la_int64_t) font_len);
    archive_entry_set_filetype (e, AE_IFREG);
    archive_entry_set_perm (e, 0644);
    wrote = archive_write_header (a, e) == ARCHIVE_OK &&
            archive_write_data (a, font_obf, font_len) == (la_ssize_t) font_len;
    archive_entry_free (e);
  }
  archive_write_free (a);
  if (!wrote) {
    fprintf (stderr, "  FAIL publisher-css: could not write fixture zip\n");
    return 1;
  }

  int fail = 0;
  FwReflowDocument *doc = fw_reflow_document_new_for_path (path, &error);
  char *html = NULL;
  GHashTable *images = NULL;
  if (!doc ||
      !fw_reflow_document_produce_html (doc, "pub", &html, &images, &error)) {
    fprintf (stderr, "  FAIL publisher-css: open/produce_html: %s\n",
             error ? error->message : "(null)");
    fail = 1;
  } else {
    /* Publisher stylesheet link, served by path, deduped to one. The
     * fixture's link carries a cache-buster query (?v=4.7.0) and a
     * multi-token rel: both must strip/match (#78). */
    const char *sheet =
      "href=\"framework-img://pub/res/OEBPS/styles/main.css\"";
    fail += pub_check (count_occurrences (html, sheet) == 1,
                       "stylesheet <link> missing or not deduped");
    /* SVG <image> cover rewrite (#78): the resolver reads xlink:href
     * and rewrites it in place. */
    fail += pub_check (strstr (html,
      "framework-img://pub/svgcov") != NULL,
      "svg <image> href not rewritten to framework-img");
    /* The rewrite must replace in place, not add a duplicate attr. */
    fail += pub_check (strstr (html, "xlink:href=\"cover.svg\"") == NULL,
      "raw svg href survived");
    /* Id namespacing + href rewriting. */
    fail += pub_check (strstr (html, "id=\"s0-note1\"") != NULL,
                       "chapter id not namespaced");
    fail += pub_check (strstr (html, "href=\"#s0-note1\"") != NULL,
                       "same-file href not rewritten");
    fail += pub_check (strstr (html, "href=\"#s1-target\"") != NULL,
                       "cross-file fragment href not rewritten");
    fail += pub_check (strstr (html, "href=\"#spine-1\"") != NULL,
                       "cross-file chapter href not rewritten");
    fail += pub_check (strstr (html, "href=\"ch2.xhtml") == NULL,
                       "raw cross-file href survived");
    /* Reading stylesheet keeps its toggle-exempt id. */
    fail += pub_check (strstr (html, "<style id=\"fw-reading-css\">") != NULL,
                       "reading stylesheet id missing");

    /* De-obfuscated font served through the resource table. */
    GHashTable *res = fw_reflow_document_get_resources (doc);
    GBytes *font = res ? g_hash_table_lookup (res, "OEBPS/fonts/test.otf")
                       : NULL;
    if (pub_check (font != NULL, "font missing from resource table") == 0) {
      gsize n = 0;
      const guint8 *b = g_bytes_get_data (font, &n);
      fail += pub_check (n == font_len &&
                         memcmp (b, font_plain, font_len) == 0,
                         "font bytes not de-obfuscated");
    } else {
      fail += 1;
    }

    /* TOC anchors translated to DOM ids. */
    GListModel *toc = fw_reflow_document_get_toc (doc);
    if (toc && g_list_model_get_n_items (toc) == 2) {
      FwReflowTocItem *i0 = g_list_model_get_item (toc, 0);
      FwReflowTocItem *i1 = g_list_model_get_item (toc, 1);
      fail += pub_check (
        g_strcmp0 (fw_reflow_toc_item_get_anchor_id (i0), "s1-target") == 0,
        "fragment TOC anchor not translated");
      fail += pub_check (
        g_strcmp0 (fw_reflow_toc_item_get_anchor_id (i1), "spine-0") == 0,
        "chapter TOC anchor not translated");
      g_object_unref (i0);
      g_object_unref (i1);
    } else {
      fail += pub_check (FALSE, "TOC missing or wrong size");
    }
  }
  g_free (html);
  if (images) g_hash_table_unref (images);
  if (doc) g_object_unref (doc);

  (void) g_unlink (path);
  (void) g_rmdir (dir);

  printf ("  pubcss.epub (synthetic): %s\n", fail ? "FAIL" : "ok");
  return fail ? 1 : 0;
}

/* ── EPUB percent-encoded URLs (#40 pin) ──────────────────────────── *
 *
 * The OPF/NCX/chapter attribute spelling is URL syntax: href
 * "Chapter%20Two.xhtml" names the ZIP member "Chapter Two.xhtml".
 * Manifest keys used to be stored resolved-but-raw while the link
 * rewriter and stylesheet collector unescaped on their own, so an
 * escaped chapter dropped silently and the three spellings could
 * disagree. resolve_zip_path now decodes once, for every caller.
 *
 * The fixture mixes plain and escaped spelling, an escaped image, and
 * a literal '%' in a member name (href-escaped '%25', surviving the
 * single decode). */

static const char PCT_CONTAINER[] =
  "<?xml version=\"1.0\"?>\n"
  "<container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">\n"
  "  <rootfiles>\n"
  "    <rootfile full-path=\"OEBPS/content.opf\""
  " media-type=\"application/oebps-package+xml\"/>\n"
  "  </rootfiles>\n"
  "</container>\n";

static const char PCT_OPF[] =
  "<?xml version=\"1.0\"?>\n"
  "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\""
  " unique-identifier=\"uid\">\n"
  "  <dc:identifier xmlns:dc=\"http://purl.org/dc/elements/1.1/\""
  " id=\"uid\">pct-uid</dc:identifier>\n"
  "  <manifest>\n"
  "    <item id=\"ch1\" href=\"chapter-one.xhtml\""
  " media-type=\"application/xhtml+xml\"/>\n"
  "    <item id=\"ch2\" href=\"Chapter%20Two.xhtml\""
  " media-type=\"application/xhtml+xml\"/>\n"
  "    <item id=\"imgone\" href=\"img%20one.png\" media-type=\"image/png\"/>\n"
  "    <item id=\"css\" href=\"pct%25off.css\" media-type=\"text/css\"/>\n"
  "    <item id=\"ncx\" href=\"toc.ncx\""
  " media-type=\"application/x-dtbncx+xml\"/>\n"
  "  </manifest>\n"
  "  <spine toc=\"ncx\"><itemref idref=\"ch1\"/><itemref idref=\"ch2\"/></spine>\n"
  "</package>\n";

static const char PCT_NCX[] =
  "<?xml version=\"1.0\"?>\n"
  "<ncx xmlns=\"http://www.daisy.org/z3986/2005/ncx/\" version=\"2005-1\">\n"
  "  <navMap>\n"
  "    <navPoint id=\"n1\"><navLabel><text>Two</text></navLabel>"
      "<content src=\"Chapter%20Two.xhtml#target\"/></navPoint>\n"
  "  </navMap>\n"
  "</ncx>\n";

static const char PCT_CH1[] =
  "<html><head>"
  "<link rel=\"stylesheet\" href=\"pct%25off.css\"/>"
  "</head><body>\n"
  "<img src=\"img%20one.png\" alt=\"one\"/>\n"
  "<a href=\"Chapter%20Two.xhtml#target\">to two</a>\n"
  "</body></html>\n";

static const char PCT_CH2[] =
  "<html><body>\n"
  "<h1 id=\"target\">Chapter Two marker</h1>\n"
  "</body></html>\n";

static const char PCT_CSS[] = "p { color: maroon; }\n";

static int
test_epub_percent_urls (void)
{
  g_autoptr (GError) error = NULL;
  g_autofree char *dir = g_dir_make_tmp ("fw-stress-pct-XXXXXX", &error);
  if (!dir) {
    fprintf (stderr, "  FAIL epub-pct: tmp dir: %s\n",
             error ? error->message : "(null)");
    return 1;
  }
  g_autofree char *path = g_build_filename (dir, "pct.epub", NULL);

  struct archive *a = archive_write_new ();
  archive_write_set_format_zip (a);
  gboolean wrote =
    archive_write_open_filename (a, path) == ARCHIVE_OK &&
    zip_add (a, "mimetype", "application/epub+zip") &&
    zip_add (a, "META-INF/container.xml", PCT_CONTAINER) &&
    zip_add (a, "OEBPS/content.opf", PCT_OPF) &&
    zip_add (a, "OEBPS/toc.ncx", PCT_NCX) &&
    zip_add (a, "OEBPS/chapter-one.xhtml", PCT_CH1) &&
    zip_add (a, "OEBPS/Chapter Two.xhtml", PCT_CH2) &&
    zip_add (a, "OEBPS/img one.png", "PNGDATA") &&
    zip_add (a, "OEBPS/pct%off.css", PCT_CSS);
  archive_write_free (a);
  if (!wrote) {
    fprintf (stderr, "  FAIL epub-pct: could not write fixture zip\n");
    return 1;
  }

  int fail = 0;
  FwReflowDocument *doc = fw_reflow_document_new_for_path (path, &error);
  char *html = NULL;
  GHashTable *images = NULL;
  if (!doc ||
      !fw_reflow_document_produce_html (doc, "pct", &html, &images, &error)) {
    fprintf (stderr, "  FAIL epub-pct: open/produce_html: %s\n",
             error ? error->message : "(null)");
    fail = 1;
  } else {
    /* Both chapters emitted: the escaped manifest href resolved to the
     * literal member and chapter two is no longer dropped. */
    fail += pub_check (strstr (html, "id=\"spine-0\"") != NULL,
                       "chapter one missing");
    fail += pub_check (strstr (html, "id=\"spine-1\"") != NULL,
                       "escaped-href chapter two dropped");
    fail += pub_check (strstr (html, "Chapter Two marker") != NULL,
                       "chapter two content missing");

    /* The inline link and the NCX target both reach chapter two's
     * DOM anchor. */
    fail += pub_check (strstr (html, "href=\"#s1-target\"") != NULL,
                       "escaped cross-file fragment not rewritten");
    GListModel *toc = fw_reflow_document_get_toc (doc);
    if (toc && g_list_model_get_n_items (toc) == 1) {
      FwReflowTocItem *i0 = g_list_model_get_item (toc, 0);
      fail += pub_check (
        g_strcmp0 (fw_reflow_toc_item_get_anchor_id (i0),
                   "s1-target") == 0,
        "escaped NCX target not translated");
      g_object_unref (i0);
    } else {
      fail += pub_check (FALSE, "TOC missing or wrong size");
    }

    /* Escaped image source resolved to the manifest id. */
    if (pub_check (images && g_hash_table_size (images) == 1,
                   "escaped image not mapped to its manifest id") == 0) {
      GList *keys = g_hash_table_get_keys (images);
      fail += pub_check (
        g_strcmp0 (keys->data, "imgone") == 0,
        "wrong image id in the image table");
      g_list_free (keys);
    } else {
      fail += 1;
    }

    /* Literal '%' member: the href-escaped '%25' survives the single
     * decode and the stylesheet is served by its decoded path. */
    GHashTable *res = fw_reflow_document_get_resources (doc);
    GBytes *css = res ? g_hash_table_lookup (res, "OEBPS/pct%off.css")
                      : NULL;
    fail += pub_check (css != NULL,
                       "literal-percent stylesheet missing from resources");
    /* The stitched <link> URI-encodes the path: the literal '%' of the
     * member name re-encodes to '%25' in the /res/ URI. */
    fail += pub_check (
      count_occurrences (html, "res/OEBPS/pct%25off.css") == 1,
      "literal-percent stylesheet link missing or not deduped");
  }
  g_free (html);
  if (images) g_hash_table_unref (images);
  if (doc) g_object_unref (doc);
  if (fail > 0)
    fprintf (stderr, "  epub percent-URLs (synthetic): FAIL\n");
  else
    printf ("  epub percent-URLs (synthetic): ok\n");
  (void) g_unlink (path);
  (void) g_rmdir (dir);
  return fail;
}

/* ── Format routing (#51 pin) ─────────────────────────────────────── *
 *
 * One format table (fw-format.h) owns suffix classification and the
 * per-pipeline capabilities. Pinned here: the auditor's characterization
 * set (.PDF, .fb2.zip, .FB2.ZIP, .markdown, .azw, .prc, .oxps, unknown)
 * through the classifier, the chooser unions, and real opens through
 * the existing entry points (case-insensitive suffixes included). */

static int
test_format_routing (void)
{
  int fail = 0;
  struct {
    const char    *path;
    gboolean       reflow;
    FwFixedBackend fixed;
  } cases[] = {
    { "/x/doc.PDF",      FALSE, FW_FIXED_MUPDF_PDF         },
    { "/x/doc.pdf",      FALSE, FW_FIXED_MUPDF_PDF         },
    { "/x/doc.fb2.zip",  TRUE,  FW_FIXED_NONE              },
    { "/x/doc.FB2.ZIP",  TRUE,  FW_FIXED_NONE              },
    { "/x/doc.fb2",      TRUE,  FW_FIXED_MUPDF_REFLOWABLE  },
    { "/x/doc.markdown", TRUE,  FW_FIXED_NONE              },
    { "/x/doc.azw",      TRUE,  FW_FIXED_MUPDF_REFLOWABLE  },
    { "/x/doc.prc",      TRUE,  FW_FIXED_MUPDF_REFLOWABLE  },
    { "/x/doc.oxps",     FALSE, FW_FIXED_MUPDF_XPS         },
    { "/x/doc.djv",      FALSE, FW_FIXED_DJVU              },
  };
  for (gsize i = 0; i < G_N_ELEMENTS (cases); i++) {
    const FwFormatInfo *fmt = fw_format_classify (cases[i].path);
    if (!fmt) {
      fprintf (stderr, "  FAIL format-routing: %s not classified\n",
               cases[i].path);
      fail++;
      continue;
    }
    gboolean reflow_ok =
      cases[i].reflow ? fmt->reflow != FW_REFLOW_NONE
                      : fmt->reflow == FW_REFLOW_NONE;
    if (!reflow_ok || fmt->fixed != cases[i].fixed) {
      fprintf (stderr, "  FAIL format-routing: %s classified"
               " reflow=%d fixed=%d\n",
               cases[i].path, (int) fmt->reflow, (int) fmt->fixed);
      fail++;
    }
  }
  fail += pub_check (fw_format_classify ("/x/doc.xyz") == NULL,
                     "unknown suffix classified");
  fail += pub_check (fw_format_is_reflow ("/x/DOC.MD"),
                     "uppercase .md not reflow-capable");

  /* Chooser unions: every pattern present exactly once, mimes deduped. */
  guint pdf_patterns_seen = 0, pdf_mimes_seen = 0, pattern_count = 0;
  for (const char *const *p = fw_format_all_patterns (); *p; p++) {
    pattern_count++;
    if (g_str_equal (*p, "*.pdf"))
      pdf_patterns_seen++;
  }
  for (const char *const *m = fw_format_all_mimes (); *m; m++)
    if (g_str_equal (*m, "application/pdf"))
      pdf_mimes_seen++;
  fail += pub_check (pdf_patterns_seen == 1, "*.pdf duplicated in patterns");
  fail += pub_check (pdf_mimes_seen == 1, "pdf mime duplicated");
  fail += pub_check (pattern_count == 19, "pattern union size changed");

  /* Real opens through the existing entry points. */
  g_autoptr (GError) error = NULL;
  g_autofree char *dir = g_dir_make_tmp ("fw-stress-routing-XXXXXX", &error);
  if (!dir) {
    fprintf (stderr, "  FAIL format-routing: tmp dir\n");
    return 1;
  }

  g_autofree char *pdf_up = g_build_filename (dir, "FIXTURE.PDF", NULL);
  write_minimal_pdf (pdf_up, 1);
  FwDocument *doc = fw_document_new_for_path (pdf_up, &error);
  if (pub_check (doc != NULL, "uppercase .PDF refused by the fixed factory"))
    fail++;
  else {
    fail += pub_check (fw_document_get_page_count (doc) == 1,
                       "uppercase .PDF page count wrong");
    g_object_unref (doc);
  }
  g_unlink (pdf_up);

  g_autofree char *md_up = g_build_filename (dir, "notes.MARKDOWN", NULL);
  g_assert_true (g_file_set_contents (
    md_up, "# Heading\n\nRouting body text.\n", -1, NULL));
  FwReflowDocument *rdoc =
    fw_reflow_document_new_for_path (md_up, &error);
  if (pub_check (rdoc != NULL,
                 "uppercase .MARKDOWN refused by the reflow factory"))
    fail++;
  else {
    char *html = NULL;
    GHashTable *images = NULL;
    if (fw_reflow_document_produce_html (rdoc, "rout", &html, &images,
                                         &error)) {
      fail += pub_check (strstr (html, "Routing body text.") != NULL,
                         "uppercase .MARKDOWN body missing");
      g_free (html);
      if (images) g_hash_table_unref (images);
    } else {
      fprintf (stderr, "  FAIL format-routing: produce_html: %s\n",
               error ? error->message : "(null)");
      fail++;
    }
    g_object_unref (rdoc);
  }
  g_unlink (md_up);

  g_autofree char *unknown = g_build_filename (dir, "x.xyz", NULL);
  g_assert_true (g_file_set_contents (unknown, "junk", -1, NULL));
  error = NULL;
  doc = fw_document_new_for_path (unknown, &error);
  fail += pub_check (doc == NULL, "unknown suffix opened");
  fail += pub_check (error && strstr (error->message,
                                      "Unsupported file type: .xyz"),
                     "unknown-suffix diagnostic changed");
  g_clear_error (&error);
  g_unlink (unknown);
  g_rmdir (dir);

  if (fail > 0)
    fprintf (stderr, "  format-routing (synthetic): FAIL\n");
  else
    printf ("  format-routing (synthetic): ok\n");
  return fail;
}

/* ── Synthetic MOBI (corpus-free; #76) ───────────────────────────── *
 *
 * CI has zero coverage for the MOBI reflow backend: the .mobi samples
 * live only in the gitignored corpus. This section hand-builds a
 * minimal valid KF7 MOBI (PalmDB header, record 0 with PalmDOC + MOBI
 * headers, one text record carrying filepos-marked chapter headings)
 * and drives the whole pipeline: factory open, produce_html,
 * get_metadata, and get_toc. The byte layout mirrors the proven
 * synthetic shapes in regress-final-audit.c. */

static void
mobi_synth_be16 (GString *s, guint v)
{
  g_string_append_printf (s, "%c%c",
    (char) ((v >> 8) & 0xff), (char) (v & 0xff));
}

static void
mobi_synth_be32 (GString *s, guint32 v)
{
  g_string_append_printf (s, "%c%c%c%c",
    (char) ((v >> 24) & 0xff), (char) ((v >> 16) & 0xff),
    (char) ((v >> 8) & 0xff), (char) (v & 0xff));
}

static char *
write_mobi_synth (const char *dir, const char *filename)
{
  /* Text record: filepos anchors point INTO this record's bytes
     (KF7 TOC convention), so the offsets match the markup. */
  const char *body =
    "<html><body>"
    "<h2 filepos=12>Chapter One</h2>"
    "<p>Synthetic reader body text.</p>"
    "<h2 filepos=77>Chapter Two</h2>"
    "<p>More synthetic text.</p>"
    "</body>"
    /* KF7 TOC entries come from <guide><reference type="toc">, not
       the headings. */
    "<guide>"
    "<reference type=\"toc\" filepos=12 title=\"Chapter One\"/>"
    "<reference type=\"toc\" filepos=77 title=\"Chapter Two\"/>"
    "</guide></html>";
  gsize body_len = strlen (body);

  /* Record 0: PalmDOC header + MOBI header (the minimal subset the
     parser reads; header length 24 covers the fields up to KF7). */
  GString *r0 = g_string_new (NULL);
  mobi_synth_be16 (r0, 1);         /* compression: none */
  mobi_synth_be16 (r0, 0);         /* unused */
  mobi_synth_be32 (r0, body_len);  /* text length */
  mobi_synth_be16 (r0, 1);         /* text record count */
  mobi_synth_be16 (r0, 4096);      /* record size */
  mobi_synth_be16 (r0, 0);         /* encryption: none */
  mobi_synth_be16 (r0, 0);         /* unknown; PalmDOC header ends */
  g_string_append_len (r0, "MOBI", 4);
  mobi_synth_be32 (r0, 24);        /* MOBI header length */
  mobi_synth_be32 (r0, 2);         /* type: book */
  mobi_synth_be32 (r0, 65001);     /* encoding: UTF-8 */
  mobi_synth_be32 (r0, 7);         /* unique-id */
  mobi_synth_be32 (r0, 6);         /* file version: KF7 */
  g_assert_cmpuint (r0->len, ==, 40);

  GString *f = g_string_new (NULL);
  g_string_append_len (f, "Synthetic MOBI", 15);  /* name area, NUL-padded */
  while (f->len < 60)
    g_string_append_c (f, '\0');
  g_string_append_len (f, "BOOKMOBI", 8);
  mobi_synth_be32 (f, 0);            /* created/modified (compact, unused) */
  mobi_synth_be32 (f, 0);            /* backup/appinfo (compact, unused) */
  mobi_synth_be16 (f, 2);            /* record count */
  /* Record list: two entries of (offset u32, attr u8 + unique-id u24). */
  mobi_synth_be32 (f, 94);           /* record 0 offset */
  mobi_synth_be32 (f, 0x000001);     /* attr 0 + uid 1 */
  mobi_synth_be32 (f, 94 + r0->len); /* record 1 offset */
  mobi_synth_be32 (f, 0x000002);     /* attr 0 + uid 2 */
  g_assert_cmpuint (f->len, ==, 94);
  g_string_append_len (f, r0->str, r0->len);
  g_string_append_len (f, body, body_len);

  g_autofree char *path = g_build_filename (dir, filename, NULL);
  g_assert_true (g_file_set_contents (path, f->str, f->len, NULL));
  g_string_free (r0, TRUE);
  g_string_free (f, TRUE);
  return g_steal_pointer (&path);
}

static int
test_mobi_synth (void)
{
  int fail = 0;
  g_autofree char *dir = g_dir_make_tmp ("fw-stress-mobi-XXXXXX", NULL);
  if (!dir) {
    fprintf (stderr, "  FAIL mobi-synth: tmp dir\n");
    return 1;
  }
  g_autofree char *path = write_mobi_synth (dir, "synthetic.mobi");

  g_autoptr (GError) error = NULL;
  FwReflowDocument *doc =
    fw_reflow_document_new_for_path (path, &error);
  if (pub_check (doc != NULL, "synthetic MOBI refused by the factory")) {
    fail++;
    g_unlink (path);
    g_rmdir (dir);
    return fail;
  }

  char *html = NULL;
  GHashTable *images = NULL;
  if (!fw_reflow_document_produce_html (doc, "synth", &html, &images,
                                        &error)) {
    fprintf (stderr, "  FAIL mobi-synth: produce_html: %s\n",
             error ? error->message : "(null)");
    fail++;
  } else {
    fail += pub_check (strstr (html, "Synthetic reader body text.") != NULL,
                       "synthetic MOBI body missing from produce_html");
    /* The filepos TOC markers must be injected so anchor jumps work. */
    fail += pub_check (strstr (html, "filepos_") != NULL,
                       "filepos markers not injected");
    g_free (html);
    if (images) g_hash_table_unref (images);
  }

  GHashTable *meta = fw_reflow_document_get_metadata (doc);
  fail += pub_check (meta != NULL && g_hash_table_lookup (meta, "title"),
                     "synthetic MOBI metadata missing title");
  fail += pub_check (meta != NULL &&
                     g_strcmp0 (g_hash_table_lookup (meta, "format"),
                                "Mobipocket (KF7)") == 0,
                     "synthetic MOBI format row wrong");

  GListModel *toc = fw_reflow_document_get_toc (doc);
  fail += pub_check (toc != NULL &&
                     g_list_model_get_n_items (toc) == 2,
                     "synthetic MOBI filepos TOC should hold two chapters");

  g_object_unref (doc);
  g_unlink (path);
  g_rmdir (dir);
  if (fail > 0)
    fprintf (stderr, "  mobi-synth (synthetic): FAIL\n");
  else
    printf ("  mobi-synth (synthetic): ok\n");
  return fail;
}


/* ── #68/#84 pins (synthetic, corpus-free) ────────────────────────── *
 *
 * The shell helper's id="fw-reading-css" in every backend, the
 * bytes_to_utf8 embedded-NUL contract, and the content-sniffing
 * fallback's accept/refuse edges. */

static int
test_shell_utf8_sniff_pins (void)
{
  int fail = 0;
  g_autoptr (GError) error = NULL;
  g_autofree char *dir = g_dir_make_tmp ("fw-stress-pins-XXXXXX", &error);
  if (!dir) {
    fprintf (stderr, "  FAIL pins: tmp dir\n");
    return 1;
  }

  /* (a) reading-css id: TXT and Markdown emit it (FB2 and EPUB are
   * pinned in their own sections). */
  struct { const char *name, *body; } shell_docs[] = {
    { "a.txt", "Pin prose body.\n" },
    { "b.md", "# Pin heading\n\nPin prose body.\n" },
  };
  for (gsize i = 0; i < G_N_ELEMENTS (shell_docs); i++) {
    g_autofree char *p = g_build_filename (dir, shell_docs[i].name, NULL);
    g_assert_true (g_file_set_contents (p, shell_docs[i].body, -1, NULL));
    FwReflowDocument *doc = fw_reflow_document_new_for_path (p, &error);
    char *html = NULL;
    GHashTable *images = NULL;
    if (!doc || !fw_reflow_document_produce_html (doc, "pins", &html,
                                                  &images, &error)) {
      fprintf (stderr, "  FAIL pins: %s produce_html: %s\n",
               shell_docs[i].name, error ? error->message : "(null)");
      fail++;
      g_clear_error (&error);
    } else {
      fail += pub_check (strstr (html, "<style id=\"fw-reading-css\">") != NULL,
                         "reading-css id missing (shell_docs)");
      fail += pub_check (strstr (html, "Pin prose body.") != NULL,
                         "body lost (shell_docs)");
      g_free (html);
      if (images) g_hash_table_unref (images);
      g_object_unref (doc);
    }
    g_unlink (p);
  }

  /* (b) bytes_to_utf8 embedded-NUL contract (#68). */
  {
    /* Valid UTF-8 with an interior NUL: must stay UTF-8, NUL gone,
     * nothing truncated. */
    const char *in = "caf\xc3\xa9\0" "after";  /* 11 bytes */
    g_autofree char *out = fw_reflow_bytes_to_utf8 (in, 11);
    fail += pub_check (g_strcmp0 (out, "caf\xc3\xa9" "after") == 0,
                       "utf8+NUL mojibaked or truncated");
  }
  {
    const char *in = "a\0b";
    g_autofree char *out = fw_reflow_bytes_to_utf8 (in, 3);
    fail += pub_check (g_strcmp0 (out, "ab") == 0,
                       "plain NUL strip wrong");
  }
  {
    /* Latin-1 input whose converted form embeds a NUL: the strip must
     * run over bytes_written, not strlen. */
    const char in[] = "x\0y";
    g_autofree char *out = fw_reflow_bytes_to_utf8 (in, 3);
    fail += pub_check (g_strcmp0 (out, "xy") == 0,
                       "latin1+NUL truncated at the NUL");
  }

  /* (c) content-sniffing fallback (#84): suffix files keep exact
   * routing; extensionless supported files sniff through; generic
   * content stays refused. */
  {
    /* Extensionless PDF (real magic). */
    g_autofree char *pdf = g_build_filename (dir, "synth-pdf", NULL);
    write_minimal_pdf (pdf, 1);
    g_clear_error (&error);
    FwDocument *doc = fw_document_new_for_path (pdf, &error);
    if (!doc)
      fprintf (stderr, "  sniff DEBUG: extensionless PDF error: %s\n",
               error ? error->message : "(null)");
    fail += pub_check (doc != NULL,
                       "extensionless PDF refused (sniff fallback)");
    if (doc) {
      fail += pub_check (fw_document_get_page_count (doc) == 1,
                         "extensionless PDF wrong page count");
      g_object_unref (doc);
    }
    g_unlink (pdf);

    /* Extensionless TXT: text/plain is EXCLUDED from sniffing, so an
     * extensionless text file stays unrecognized (Option A). */
    g_autofree char *txt = g_build_filename (dir, "notes", NULL);
    g_assert_true (g_file_set_contents (txt, "plain text", -1, NULL));
    FwDocument *tdoc = fw_document_new_for_path (txt, &error);
    fail += pub_check (tdoc == NULL,
                       "extensionless text/plain opened (must be excluded)");
    g_clear_error (&error);
    g_unlink (txt);

    /* Junk binary: nothing sniffs. */
    g_autofree char *junk = g_build_filename (dir, "blob", NULL);
    g_assert_true (g_file_set_contents (junk, "\x7f" "ELF-junk-not-really", 20, NULL));
    FwDocument *jdoc = fw_document_new_for_path (junk, &error);
    fail += pub_check (jdoc == NULL, "junk binary sniffed as something");
    g_clear_error (&error);
    g_unlink (junk);
  }

  (void) g_rmdir (dir);
  if (fail > 0)
    fprintf (stderr, "  shell/utf8/sniff pins (synthetic): FAIL\n");
  else
    printf ("  shell/utf8/sniff pins (synthetic): ok\n");
  return fail;
}

int
main (int argc, char **argv)
{
  (void) argc; (void) argv;

  g_autofree char *root = fw_test_corpus_root ();
  printf ("stress-reflow: root=%s\n", root);

  int failures = 0;
  int processed = 0;
  for (int i = 0; i < N_SAMPLES; i++) {
    failures += test_one (root, &SAMPLES[i]);
    processed++;
  }

  failures += test_scrub ();
  failures += test_scrub_xml_nodes ();
  processed++;

  failures += test_uri_policy ();
  processed++;

  failures += test_txt_formats ();
  processed++;

  failures += test_fb2_document ();
  processed++;

  failures += test_fb2_zip ();
  processed++;

  failures += test_reflow_negatives ();
  processed++;

  failures += test_md_scrub ();
  processed++;

  failures += test_epub_caps ();
  processed++;

  failures += test_publisher_css ();
  processed++;

  failures += test_epub_percent_urls ();
  processed++;

  failures += test_format_routing ();
  processed++;

  failures += test_mobi_synth ();
  processed++;

  failures += test_shell_utf8_sniff_pins ();
  processed++;

  printf ("done: processed=%d failures=%d\n", processed, failures);
  if (failures > 0) {
    fprintf (stderr, "FAIL: %d reflow check(s) failed.\n", failures);
    return 1;
  }
  printf ("PASS: stress-reflow completed.\n");
  return 0;
}
