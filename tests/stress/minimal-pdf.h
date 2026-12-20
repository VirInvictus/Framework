/* minimal-pdf.h — a valid N-page PDF generator shared by the stress
 * nets (self-test gate, window seams, format routing). Correct xref
 * offsets; one text draw per page so each page renders real content.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <glib.h>
#include <glib/gstdio.h>
#include <string.h>

static void
write_minimal_pdf (const char *path, int pages)
{
  g_assert_cmpint (pages, >=, 1);
  GString *g = g_string_new (NULL);
  GArray *offsets = g_array_new (FALSE, FALSE, sizeof (guint));
  int n = 0;

  g_string_append (g, "%PDF-1.4\n");

  /* Object 1: catalog. Object 2: pages. Objects 3..3+pages: pages.
   * Object 3+pages: font. */
  int kids_first = 3;
  int font_num = 3 + pages;

  guint off;
  char *obj = g_strdup_printf (
    "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");
  off = g->len;
  g_array_append_val (offsets, off);
  g_string_append (g, obj);
  g_free (obj);

  GString *kids = g_string_new (NULL);
  for (int i = 0; i < pages; i++)
    g_string_append_printf (kids, "%s%d 0 R", i ? " " : "", kids_first + i);
  obj = g_strdup_printf (
    "2 0 obj\n<< /Type /Pages /Kids [%s] /Count %d >>\nendobj\n",
    kids->str, pages);
  g_string_free (kids, TRUE);
  off = g->len;
  g_array_append_val (offsets, off);
  g_string_append (g, obj);
  g_free (obj);

  for (int i = 0; i < pages; i++) {
    char *content = g_strdup_printf (
      "BT /F1 24 Tf 72 720 Td (page %d) Tj ET", i + 1);
    obj = g_strdup_printf (
      "%d 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
      "/Contents %d 0 R /Resources << /Font << /F1 %d 0 R >> >> >>\nendobj\n",
      kids_first + i, font_num + 1 + i, font_num);
    off = g->len;
    g_array_append_val (offsets, off);
    g_string_append (g, obj);
    g_free (obj);
    obj = g_strdup_printf (
      "%d 0 obj\n<< /Length %zu >>\nstream\n%s\nendstream\nendobj\n",
      font_num + 1 + i, strlen (content) + 1, content);
    off = g->len;
    g_array_append_val (offsets, off);
    g_string_append (g, obj);
    g_free (obj);
    g_free (content);
  }

  obj = g_strdup_printf (
    "%d 0 obj\n<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>"
    "\nendobj\n", font_num);
  off = g->len;
  g_array_append_val (offsets, off);
  g_string_append (g, obj);
  g_free (obj);

  guint xref_off = g->len;
  int total = n = (int) offsets->len;
  g_string_append_printf (g, "xref\n0 %d\n", total + 1);
  g_string_append (g, "0000000000 65535 f \n");
  for (int i = 0; i < total; i++) {
    guint o = g_array_index (offsets, guint, i);
    g_string_append_printf (g, "%010u 00000 n \n", o);
  }
  g_string_append (g, "trailer\n<< /Size ");
  g_string_append_printf (g, "%d /Root 1 0 R >>\nstartxref\n%u\n%%%%EOF\n",
                          total + 1, xref_off);
  g_array_unref (offsets);

  g_assert_true (g_file_set_contents (path, g->str, -1, NULL));
  g_string_free (g, TRUE);
}
