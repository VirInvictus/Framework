/* fw-toc-filter.c — Shared TOC filter predicate (see fw-toc-filter.h)
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "fw-toc-filter.h"

gboolean
fw_toc_filter_title_matches (const char *title, const char *text)
{
  if (!title || !*title || !text || !*text)
    return FALSE;
  g_autofree char *low_t = g_utf8_casefold (title, -1);
  g_autofree char *low_q = g_utf8_casefold (text, -1);
  return strstr (low_t, low_q) != NULL;
}
