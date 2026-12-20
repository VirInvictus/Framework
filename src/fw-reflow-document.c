/* fw-reflow-document.c
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "fw-reflow-document.h"
#include "fw-format.h"
#include "fw-reflow-document-txt.h"
#include "fw-reflow-document-fb2.h"
#include "fw-reflow-document-epub.h"
#include "fw-reflow-document-mobi.h"
#include "fw-reflow-document-md.h"

#include <string.h>

/* ── FwReflowTocItem GObject ──────────────────────────────────────── */

struct _FwReflowTocItem {
  GObject  parent_instance;
  char    *title;
  char    *anchor_id;
};

G_DEFINE_FINAL_TYPE (FwReflowTocItem, fw_reflow_toc_item, G_TYPE_OBJECT)

static void
fw_reflow_toc_item_finalize (GObject *object)
{
  FwReflowTocItem *self = FW_REFLOW_TOC_ITEM (object);
  g_free (self->title);
  g_free (self->anchor_id);
  G_OBJECT_CLASS (fw_reflow_toc_item_parent_class)->finalize (object);
}

static void
fw_reflow_toc_item_class_init (FwReflowTocItemClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = fw_reflow_toc_item_finalize;
}

static void
fw_reflow_toc_item_init (FwReflowTocItem *self)
{
  (void) self;
}

FwReflowTocItem *
fw_reflow_toc_item_new (const char *title, const char *anchor_id)
{
  FwReflowTocItem *self = g_object_new (FW_TYPE_REFLOW_TOC_ITEM, NULL);
  self->title     = title     ? g_strdup (title)     : NULL;
  self->anchor_id = anchor_id ? g_strdup (anchor_id) : NULL;
  return self;
}

const char *
fw_reflow_toc_item_get_title (FwReflowTocItem *self)
{
  return self ? self->title : NULL;
}

const char *
fw_reflow_toc_item_get_anchor_id (FwReflowTocItem *self)
{
  return self ? self->anchor_id : NULL;
}

/* ── FwReflowDocument interface ───────────────────────────────────── */

G_DEFINE_INTERFACE (FwReflowDocument, fw_reflow_document, G_TYPE_OBJECT)

static void
fw_reflow_document_default_init (FwReflowDocumentInterface *iface)
{
  (void) iface;
}

gboolean
fw_reflow_document_open (FwReflowDocument *self, const char *path, GError **error)
{
  g_return_val_if_fail (FW_IS_REFLOW_DOCUMENT (self), FALSE);
  FwReflowDocumentInterface *iface = FW_REFLOW_DOCUMENT_GET_IFACE (self);
  return iface->open ? iface->open (self, path, error) : FALSE;
}




GListModel *
fw_reflow_document_get_toc (FwReflowDocument *self)
{
  g_return_val_if_fail (FW_IS_REFLOW_DOCUMENT (self), NULL);
  FwReflowDocumentInterface *iface = FW_REFLOW_DOCUMENT_GET_IFACE (self);
  return iface->get_toc ? iface->get_toc (self) : NULL;
}


GHashTable *
fw_reflow_document_get_metadata (FwReflowDocument *self)
{
  g_return_val_if_fail (FW_IS_REFLOW_DOCUMENT (self), NULL);
  FwReflowDocumentInterface *iface = FW_REFLOW_DOCUMENT_GET_IFACE (self);
  return iface->get_metadata ? iface->get_metadata (self) : NULL;
}

gboolean
fw_reflow_document_supports_html (FwReflowDocument *self)
{
  g_return_val_if_fail (FW_IS_REFLOW_DOCUMENT (self), FALSE);
  FwReflowDocumentInterface *iface = FW_REFLOW_DOCUMENT_GET_IFACE (self);
  return iface->produce_html != NULL;
}

gboolean
fw_reflow_document_produce_html (FwReflowDocument  *self,
                                 const char        *doc_id,
                                 char             **out_html,
                                 GHashTable       **out_images,
                                 GError           **error)
{
  g_return_val_if_fail (FW_IS_REFLOW_DOCUMENT (self), FALSE);
  g_return_val_if_fail (doc_id != NULL, FALSE);
  g_return_val_if_fail (out_html != NULL, FALSE);

  FwReflowDocumentInterface *iface = FW_REFLOW_DOCUMENT_GET_IFACE (self);
  if (!iface->produce_html) {
    g_set_error (error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                 "reflow backend does not implement produce_html");
    return FALSE;
  }
  return iface->produce_html (self, doc_id, out_html, out_images, error);
}

GHashTable *
fw_reflow_document_get_resources (FwReflowDocument *self)
{
  g_return_val_if_fail (FW_IS_REFLOW_DOCUMENT (self), NULL);
  FwReflowDocumentInterface *iface = FW_REFLOW_DOCUMENT_GET_IFACE (self);
  return iface->get_resources ? iface->get_resources (self) : NULL;
}

gboolean
fw_reflow_path_is_supported (const char *path)
{
  /* One table (fw-format.c) owns every suffix and what each pipeline
   * can do with it; this predicate just reads the reflow column. */
  return fw_format_is_reflow (path);
}

FwReflowDocument *
fw_reflow_document_new_for_path (const char *path, GError **error)
{
  g_return_val_if_fail (path != NULL, NULL);

  const FwFormatInfo *fmt = fw_format_classify (path);
  if (!fmt || fmt->reflow == FW_REFLOW_NONE) {
    g_set_error (error, G_FILE_ERROR, G_FILE_ERROR_INVAL,
                 "No reflow backend for: %s", path);
    return NULL;
  }

  FwReflowDocument *doc = NULL;
  switch (fmt->reflow) {
  case FW_REFLOW_TXT:
    doc = FW_REFLOW_DOCUMENT (fw_reflow_document_txt_new ());
    break;
  case FW_REFLOW_MD:
    doc = FW_REFLOW_DOCUMENT (fw_reflow_document_md_new ());
    break;
  case FW_REFLOW_FB2:
    doc = FW_REFLOW_DOCUMENT (fw_reflow_document_fb2_new ());
    break;
  case FW_REFLOW_EPUB:
    doc = FW_REFLOW_DOCUMENT (fw_reflow_document_epub_new ());
    break;
  case FW_REFLOW_MOBI:
    doc = FW_REFLOW_DOCUMENT (fw_reflow_document_mobi_new ());
    break;
  case FW_REFLOW_NONE:
  default:
    g_assert_not_reached ();
  }

  if (!fw_reflow_document_open (doc, path, error)) {
    g_object_unref (doc);
    return NULL;
  }

  return doc;
}
