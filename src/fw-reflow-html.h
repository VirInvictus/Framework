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

/* Open the canonical stitched-document shell through <body>:
 * <!DOCTYPE html>\n<html[ lang="…"]><head><meta charset="utf-8">
 * [<title>…</title>][extra head markup]<style id="fw-reading-css">
 * READING_CSS</style></head><body>. `lang` and `title` (optional,
 * untrusted document data) are HTML-escaped; `extra_head` (optional)
 * is emitted verbatim BEFORE the reading stylesheet, so the publisher
 * CSS → reading CSS cascade order is enforced here and cannot drift
 * per backend. The reading <style> always carries id="fw-reading-css"
 * (#68): fw_webview_set_publisher_styles keeps only that stylesheet
 * alive when publisher styles are off, so a bare <style> would strip
 * every reading typography and theme rule. The caller appends body
 * content and closes with fw_reflow_html_close_shell. */
void        fw_reflow_html_open_shell  (GString    *out,
                                        const char *lang,
                                        const char *title,
                                        const char *extra_head);

/* Close what fw_reflow_html_open_shell opened: "</body></html>". */
void        fw_reflow_html_close_shell (GString    *out);

/* Serialize `parent`'s children into `out` with htmlNodeDump, one
 * buffer reused across the loop. The single body-children emit loop
 * behind the Markdown scrub re-emit and the EPUB / MOBI section
 * stitch (they used to keep three drifting copies). */
void        fw_reflow_html_dump_children (xmlDocPtr  doc,
                                          xmlNodePtr parent,
                                          GString   *out);

/* Concatenate the descendant text of `node`, squashing whitespace
 * runs to single spaces and trimming the ends. The shared TOC-label
 * helper (EPUB nav.xhtml, MOBI HTML TOC — verbatim duplicates).
 * Returns a newly allocated string (possibly empty); caller frees
 * with g_free. */
char       *fw_reflow_xml_collect_text (xmlNodePtr node);

/* Locate <body> in a parsed HTML tree, or NULL. */
xmlNodePtr  fw_reflow_html_find_body (xmlNodePtr root);

/* Read one attribute as an owned GLib string (caller frees with
 * g_free), matching by ASCII case-insensitive name. Entity-safe:
 * attributes containing &amp; / &quot; / numeric refs split into
 * multiple xmlAttr->children nodes in libxml2, and a raw
 * `attr->children->content` read silently truncates at the first
 * entity (or reads NULL) — xmlNodeListGetString joins the whole chain.
 * Returns NULL when the attribute is absent or has no content. */
char       *fw_reflow_xml_get_attr_ci (xmlNodePtr  node,
                                       const char *name);

/* Normalize a freshly-read byte buffer to a NUL-terminated UTF-8
 * string, shared by the text-ish reflow backends (TXT, Markdown).
 * Strips a UTF-8 BOM (then still validates), unwraps UTF-16LE/BE via
 * their BOMs, validates UTF-8, falls back to Latin-1 (never fails on
 * arbitrary bytes), and drops embedded NUL bytes so downstream
 * strlen-based consumers cannot truncate silently. Caller frees with
 * g_free. */
char       *fw_reflow_bytes_to_utf8   (const char *data,
                                       gsize       len);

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

/* TRUE when `token` appears as a whitespace-delimited word in `props`
 * (EPUB 3 property lists and HTML rel="…" token lists; ASCII
 * case-insensitive). Substring matches misfire: "navdoc" contains
 * "nav" (#75). */
gboolean    fw_reflow_props_has_token (const char *props,
                                       const char *token);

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
