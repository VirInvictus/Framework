/* fw-reflow-html.h — Shared helpers for the WebView (produce_html) path.
 *
 * The reading stylesheet and the libxml2 subtree pass (strip active
 * content / stylesheet links, rewrite <img> to the framework-img:
 * scheme) are shared by every reflow backend that stitches HTML for the WebView
 * (EPUB, MOBI/AZW3, FB2, TXT, Markdown). The per-backend difference is
 * only how an <img> maps to an image id, supplied as a resolver callback.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <glib.h>
#include <libxml/tree.h>

G_BEGIN_DECLS

/* The reading stylesheet injected into every stitched document. Defines
 * the :root custom properties (font, size, line-height, measure, theme
 * colors) the window overrides live via fw_webview_set_reading_style. */
const char *fw_reflow_reading_css (void);

/* Locate <body> in a parsed HTML tree, or NULL. */
xmlNodePtr  fw_reflow_html_find_body (xmlNodePtr root);

/* TRUE when a URL resolves to a script scheme (javascript:/vbscript:),
 * tolerating the embedded tab/LF/CR that HTML URL parsing strips. For
 * backends that emit anchors directly instead of going through
 * fw_reflow_html_process. */
gboolean    fw_reflow_url_is_script (const char *value);

/* TRUE when a URI is allowed to leave the viewer (http:, https:, mailto:
 * — case-insensitive, like HTML scheme parsing). The single allowlist
 * behind both viewers' external-link launchers; every other scheme
 * (file:, smb:, custom desktop schemes) stays inert. */
gboolean    fw_reflow_uri_is_external (const char *uri);

/* TRUE when `text` (non-NULL, non-empty) carries no literal "</style"
 * in any letter case. HTML closes elements case-insensitively, so a
 * close sequence inside an emitted <style> block would break out into
 * raw <head> markup; such content can only be hostile or broken, and
 * the publisher-CSS collectors skip the whole block when this returns
 * FALSE. */
gboolean    fw_reflow_css_block_is_safe (const char *text);

/* Resolve an <img> element to an image id (newly-allocated, caller frees
 * via g_free), or NULL to leave the element's src untouched. */
typedef char *(*FwReflowImgResolver) (xmlNodePtr img, gpointer user_data);

/* Walk `body`: drop active-content elements (<script>, <iframe>,
 * <object>, <embed>, <meta>, <base>, <form>, body-level <style>, and
 * SVG SMIL animation: <animate>/<set>/<animateTransform>/<animateMotion>/
 * <handler>) and stylesheet <link>s, remove inline event-handler (on*)
 * attributes and javascript:-scheme URL attributes, and rewrite each
 * <img>'s src to `framework-img://<doc_id>/<id>` where `id` comes from
 * `resolver`. Recurses into the whole subtree. */
void        fw_reflow_html_process (xmlNodePtr           body,
                                    const char          *doc_id,
                                    FwReflowImgResolver  resolver,
                                    gpointer             user_data);

G_END_DECLS
