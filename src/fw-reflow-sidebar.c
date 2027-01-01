/* fw-reflow-sidebar.c
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "fw-reflow-sidebar.h"
#include "fw-toc-filter.h"

struct _FwReflowSidebar {
  GtkWidget          parent_instance;
  GtkWidget         *placeholder; /* "No table of contents" label */
  GtkSearchBar      *filter_bar;
  GtkSearchEntry    *filter_entry;
  GListStore        *source_store;  /* pristine copy of the doc's TOC */
  GListStore        *store;       /* visible (filtered) items; owned by
                                   * the selection via constructor
                                   * transfer — never cleared here */
  GtkScrolledWindow *scroll;
  GtkListView       *list;
  GtkSingleSelection *selection;  /* owned by the list view (transfer) */
};

enum {
  SIG_ANCHOR_REQUESTED,
  SIG_DISMISS_REQUESTED,
  N_SIGNALS,
};
static guint signals[N_SIGNALS];

G_DEFINE_FINAL_TYPE (FwReflowSidebar, fw_reflow_sidebar, GTK_TYPE_WIDGET)

/* ── Factory ──────────────────────────────────────────────────────── */

static void
on_setup (GtkSignalListItemFactory *factory G_GNUC_UNUSED,
          GObject                  *listitem,
          gpointer                  user_data G_GNUC_UNUSED)
{
  GtkLabel *label = GTK_LABEL (gtk_label_new (NULL));
  gtk_label_set_xalign (label, 0.0);
  gtk_label_set_ellipsize (label, PANGO_ELLIPSIZE_END);
  gtk_widget_set_margin_start  (GTK_WIDGET (label), 12);
  gtk_widget_set_margin_end    (GTK_WIDGET (label), 12);
  gtk_widget_set_margin_top    (GTK_WIDGET (label), 6);
  gtk_widget_set_margin_bottom (GTK_WIDGET (label), 6);
  gtk_list_item_set_child (GTK_LIST_ITEM (listitem), GTK_WIDGET (label));
}

static void
on_bind (GtkSignalListItemFactory *factory G_GNUC_UNUSED,
         GObject                  *listitem,
         gpointer                  user_data G_GNUC_UNUSED)
{
  GtkListItem      *item  = GTK_LIST_ITEM (listitem);
  GtkWidget        *child = gtk_list_item_get_child (item);
  FwReflowTocItem  *tocit = FW_REFLOW_TOC_ITEM (gtk_list_item_get_item (item));
  if (!child || !tocit) return;

  gtk_label_set_text (GTK_LABEL (child),
                      fw_reflow_toc_item_get_title (tocit) ?: "");
}

/* ── Live TOC filter (sioyek-inspired outline filter) ─────────────── */

static gboolean
reflow_item_matches (FwReflowTocItem *tocit, const char *text)
{
  if (!text || !*text)
    return TRUE;
  return fw_toc_filter_title_matches (fw_reflow_toc_item_get_title (tocit),
                                      text);
}

/* Filtering rebuilds the visible store from the pristine source copy —
 * no filter list model, so the ownership chain stays trivial (the
 * selection owns the store via constructor transfer and the store's
 * items-changed updates it in place). */
static void
reflow_rebuild_visible (FwReflowSidebar *self)
{
  const char *text =
    gtk_editable_get_text (GTK_EDITABLE (self->filter_entry));

  g_list_store_remove_all (self->store);
  guint n = g_list_model_get_n_items (G_LIST_MODEL (self->source_store));
  for (guint i = 0; i < n; i++) {
    FwReflowTocItem *item = FW_REFLOW_TOC_ITEM (
      g_list_model_get_item (G_LIST_MODEL (self->source_store), i));
    if (reflow_item_matches (item, text))
      g_list_store_append (self->store, item);
    g_object_unref (item);
  }
}

static void
on_filter_entry_changed (GtkSearchEntry *entry G_GNUC_UNUSED,
                         gpointer        user_data)
{
  reflow_rebuild_visible (FW_REFLOW_SIDEBAR (user_data));
}

/* Enter jumps to the top matching chapter. */
static void
on_filter_entry_activate (GtkSearchEntry *entry G_GNUC_UNUSED,
                          gpointer        user_data)
{
  FwReflowSidebar *self = FW_REFLOW_SIDEBAR (user_data);
  const char *text =
    gtk_editable_get_text (GTK_EDITABLE (self->filter_entry));
  guint n = g_list_model_get_n_items (G_LIST_MODEL (self->store));
  for (guint i = 0; i < n; i++) {
    g_autoptr (FwReflowTocItem) tocit =
      g_list_model_get_item (G_LIST_MODEL (self->store), i);
    if (!tocit)
      continue;
    if (reflow_item_matches (tocit, text)) {
      const char *anchor = fw_reflow_toc_item_get_anchor_id (tocit);
      if (anchor && *anchor)
        g_signal_emit (self, signals[SIG_ANCHOR_REQUESTED], 0, anchor);
      return;
    }
  }
}

/* Escape clears the filter when there is one to clear; on an
 * already-empty filter it asks the window to dismiss the sidebar
 * (the window connects "dismiss-requested") instead of relying on a
 * second Escape reaching the window keymap. */
static gboolean
on_filter_entry_stop (GtkSearchEntry *entry G_GNUC_UNUSED,
                      gpointer        user_data)
{
  FwReflowSidebar *self = FW_REFLOW_SIDEBAR (user_data);
  const char *text =
    gtk_editable_get_text (GTK_EDITABLE (self->filter_entry));
  if (text && *text) {
    gtk_editable_set_text (GTK_EDITABLE (self->filter_entry), "");
    /* GtkSearchBar's own stop-search handler closed the bar; Escape
       here means "clear the filter". Reopen it to keep the F9
       contract. */
    gtk_search_bar_set_search_mode (self->filter_bar, TRUE);
  } else {
    g_signal_emit (self, signals[SIG_DISMISS_REQUESTED], 0);
  }
  return FALSE;
}

/* ── Activation → signal ──────────────────────────────────────────── */

static void
on_activate (GtkListView *list,
             guint        position,
             gpointer     user_data)
{
  FwReflowSidebar *self = FW_REFLOW_SIDEBAR (user_data);
  if (!self->store)
    return;
  g_autoptr (FwReflowTocItem) tocit =
    g_list_model_get_item (G_LIST_MODEL (self->store), position);
  if (!tocit)
    return;
  const char *anchor = fw_reflow_toc_item_get_anchor_id (tocit);
  if (anchor && *anchor)
    g_signal_emit (self, signals[SIG_ANCHOR_REQUESTED], 0, anchor);
  (void) list;
}

/* ── Public API ───────────────────────────────────────────────────── */

void
fw_reflow_sidebar_set_toc (FwReflowSidebar *self, GListModel *toc_model)
{
  g_return_if_fail (FW_IS_REFLOW_SIDEBAR (self));

  /* Copy the items into our owned pristine store; the visible store is
     rebuilt from it. The caller's model stays untouched. */
  g_list_store_remove_all (self->source_store);
  if (toc_model) {
    guint count = g_list_model_get_n_items (toc_model);
    for (guint i = 0; i < count; i++) {
      FwReflowTocItem *item = FW_REFLOW_TOC_ITEM (
        g_list_model_get_item (toc_model, i));
      g_list_store_append (self->source_store, item);
      g_object_unref (item);
    }
  }

  /* Hide the filter entry for TOC-less documents (TXT has none).  The
     bar must match: an entry inside a closed GtkSearchBar stays
     unmapped however visible it is (#42). The list swaps to the
     "No table of contents" placeholder, matching FwSidebar and spec
     §3.2 (#77). */
  guint n = g_list_model_get_n_items (G_LIST_MODEL (self->source_store));
  gtk_search_bar_set_search_mode (self->filter_bar, n > 0);
  gtk_widget_set_visible (GTK_WIDGET (self->filter_entry), n > 0);
  gtk_widget_set_visible (GTK_WIDGET (self->scroll), n > 0);
  gtk_widget_set_visible (GTK_WIDGET (self->placeholder), n == 0);

  /* A new TOC invalidates the old filter text and selection. */
  gtk_editable_set_text (GTK_EDITABLE (self->filter_entry), "");
  reflow_rebuild_visible (self);
  gtk_single_selection_set_selected (self->selection,
                                     GTK_INVALID_LIST_POSITION);
}

/* ── GObject lifecycle ────────────────────────────────────────────── */

static void
fw_reflow_sidebar_dispose (GObject *object)
{
  FwReflowSidebar *self = FW_REFLOW_SIDEBAR (object);

  GtkWidget *child = gtk_widget_get_first_child (GTK_WIDGET (self));
  while (child) {
    GtkWidget *next = gtk_widget_get_next_sibling (child);
    gtk_widget_unparent (child);
    child = next;
  }
  /* The child walk finalized the content box, the list view, and with
     it the selection — which owned the visible store (constructor
     transfer). Only the struct-owned references remain. */
  self->filter_bar = NULL;
  self->list = NULL;
  self->selection = NULL;
  self->store = NULL;
  g_clear_object (&self->source_store);

  G_OBJECT_CLASS (fw_reflow_sidebar_parent_class)->dispose (object);
}

static void
fw_reflow_sidebar_class_init (FwReflowSidebarClass *klass)
{
  GObjectClass   *object_class = G_OBJECT_CLASS (klass);
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  object_class->dispose = fw_reflow_sidebar_dispose;
  gtk_widget_class_set_layout_manager_type (widget_class,
                                            GTK_TYPE_BOX_LAYOUT);

  signals[SIG_ANCHOR_REQUESTED] =
    g_signal_new ("anchor-requested",
                  G_TYPE_FROM_CLASS (klass),
                  G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, NULL,
                  G_TYPE_NONE, 1, G_TYPE_STRING);
  /* Escape on an already-empty filter asks the window to close the
     sidebar (same contract the fixed sidebar carries). */
  signals[SIG_DISMISS_REQUESTED] =
    g_signal_new ("dismiss-requested",
                  G_TYPE_FROM_CLASS (klass),
                  G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, NULL,
                  G_TYPE_NONE, 0);
}

static void
fw_reflow_sidebar_init (FwReflowSidebar *self)
{
  self->source_store = g_list_store_new (FW_TYPE_REFLOW_TOC_ITEM);
  self->store = g_list_store_new (FW_TYPE_REFLOW_TOC_ITEM);
  /* Ownership: the single selection takes ownership of the store's
     creation reference (constructor transfer) and the list view takes
     ownership of the selection's — neither is cleared in dispose. */
  self->selection = GTK_SINGLE_SELECTION (
    gtk_single_selection_new (G_LIST_MODEL (self->store)));
  gtk_single_selection_set_can_unselect (self->selection, TRUE);
  gtk_single_selection_set_autoselect    (self->selection, FALSE);

  GtkSignalListItemFactory *factory =
    GTK_SIGNAL_LIST_ITEM_FACTORY (gtk_signal_list_item_factory_new ());
  g_signal_connect (factory, "setup", G_CALLBACK (on_setup), NULL);
  g_signal_connect (factory, "bind",  G_CALLBACK (on_bind),  NULL);

  self->list = GTK_LIST_VIEW (gtk_list_view_new (
    GTK_SELECTION_MODEL (self->selection),
    GTK_LIST_ITEM_FACTORY (factory)));
  gtk_list_view_set_show_separators (self->list, FALSE);
  gtk_list_view_set_single_click_activate (self->list, TRUE);
  g_signal_connect (self->list, "activate", G_CALLBACK (on_activate), self);

  self->scroll = GTK_SCROLLED_WINDOW (gtk_scrolled_window_new ());
  gtk_scrolled_window_set_child (self->scroll, GTK_WIDGET (self->list));
  gtk_scrolled_window_set_policy (self->scroll,
                                   GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
  gtk_widget_set_hexpand (GTK_WIDGET (self->scroll), TRUE);
  gtk_widget_set_vexpand (GTK_WIDGET (self->scroll), TRUE);

  self->filter_bar =
    GTK_SEARCH_BAR (gtk_search_bar_new ());
  self->filter_entry =
    GTK_SEARCH_ENTRY (gtk_search_entry_new ());
  gtk_search_bar_set_child (GTK_SEARCH_BAR (self->filter_bar),
                            GTK_WIDGET (self->filter_entry));
  gtk_search_entry_set_placeholder_text (self->filter_entry,
                                         "Filter contents…");
  /* Keys typed anywhere in the sidebar reach the filter, matching the
     fixed-layout sidebar's capture behavior (#42). */
  gtk_search_bar_set_key_capture_widget (self->filter_bar,
                                         GTK_WIDGET (self));
  gtk_widget_set_visible (GTK_WIDGET (self->filter_entry), FALSE);
  g_signal_connect (self->filter_entry, "search-changed",
                    G_CALLBACK (on_filter_entry_changed), self);
  g_signal_connect (self->filter_entry, "activate",
                    G_CALLBACK (on_filter_entry_activate), self);
  g_signal_connect (self->filter_entry, "stop-search",
                    G_CALLBACK (on_filter_entry_stop), self);

  /* Filter bar + scroll + TOC-less placeholder live in a vertical
     box; the box is the one child of this widget (its layout manager
     is a bin layout). */
  self->placeholder = gtk_label_new ("No table of contents");
  gtk_widget_add_css_class (self->placeholder, "dim-label");
  gtk_widget_set_halign (self->placeholder, GTK_ALIGN_CENTER);
  gtk_widget_set_valign (self->placeholder, GTK_ALIGN_CENTER);
  gtk_widget_set_vexpand (self->placeholder, TRUE);
  gtk_widget_set_visible (self->placeholder, FALSE);

  GtkWidget *content = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  gtk_box_append (GTK_BOX (content), GTK_WIDGET (self->filter_bar));
  gtk_box_append (GTK_BOX (content), GTK_WIDGET (self->scroll));
  gtk_box_append (GTK_BOX (content), self->placeholder);
  gtk_widget_set_vexpand (content, TRUE);
  gtk_widget_set_parent (content, GTK_WIDGET (self));
}

FwReflowSidebar *
fw_reflow_sidebar_new (void)
{
  return g_object_new (FW_TYPE_REFLOW_SIDEBAR, NULL);
}
