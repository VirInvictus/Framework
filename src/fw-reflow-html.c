/* fw-reflow-html.c — Shared HTML-emit helpers for the WebView path.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "fw-reflow-html.h"

#include <libxml/HTMLtree.h>

/* The :root custom properties are the typography/theme knobs. These
 * defaults (serif body, light theme) render a sane book on first paint;
 * the window overrides them live from GSettings via
 * fw_webview_set_reading_style (font, size, line-height, theme colors). */
static const char READING_CSS[] =
  ":root {"
  "  --fg: #1a1a1a; --bg: #fdfdfb; --link: #1a5fb4;"
  "  --body-font: 'Crimson Pro', Georgia, 'Times New Roman', serif;"
  "  --mono-font: ui-monospace, monospace;"
  "  --font-size: 13pt; --line-height: 1.55; --measure: 38em;"
  "}"
  /* !important on the sovereignty rules: with publisher CSS honoured
   * (EPUB, v0.79) the user's theme colors, chosen typography, and the
   * reading column must still win over book-level body/html styling.
   * Publisher rules keep everything more specific (headings, tables,
   * drop caps); these guard only the reading surface itself. */
  "html { background: var(--bg) !important; color: var(--fg) !important; }"
  "body { max-width: var(--measure) !important;"
  "       margin: 1.5em auto !important; padding: 0 1.5em !important;"
  "       background: var(--bg) !important; color: var(--fg) !important;"
  "       font-family: var(--body-font) !important;"
  "       font-size: var(--font-size) !important;"
  "       line-height: var(--line-height) !important; }"
  "a { color: var(--link) !important; }"
  "section[data-spine] { margin: 0 0 2em 0; }"
  "section.cover { display: flex; align-items: center; justify-content: center;"
                  "min-height: 100vh; margin: 0; padding: 0; max-width: none; }"
  "section.cover img { max-width: 100%; max-height: 96vh; height: auto; "
                      "object-fit: contain; }"
  "h1, h2, h3 { line-height: 1.2; }"
  "img { max-width: 100%; height: auto; }"
  "hr { border: none; border-top: 1px solid color-mix(in srgb, currentColor 25%, transparent);"
  "     margin: 1.6em auto; width: 40%; }"
  /* Code: a subtle theme-adaptive tint (color-mix off currentColor keeps
   * it readable in every theme). Inline code hugs the text; fenced
   * blocks scroll horizontally rather than forcing the column wide. */
  "code, pre { font-family: var(--mono-font); }"
  "code { background: color-mix(in srgb, currentColor 8%, transparent);"
  "       padding: 0.1em 0.3em; border-radius: 4px; font-size: 0.9em; }"
  "pre { background: color-mix(in srgb, currentColor 6%, transparent);"
  "      padding: 0.8em 1em; border-radius: 6px; overflow-x: auto;"
  "      line-height: 1.45; }"
  "pre code { background: none; padding: 0; border-radius: 0; font-size: 0.88em; }"
  /* GFM tables: collapsed borders, padded cells, a faint header fill. */
  "table { border-collapse: collapse; margin: 1em 0; width: 100%; }"
  "th, td { border: 1px solid color-mix(in srgb, currentColor 22%, transparent);"
  "         padding: 0.4em 0.7em; }"
  "th { background: color-mix(in srgb, currentColor 8%, transparent);"
  "     text-align: left; }"
  /* GFM task lists: drop the bullet, align the checkbox. */
  "li.task-list-item { list-style: none; margin-left: -1.3em; }"
  "li.task-list-item input { margin-right: 0.5em; }"
  "blockquote { border-left: 3px solid currentColor; "
              "padding-left: 1em; opacity: 0.85; "
              "margin: 1em 0 1em 1em; }";

const char *
fw_reflow_reading_css (void)
{
  return READING_CSS;
}

void
fw_reflow_html_open_shell (GString *out, const char *lang,
                           const char *title, const char *extra_head)
{
  g_string_append (out, "<!DOCTYPE html>\n<html");
  if (lang && *lang) {
    /* Untrusted document data interpolated into an attribute: escape
     * it, or `en"><script>…` in a dc:language breaks out of <html>. */
    g_autofree char *esc = g_markup_escape_text (lang, -1);
    g_string_append_printf (out, " lang=\"%s\"", esc);
  }
  g_string_append (out, "><head><meta charset=\"utf-8\">");
  if (title && *title) {
    g_autofree char *e = g_markup_escape_text (title, -1);
    g_string_append_printf (out, "<title>%s</title>", e);
  }
  /* Publisher markup first, reading stylesheet last: the cascade is
   * the point of the shell (the reading rules carry the !important
   * sovereignty block and must always win). */
  if (extra_head && *extra_head)
    g_string_append (out, extra_head);
  /* The id is load-bearing (#68): the publisher-styles toggle keeps
   * only id="fw-reading-css" alive, so a bare <style> would strip all
   * reading typography and theming the moment a user disables
   * publisher styles. */
  g_string_append (out, "<style id=\"fw-reading-css\">");
  g_string_append (out, fw_reflow_reading_css ());
  g_string_append (out, "</style></head><body>");
}

void
fw_reflow_html_close_shell (GString *out)
{
  g_string_append (out, "</body></html>");
}

void
fw_reflow_html_dump_children (xmlDocPtr doc, xmlNodePtr parent, GString *out)
{
  xmlBufferPtr buf = xmlBufferCreate ();
  for (xmlNodePtr c = parent->children; c; c = c->next) {
    xmlBufferEmpty (buf);
    htmlNodeDump (buf, doc, c);
    g_string_append (out, (const char *) xmlBufferContent (buf));
  }
  xmlBufferFree (buf);
}

/* Depth-first text append shared by fw_reflow_xml_collect_text. */
static void
xml_node_collect_text_into (GString *out, xmlNodePtr n)
{
  for (xmlNodePtr c = n; c; c = c->next) {
    if (c->type == XML_TEXT_NODE && c->content)
      g_string_append (out, (const char *) c->content);
    else if (c->type == XML_ELEMENT_NODE)
      xml_node_collect_text_into (out, c->children);
  }
}

char *
fw_reflow_xml_collect_text (xmlNodePtr node)
{
  /* Recursive append, then squash whitespace runs to single spaces and
   * trim (shared EPUB nav / MOBI TOC label shape). */
  GString *raw = g_string_new (NULL);
  xml_node_collect_text_into (raw, node);
  GString *sq = g_string_new (NULL);
  gboolean prev_ws = TRUE;
  for (gsize i = 0; i < raw->len; i++) {
    char ch = raw->str[i];
    if (g_ascii_isspace (ch)) {
      if (!prev_ws) g_string_append_c (sq, ' ');
      prev_ws = TRUE;
    } else {
      g_string_append_c (sq, ch);
      prev_ws = FALSE;
    }
  }
  g_string_free (raw, TRUE);
  /* Trim the trailing single space the squash leaves (and any leading
   * one is already impossible: prev_ws starts TRUE). */
  while (sq->len > 0 && sq->str[sq->len - 1] == ' ')
    g_string_truncate (sq, sq->len - 1);
  return g_string_free (sq, FALSE);
}

xmlNodePtr
fw_reflow_html_find_body (xmlNodePtr root)
{
  for (xmlNodePtr n = root; n; n = n->next) {
    if (n->type == XML_ELEMENT_NODE &&
        xmlStrcasecmp (n->name, BAD_CAST "body") == 0)
      return n;
    xmlNodePtr deeper = n->children ? fw_reflow_html_find_body (n->children) : NULL;
    if (deeper) return deeper;
  }
  return NULL;
}

/* Elements that can execute or embed active content.  No legitimate
 * ebook needs any of these; the WebView runs with JavaScript enabled
 * (our position-tracking scripts need it), so they must not survive
 * into the stitched document.  <meta>/<base>/<form> carry loads and
 * submits of their own (refresh, href rewriting, action=), body-level
 * <style> can break out into <head> markup, and the SVG SMIL family
 * animates attribute values (href among them) past the attribute
 * scrubber. Drop raw-text noscript and SVG elements that introduce
 * other documents or markup. Supported publisher links are collected
 * separately for the generated head. */
static gboolean
is_active_element (xmlNodePtr node)
{
  static const char *const names[] = {
    "script", "iframe", "object", "embed",
    "meta", "base", "form", "style", "link", "noscript",
    "use", "foreignobject",
    "animate", "set", "animatetransform", "animatemotion", "handler",
  };
  for (gsize i = 0; i < G_N_ELEMENTS (names); i++)
    if (xmlStrcasecmp (node->name, BAD_CAST names[i]) == 0)
      return TRUE;
  return FALSE;
}

/* TRUE when a URL-valued attribute resolves to a script scheme.  HTML's
 * URL parser strips tab / LF / CR anywhere in the input before scheme
 * resolution, so "java\nscript:" executes just like "javascript:" —
 * mirror that here rather than doing a naive prefix compare.  Exported
 * as fw_reflow_url_is_script for backends that emit their own anchors
 * (FB2) instead of going through fw_reflow_html_process. */
gboolean
fw_reflow_url_is_script (const char *value)
{
  const char *p = value;
  while (*p && (guchar) *p <= 0x20)  /* leading whitespace/controls */
    p++;
  char scheme[16];
  gsize n = 0;
  for (; *p; p++) {
    if (*p == '\t' || *p == '\n' || *p == '\r')
      continue;
    if (*p == ':') {
      scheme[n] = '\0';
      return g_ascii_strcasecmp (scheme, "javascript") == 0 ||
             g_ascii_strcasecmp (scheme, "vbscript") == 0;
    }
    if (n >= sizeof scheme - 1)
      return FALSE;                  /* longer than any script scheme */
    if (!g_ascii_isalnum (*p) && *p != '+' && *p != '-' && *p != '.')
      return FALSE;                  /* not a scheme — relative URL etc. */
    scheme[n++] = *p;
  }
  return FALSE;
}

char *
fw_reflow_xml_get_attr_ci (xmlNodePtr node, const char *name)
{
  if (!node || !name)
    return NULL;
  for (xmlAttr *a = node->properties; a; a = a->next) {
    if (g_ascii_strcasecmp ((const char *) a->name, name) != 0)
      continue;
    if (!a->children)
      return NULL;
    xmlChar *joined = xmlNodeListGetString (node->doc, a->children, 1);
    if (!joined)
      return NULL;
    char *out = g_strdup ((const char *) joined);
    xmlFree (joined);
    return out;
  }
  return NULL;
}

/* Copy `in` (len bytes) dropping embedded NUL bytes; returns a
 * NUL-terminated allocation so downstream strlen-based consumers
 * (md_open, txt_open) cannot be truncated by document bytes. */
static char *
strip_embedded_nuls (const char *in, gsize len)
{
  GString *clean = g_string_sized_new (len + 1);
  for (gsize i = 0; i < len; i++)
    if (in[i] != '\0')
      g_string_append_c (clean, in[i]);
  return g_string_free (clean, FALSE);
}

char *
fw_reflow_bytes_to_utf8 (const char *data, gsize len)
{
  /* UTF-8 BOM: strip, then fall through to the normal validate path
   * (bytes after a BOM are not automatically valid UTF-8). */
  if (len >= 3 && (guchar) data[0] == 0xEF &&
      (guchar) data[1] == 0xBB && (guchar) data[2] == 0xBF) {
    data += 3;
    len -= 3;
  } else if (len >= 2 && (guchar) data[0] == 0xFF &&
             (guchar) data[1] == 0xFE) {
    /* UTF-16LE BOM. bytes_written, not strlen: a converted U+0000
       lands as an embedded NUL in the output and strlen would drop
       everything past it (#68). */
    g_autoptr (GError) e = NULL;
    gsize written = 0;
    g_autofree char *out = g_convert (data + 2, len - 2, "UTF-8",
                                      "UTF-16LE", NULL, &written, &e);
    if (out)
      return strip_embedded_nuls (out, written);
  } else if (len >= 2 && (guchar) data[0] == 0xFE &&
             (guchar) data[1] == 0xFF) {
    /* UTF-16BE BOM */
    g_autoptr (GError) e = NULL;
    gsize written = 0;
    g_autofree char *out = g_convert (data + 2, len - 2, "UTF-8",
                                      "UTF-16BE", NULL, &written, &e);
    if (out)
      return strip_embedded_nuls (out, written);
  }

  if (len == 0)
    return g_strdup ("");

  /* Drop embedded NULs BEFORE the validate fast path (#68): a valid
   * UTF-8 file with one stray NUL used to fail the !memchr guard,
   * fall into the Latin-1 converter, and come out mojibaked (every
   * multi-byte sequence read as Latin-1) with the NUL still in place
   * to truncate later strlen() consumers. After the strip, a clean
   * UTF-8 file stays UTF-8. */
  if (memchr (data, '\0', len)) {
    char *clean = strip_embedded_nuls (data, len);
    if (g_utf8_validate_len (clean, strlen (clean), NULL))
      return clean;
    g_free (clean);
    /* Not UTF-8 after all: run the Latin-1 fallback over the raw
     * bytes below. */
  } else if (g_utf8_validate_len (data, len, NULL)) {
    return g_strndup (data, len);
  }

  /* Not (clean) UTF-8: Latin-1 always succeeds on arbitrary bytes.
   * Strip over bytes_written, never strlen: Latin-1 maps NUL source
   * bytes through, and strlen would truncate the strip at the first
   * one (#68). */
  g_autoptr (GError) e = NULL;
  gsize written = 0;
  g_autofree char *out = g_convert (data, len, "UTF-8", "ISO-8859-1",
                                    NULL, &written, &e);
  if (!out)
    return g_strdup ("");
  return strip_embedded_nuls (out, written);
}

gboolean
fw_reflow_uri_is_external (const char *uri)
{
  static const char *const allowed[] = { "http://", "https://", "mailto:" };
  if (!uri)
    return FALSE;
  for (gsize i = 0; i < G_N_ELEMENTS (allowed); i++)
    if (g_ascii_strncasecmp (uri, allowed[i], strlen (allowed[i])) == 0)
      return TRUE;
  return FALSE;
}

gboolean
fw_reflow_css_block_is_safe (const char *text)
{
  if (!text)
    return FALSE;
  gsize n = strlen (text);
  if (n == 0)
    return FALSE;
  for (gsize i = 0; i + 7 <= n; i++)
    if (g_ascii_strncasecmp (text + i, "</style", 7) == 0)
      return FALSE;
  return TRUE;
}

gboolean
fw_reflow_props_has_token (const char *props, const char *token)
{
  if (!props || !token)
    return FALSE;
  gchar **tokens = g_strsplit_set (props, " \t\r\n", 0);
  gboolean hit = FALSE;
  for (gsize i = 0; tokens[i]; i++)
    if (g_ascii_strcasecmp (tokens[i], token) == 0) { hit = TRUE; break; }
  g_strfreev (tokens);
  return hit;
}

static gboolean
is_url_attr (const xmlChar *name)
{
  static const char *const url_attrs[] = {
    "href", "xlink:href", "src", "action", "formaction", "poster", "data",
    "background",
  };
  for (gsize i = 0; i < G_N_ELEMENTS (url_attrs); i++)
    if (g_ascii_strcasecmp ((const char *) name, url_attrs[i]) == 0)
      return TRUE;
  return FALSE;
}

/* Drop inline event handlers (any on* attribute) and script-scheme
 * URLs from one element.  Removal-safe iteration: xmlRemoveProp frees
 * the attr, so the next pointer is saved first. */
static void
scrub_attributes (xmlNodePtr node)
{
  xmlAttr *a = node->properties;
  while (a) {
    xmlAttr *next = a->next;
    gboolean drop = FALSE;
    if (g_ascii_strncasecmp ((const char *) a->name, "on", 2) == 0) {
      drop = TRUE;
    } else if (is_url_attr (a->name)) {
      xmlChar *val = xmlNodeListGetString (node->doc, a->children, 1);
      drop = val && fw_reflow_url_is_script ((const char *) val);
      if (val) xmlFree (val);
    }
    if (drop)
      xmlRemoveProp (a);
    a = next;
  }
}

void
fw_reflow_html_process (xmlNodePtr body, const char *doc_id,
                        FwReflowImgResolver resolver, gpointer user_data)
{
  xmlNodePtr c = body->children;
  while (c) {
    xmlNodePtr next = c->next;
    /* Only text and scrubbed elements belong in the serialized body. */
    if ((c->type != XML_TEXT_NODE && c->type != XML_ELEMENT_NODE) ||
        (c->type == XML_ELEMENT_NODE && is_active_element (c))) {
      xmlUnlinkNode (c);
      xmlFreeNode (c);
    } else if (c->type == XML_ELEMENT_NODE) {
      scrub_attributes (c);
      gboolean is_img = xmlStrcasecmp (c->name, BAD_CAST "img") == 0;
      /* SVG <image href|xlk:href> wraps covers and illustrations in
         many EPUBs (#78); resolve and rewrite it like an <img>. */
      gboolean is_svg_image = xmlStrcasecmp (c->name, BAD_CAST "image") == 0;
      if (is_img || is_svg_image) {
        g_autofree char *id = resolver ? resolver (c, user_data) : NULL;
        if (id) {
          /* URI-escape the id for the framework-img: path (the scheme
             handler unescapes on lookup): raw `#` `?` `%` or spaces in
             a manifest id truncate or reinterpret the URI before the
             handler sees the whole id (#75). The dump re-encodes the
             attribute as markup, so no separate escape is needed. */
          g_autofree char *esc = g_uri_escape_string (id, NULL, FALSE);
          g_autofree char *new_src =
            g_strdup_printf ("framework-img://%s/%s", doc_id, esc);
          if (is_img) {
            xmlSetProp (c, BAD_CAST "src", BAD_CAST new_src);
          } else {
            /* SVG's URL attribute is bare href (SVG2) or namespaced
               xlink:href (SVG 1.1). libxml2's HTML parser keeps an
               undeclared prefix as part of the literal attribute NAME
               ("xlink:href", no namespace), so match the full name:
               "href" or any ":href" suffix. Rewriting by that exact
               name replaces in place; matching only "href" would ADD
               a second attribute and leave the raw URL standing. */
            for (xmlAttr *a = c->properties; a; a = a->next) {
              const char *an = (const char *) a->name;
              gsize an_len = strlen (an);
              gboolean is_href =
                g_ascii_strcasecmp (an, "href") == 0 ||
                (an_len > 5 && g_ascii_strcasecmp (an + an_len - 5,
                                                   ":href") == 0);
              if (is_href) {
                xmlSetNsProp (c, a->ns, a->name, BAD_CAST new_src);
                break;
              }
            }
          }
        }
      }
      fw_reflow_html_process (c, doc_id, resolver, user_data);
    }
    c = next;
  }
}
