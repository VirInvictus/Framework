/* fw-window.c — FwWindow: the per-document GtkApplicationWindow
 *
 * Owns everything above the render layer: the header bar and primary
 * menu, the fixed-layout vs WebView open dispatch, the floating TOC,
 * search wiring for both pipelines, zoom/rotation/fit actions, the
 * navigation history stacks, auto-reload monitoring, printing,
 * embedded-file extraction (with its owned-ref ExtractCtx), state
 * save/restore, and the three owned dialogs. Rendering itself lives in
 * fw-view.c (fixed layout) and fw-webview.c (reflow); the cache engine
 * is fw-cache.c. At ~2,900 lines this is the tree's largest file —
 * extraction candidates are tracked in roadmap.md's Remaining box.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "fw-config.h"
#include "fw-window.h"
#include "fw-view.h"
#include "fw-sidebar.h"
#include "fw-search.h"
#include "fw-cache.h"
#include "fw-document.h"
#include "fw-format.h"
#include "fw-reflow-document.h"
#include "fw-reflow-sidebar.h"
#include "fw-webview.h"
#include "fw-theme.h"
#include "fw-dialog-widgets.h"
#include "fw-state.h"
#include "fw-debug.h"
#include <gdk/gdk.h>
#include <glib/gstdio.h>

typedef struct {
  int     page;
  double  fraction;  /* 0..1 within page */
} NavEntry;

struct _FwWindow {
  GtkApplicationWindow  parent_instance;

  /* Document state */
  FwDocument           *document;
  FwCache              *cache;

  /* Header bar controls */
  GtkHeaderBar         *header_bar;
  GtkButton            *sidebar_button;
  GtkButton            *zoom_out_button;
  GtkEntry             *zoom_entry;
  GtkButton            *zoom_in_button;
  GtkLabel             *title_label;
  GtkEntry             *page_entry;
  GtkButton            *prev_page_button;
  GtkButton            *next_page_button;
  GtkToggleButton      *search_toggle;

  /* Layout — owned overlay stack (v0.80.0, libadwaita-free).
   * root_overlay is the window child; the content stack is its base,
   * the floating TOC, search bar, and toast are overlays on top. */
  GtkOverlay           *root_overlay;
  GtkRevealer          *sidebar_revealer;  /* floating TOC (F9) */
  GtkRevealer          *toast_revealer;    /* bottom-center notification */
  GtkLabel             *toast_label;
  guint                 toast_hide_id;     /* g_timeout, 0 = none pending */
  FwSidebar            *sidebar;
  GtkStack             *content_stack;  /* "empty" | "document" | "webview" */
  GtkScrolledWindow    *scroll;
  FwView               *view;
  FwReflowDocument     *reflow_doc;     /* set when a reflow format is open */
  FwReflowSidebar      *reflow_sidebar; /* reflow TOC (drives the webview) */
  /* WebKitGTK-backed reader (Phase 17). All reflow formats render here
   * (the native block-model renderer was retired in Phase 17.5).
   * `reflow_doc` is non-NULL while a reflow document is open, NULL
   * for fixed-layout; the search and sidebar routing consult it. */
  FwWebView            *webview;
  GtkScrolledWindow    *sidebar_scroll; /* host for the active sidebar widget */
  GtkLabel             *reflow_page_label;  /* reading % (reflow, Phase 20) */
  char                 *doc_password;       /* session-only unlock for the
                                             * current document (#83); never
                                             * persisted, cleared on close */
  FwSearch             *search;
  GtkSearchBar         *search_bar;
  GtkSearchEntry       *search_entry;
  GtkLabel             *search_count_label;
  GtkButton            *search_prev_button;
  GtkButton            *search_next_button;

  /* Reflow search lives inside FwWebView (WebKitFindController since
   * Phase 17.5); the window only drives it via fw_webview_set_search and
   * the find-next/previous calls. The FwSearch fields above drive
   * fixed-layout documents only. */

  /* State */
  double                zoom;
  int                   rotation;
  int                   current_page;
  gboolean              invert_colors;
  /* TRUE while the zoom is tracking fit-width (set by the fit-width
   * action / deferred apply, cleared by any explicit zoom). Lets a
   * late page-geometry update — the CBR background probe — re-apply
   * fit-width without clobbering a manual zoom. */
  gboolean              fit_width_active;
  /* Symmetric flag for fit-page (Ctrl+2). Both are cleared by any
   * explicit zoom in set_zoom; whichever is set drives the live
   * recompute when the viewport is resized (Phase 18, tiling WMs). */
  gboolean              fit_page_active;
  /* Set by the close-request save so dispose skips the duplicate
   * write of the same state; reset when a new document opens. */
  gboolean              state_saved;
  /* Live fit recompute on resize. resize_recompute_id debounces a
   * resize storm (constant under a tiling WM) into one recompute after
   * motion settles; last_fit_vw/vh are the viewport dims at the last
   * applied fit, so an unchanged size is a no-op. */
  guint                 resize_recompute_id;
  int                   last_fit_vw;
  int                   last_fit_vh;
  /* Distraction-free windowed mode (Phase 18): hide the header bar
   * (and the TOC sidebar, remembering whether it was open) without
   * leaving the windowed/tiled state. Distinct from F11 fullscreen. */
  gboolean              chrome_hidden;
  gboolean              chrome_sidebar_was_open;
  char                 *file_path;   /* absolute path of current document */

  /* Deferred restore */
  double                _restore_scroll;  /* scroll fraction to restore */
  gboolean              _restore_pending;

  /* Navigation history — stacks of NavEntry (page, intra-page-fraction).
   * Pushed only on explicit jumps (link click, sidebar TOC, page entry),
   * not on plain scroll or next/prev page actions. Cleared on document
   * change. */
  GArray               *nav_back;     /* NavEntry[] */
  GArray               *nav_forward;  /* NavEntry[] */
  gboolean              nav_in_progress;  /* re-entrancy guard */

  /* Auto-reload (Phase 14): GFileMonitor watches the open document
   * path. When the file changes (LaTeX recompile, Typst rebuild, etc.)
   * we save state, re-open the document, and restore scroll position
   * — matching SumatraPDF's killer feature for the LaTeX/Typst flow.
   * Monitor is replaced on every fw_window_open_file. */
  GFileMonitor         *file_monitor;
  gboolean              reload_in_progress;  /* the current open is an
                                                 * auto-reload attempt (the
                                                 * failure path keeps the
                                                 * watch alive instead of
                                                 * killing it) */
  char                 *reload_target_path; /* the path an auto-reload
                                             * is trying to open; set
                                             * when an attempt fails so
                                             * the next change reopens
                                             * it even though the
                                             * window holds no document
                                             * and file_path is NULL */
  guint                 reload_debounce_id;  /* g_timeout source for debouncing
                                              * rapid CHANGED events during a write */

  /* Settings — kinetic-scrolling drives gtk_scrolled_window_set_kinetic_scrolling
   * on self->scroll. The view's scroll-related setting fields are gone now
   * that we don't intercept scroll events; this is the single point of
   * truth for the kinetic toggle. */
  GSettings            *settings;

  /* Auto-resize for spreads. When the active row's pixel width is
   * wider than the current window content, request a window resize so
   * the spread (or paired row) fits without horizontal scroll. When
   * the user scrolls past the spread back to a normal page, restore
   * the original width. We only auto-resize when the user hasn't
   * explicitly resized the window narrower than the spread — and the
   * compositor still has the last word on Wayland. */
  int                   spread_baseline_w;  /* width to restore to, 0 = none */
  gboolean              spread_resized;     /* true while we've grown for a spread */
};

G_DEFINE_FINAL_TYPE (FwWindow, fw_window, GTK_TYPE_APPLICATION_WINDOW)

static void fw_window_save_state           (FwWindow *self);
static void nav_push_current               (FwWindow *self);
static void on_kinetic_setting_changed     (GSettings *settings,
                                            const char *key,
                                            gpointer user_data);
static void on_prefer_fixed_setting_changed (GSettings *settings,
                                             const char *key,
                                             gpointer user_data);
static void apply_reading_style              (FwWindow *self);
static void on_reading_style_changed         (GSettings *settings,
                                              const char *key,
                                              gpointer user_data);
static void on_reading_dark_changed          (GObject *style_manager,
                                              GParamSpec *pspec,
                                              gpointer user_data);
static void on_reflow_sidebar_anchor_requested (FwReflowSidebar *bar,
                                                const char      *anchor,
                                                gpointer         user_data);
static void on_viewport_geometry_changed        (GtkAdjustment *adj,
                                                 gpointer       user_data);

/* ── Zoom ─────────────────────────────────────────────────────────── */

static void
update_zoom_entry (FwWindow *self)
{
  char buf[16];
  g_snprintf (buf, sizeof buf, "%.0f%%", self->zoom * 100.0);
  GtkEntryBuffer *buffer = gtk_entry_get_buffer (self->zoom_entry);
  gtk_entry_buffer_set_text (buffer, buf, -1);
}

static void
set_zoom (FwWindow *self, double zoom)
{
  if (zoom < 0.1) zoom = 0.1;
  if (zoom > 10.0) zoom = 10.0;
  FW_TRACE_WINDOW ("set_zoom: %.2f", zoom);
  self->zoom = zoom;
  /* Any explicit zoom drops fit-width/fit-page tracking; the fit callers
   * re-arm the relevant flag right after they call set_zoom. */
  self->fit_width_active = FALSE;
  self->fit_page_active = FALSE;
  update_zoom_entry (self);

  if (self->cache)
    fw_cache_start (self->cache, self->zoom, self->rotation);

  if (self->view)
    fw_view_set_zoom (self->view, zoom);
}

static void
zoom_in_clicked (GtkButton *button, gpointer user_data)
{
  (void) button;
  FwWindow *self = FW_WINDOW (user_data);
  set_zoom (self, self->zoom + 0.1);
}

static void
zoom_out_clicked (GtkButton *button, gpointer user_data)
{
  (void) button;
  FwWindow *self = FW_WINDOW (user_data);
  set_zoom (self, self->zoom - 0.1);
}

static void
zoom_entry_activated (GtkEntry *entry, gpointer user_data)
{
  FwWindow *self = FW_WINDOW (user_data);
  const char *text = gtk_entry_buffer_get_text (
    gtk_entry_get_buffer (entry));
  double val = g_ascii_strtod (text, NULL);
  if (val > 0)
    set_zoom (self, val / 100.0);
  else
    update_zoom_entry (self);
}

/* ── Navigation ───────────────────────────────────────────────────── */

static void
update_page_entry (FwWindow *self)
{
  if (!self->document)
    return;
  int total = fw_document_get_page_count (self->document);
  char buf[32];
  g_snprintf (buf, sizeof buf, "%d / %d", self->current_page + 1, total);
  GtkEntryBuffer *buffer = gtk_entry_get_buffer (self->page_entry);
  gtk_entry_buffer_set_text (buffer, buf, -1);
}

/* Reflow scroll progress (Phase 20): the WebView's in-page scroll
 * listener posts a 0..1 fraction; show it as a percentage in the header
 * slot where fixed-layout documents show "page N". Connected swapped. */
static void
update_reflow_progress (FwWindow *self)
{
  if (!self->reflow_doc || !self->reflow_page_label)
    return;
  double frac = fw_webview_get_scroll_fraction (self->webview);
  char buf[16];
  g_snprintf (buf, sizeof buf, "%d%%", (int) (frac * 100.0 + 0.5));
  gtk_label_set_text (self->reflow_page_label, buf);
}

static void
go_to_page (FwWindow *self, int page)
{
  if (!self->document)
    return;
  int total = fw_document_get_page_count (self->document);
  if (page < 0) page = 0;
  if (page >= total) page = total - 1;
  self->current_page = page;
  update_page_entry (self);
  if (self->sidebar)
    fw_sidebar_set_current_page (self->sidebar, page);

  if (self->view)
    fw_view_go_to_page (self->view, page);
}

static void
prev_page_clicked (GtkButton *button, gpointer user_data)
{
  (void) button;
  FwWindow *self = FW_WINDOW (user_data);
  if (self->reflow_doc != NULL && self->webview)
    fw_webview_scroll_by_page (self->webview, -1);
  else
    go_to_page (self, self->current_page - 1);
}

static void
next_page_clicked (GtkButton *button, gpointer user_data)
{
  (void) button;
  FwWindow *self = FW_WINDOW (user_data);
  if (self->reflow_doc != NULL && self->webview)
    fw_webview_scroll_by_page (self->webview, +1);
  else
    go_to_page (self, self->current_page + 1);
}

static void
page_entry_activated (GtkEntry *entry, gpointer user_data)
{
  FwWindow *self = FW_WINDOW (user_data);
  const char *text = gtk_entry_buffer_get_text (
    gtk_entry_get_buffer (entry));
  int page = (int) g_ascii_strtoll (text, NULL, 10) - 1;
  if (page != self->current_page)
    nav_push_current (self);
  go_to_page (self, page);
}

/* ── Scroll tracking ─────────────────────────────────────────────── */

/* Auto-resize the window so the active row (page or paired pair) fits
 * without a horizontal scrollbar. Hooked to current-page changes; the
 * compositor decides whether the resize request is honored — on
 * tiling Wayland compositors it may be silently dropped, which is
 * fine. The interaction has three states:
 *
 *   1. Active row narrower than the window — leave alone.
 *   2. Active row wider than the window AND we haven't auto-grown yet
 *      → save current window width as the baseline and request a
 *      bigger size. Mark spread_resized.
 *   3. We previously auto-grew, and the new active row is back to
 *      "fits in baseline" → request the baseline width and clear
 *      spread_resized.
 *
 * This avoids fighting the user: we never shrink past their manual
 * sizing, only restore the baseline we captured before our own
 * resize. Threshold of 8 px tolerance prevents oscillation on
 * sub-pixel rounding. */
static void
maybe_resize_for_spread (FwWindow *self)
{
  if (!self->view || !self->document)
    return;

  GtkWidget *win = GTK_WIDGET (self);
  if (!gtk_widget_get_realized (win))
    return;

  /* Don't fight the WM when the window is in a non-floating state.
   * A tiled window (Hyprland and other tiling WMs) is neither maximized
   * nor fullscreen, but the compositor owns its geometry all the same —
   * requesting a size while tiled just gets ignored or fought, so treat
   * any tiled edge like maximized and skip the spread auto-grow. */
  if (gtk_window_is_maximized (GTK_WINDOW (self))
      || gtk_window_is_fullscreen (GTK_WINDOW (self)))
    return;
  GdkSurface *surface = gtk_native_get_surface (GTK_NATIVE (self));
  if (surface && GDK_IS_TOPLEVEL (surface)
      && (gdk_toplevel_get_state (GDK_TOPLEVEL (surface))
          & GDK_TOPLEVEL_STATE_TILED))
    return;

  int win_w = gtk_widget_get_width (win);
  int win_h = gtk_widget_get_height (win);
  if (win_w <= 0 || win_h <= 0)
    return;

  double row_w = fw_view_get_current_row_width (self->view);
  if (row_w <= 0)
    return;

  /* Chrome (header bar, sidebar, scrollbars, padding) is the gap
   * between the window's pixel width and the FwView's allocation. */
  int view_w = gtk_widget_get_width (GTK_WIDGET (self->view));
  if (view_w <= 0)
    return;
  int chrome_w = win_w - view_w;
  if (chrome_w < 0)
    chrome_w = 0;

  int needed_w = (int) (row_w + 0.5) + chrome_w + 16;  /* +16 px slack for scrollbar */

  if (!self->spread_resized && needed_w > win_w + 8) {
    /* Grow for a spread. */
    self->spread_baseline_w = win_w;
    self->spread_resized = TRUE;
    FW_TRACE_WINDOW ("auto-grow window: %d -> %d (row=%.0f)",
                     win_w, needed_w, row_w);
    gtk_window_set_default_size (GTK_WINDOW (self), needed_w, win_h);
  } else if (self->spread_resized && needed_w + 8 < self->spread_baseline_w) {
    /* Shrink back to baseline now that the active row fits. */
    int baseline = self->spread_baseline_w;
    self->spread_resized = FALSE;
    self->spread_baseline_w = 0;
    FW_TRACE_WINDOW ("auto-shrink window: %d -> %d (row=%.0f)",
                     win_w, baseline, row_w);
    gtk_window_set_default_size (GTK_WINDOW (self), baseline, win_h);
  }
}

static void
on_scroll_changed (GtkAdjustment *adj, gpointer user_data)
{
  (void) adj;
  FwWindow *self = FW_WINDOW (user_data);
  if (!self->view || !self->document)
    return;

  int page = fw_view_get_current_page (self->view);
  if (page != self->current_page) {
    self->current_page = page;
    update_page_entry (self);
    if (self->sidebar)
      fw_sidebar_set_current_page (self->sidebar, page);
    maybe_resize_for_spread (self);
  }
}

/* ── Search toggle ────────────────────────────────────────────────── */


static void
search_toggled (GtkToggleButton *button, gpointer user_data)
{
  FwWindow *self = FW_WINDOW (user_data);
  gboolean active = gtk_toggle_button_get_active (button);
  gtk_search_bar_set_search_mode (self->search_bar, active);
  if (active) {
    gtk_widget_grab_focus (GTK_WIDGET (self->search_entry));
  } else if (self->reflow_doc != NULL && self->webview) {
    fw_webview_clear_search (self->webview);
  } else if (self->search) {
    fw_search_clear (self->search);
  }
}

/* ── Search controller wiring ───────────────────────────────────── */

static void
update_search_count_label (FwWindow *self)
{
  if (!self->search_count_label)
    return;

  int count, current;
  gboolean running = FALSE;
  gboolean has_ordinal;
  if (self->reflow_doc != NULL && self->webview) {
    /* WebKit's find controller doesn't expose a current-index API; the
     * label reports only the total.  The header still updates as the
     * user cycles through matches via WebKit's own visual selection. */
    count       = (int) fw_webview_get_hit_count (self->webview);
    current     = -1;
    has_ordinal = FALSE;
  } else if (self->search) {
    count       = fw_search_get_count (self->search);
    current     = fw_search_get_current (self->search);
    running     = fw_search_is_running (self->search);
    has_ordinal = TRUE;
  } else {
    return;
  }

  char buf[64];
  fw_search_format_label (buf, sizeof buf, current, count,
                          has_ordinal, running);

  gtk_label_set_text (self->search_count_label, buf);
  gtk_widget_set_sensitive (GTK_WIDGET (self->search_prev_button), count > 0);
  gtk_widget_set_sensitive (GTK_WIDGET (self->search_next_button), count > 0);
}


static void
on_search_hits_changed (FwSearch *search, gpointer user_data)
{
  (void) search;
  update_search_count_label (FW_WINDOW (user_data));
}

static void
on_search_current_changed (FwSearch *search, gpointer user_data)
{
  (void) search;
  FwWindow *self = FW_WINDOW (user_data);
  update_search_count_label (self);

  /* Update header bar page entry to reflect the page that contains the
   * active hit, since the view will scroll there. */
  int page = fw_search_get_current_page (self->search);
  if (page >= 0 && page != self->current_page) {
    self->current_page = page;
    update_page_entry (self);
  }
}

static void
on_search_finished (FwSearch *search, gpointer user_data)
{
  (void) search;
  update_search_count_label (FW_WINDOW (user_data));
}

static void
on_search_entry_changed (GtkSearchEntry *entry, gpointer user_data)
{
  FwWindow *self = FW_WINDOW (user_data);
  const char *text = gtk_editable_get_text (GTK_EDITABLE (entry));

  if (self->reflow_doc != NULL && self->webview) {
    if (!text || !*text)
      fw_webview_clear_search (self->webview);
    else
      fw_webview_set_search (self->webview, text);
    return;
  }

  if (!self->search)
    return;
  if (!text || !text[0]) {
    fw_search_clear (self->search);
    update_search_count_label (self);
    return;
  }
  fw_search_find (self->search, text, self->current_page);
  update_search_count_label (self);
}

static void
on_search_entry_next (GtkSearchEntry *entry, gpointer user_data)
{
  (void) entry;
  FwWindow *self = FW_WINDOW (user_data);
  if (self->reflow_doc != NULL && self->webview)
    fw_webview_find_next (self->webview);
  else if (self->search)
    fw_search_next (self->search);
}

static void
on_search_entry_previous (GtkSearchEntry *entry, gpointer user_data)
{
  (void) entry;
  FwWindow *self = FW_WINDOW (user_data);
  if (self->reflow_doc != NULL && self->webview)
    fw_webview_find_previous (self->webview);
  else if (self->search)
    fw_search_prev (self->search);
}

static void
on_search_entry_stop (GtkSearchEntry *entry, gpointer user_data)
{
  (void) entry;
  FwWindow *self = FW_WINDOW (user_data);
  gtk_toggle_button_set_active (self->search_toggle, FALSE);
}

static void
search_prev_clicked (GtkButton *button, gpointer user_data)
{
  (void) button;
  FwWindow *self = FW_WINDOW (user_data);
  if (self->reflow_doc != NULL && self->webview)
    fw_webview_find_previous (self->webview);
  else if (self->search)
    fw_search_prev (self->search);
}

static void
search_next_clicked (GtkButton *button, gpointer user_data)
{
  (void) button;
  FwWindow *self = FW_WINDOW (user_data);
  if (self->reflow_doc != NULL && self->webview)
    fw_webview_find_next (self->webview);
  else if (self->search)
    fw_search_next (self->search);
}

static void act_find_next (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a;(void)p;
  FwWindow *w = d;
  if (w->reflow_doc != NULL && w->webview)
    fw_webview_find_next (w->webview);
  else if (w->search)
    fw_search_next (w->search);
}

static void act_find_prev (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a;(void)p;
  FwWindow *w = d;
  if (w->reflow_doc != NULL && w->webview)
    fw_webview_find_previous (w->webview);
  else if (w->search)
    fw_search_prev (w->search);
}

/* ── Sidebar toggle ───────────────────────────────────────────────── */

static void
sidebar_clicked (GtkButton *button, gpointer user_data)
{
  (void) button;
  FwWindow *self = FW_WINDOW (user_data);
  gboolean visible = gtk_revealer_get_reveal_child (self->sidebar_revealer);
  gtk_revealer_set_reveal_child (self->sidebar_revealer, !visible);
}

/* Escape on an already-empty TOC filter: the active sidebar asks for
 * its own dismissal (second-Escape contract made explicit). */
static void
on_sidebar_dismiss_requested (GtkWidget *sidebar G_GNUC_UNUSED,
                              gpointer   user_data)
{
  FwWindow *self = FW_WINDOW (user_data);
  gtk_revealer_set_reveal_child (self->sidebar_revealer, FALSE);
}

/* Password-dialog plumbing (#83): static callbacks capturing into the
 * prompt's locals (C17 — no lambdas). */
static void
password_dialog_unlock_clicked (GtkButton *button G_GNUC_UNUSED,
                                gpointer user_data)
{
  *(int *) user_data = 1;
}

static void
password_dialog_cancel_clicked (GtkButton *button G_GNUC_UNUSED,
                                gpointer user_data)
{
  *(int *) user_data = -1;
}

typedef struct {
  char     **out;   /* captured entry text (owned by the prompt caller) */
  GtkEntry  *entry; /* the password entry to capture from */
} PasswordCapture;

static void
password_dialog_capture_text (GtkWindow *window G_GNUC_UNUSED,
                              gpointer user_data)
{
  PasswordCapture *cap = user_data;
  g_free (*cap->out);
  *cap->out = g_strdup (gtk_editable_get_text (GTK_EDITABLE (cap->entry)));
}

/* Session-only password prompt for encrypted documents (#83, Option
 * A): an owned fw_dialog_new dialog + GtkPasswordEntry. Returns the
 * entered password (caller frees) or NULL on cancel. `again` seeds a
 * retry note from a previous wrong password. The password never
 * touches disk, state.json, or a FW_DEBUG trace. */
static char *
prompt_document_password (FwWindow *self, gboolean again)
{
  GtkBox *page = NULL;
  GtkWindow *dlg = fw_dialog_new (GTK_WINDOW (self),
                                  again ? "Wrong Password"
                                        : "Password Required",
                                  420, -1, &page);
  GtkWidget *intro = gtk_label_new (
    "This document is encrypted. Enter its password to open it.");
  gtk_widget_set_halign (intro, GTK_ALIGN_START);
  gtk_widget_set_margin_bottom (intro, 8);
  gtk_box_append (page, intro);
  if (again) {
    GtkWidget *warn = gtk_label_new (
      "The password did not unlock the document. Try again.");
    gtk_widget_add_css_class (warn, "dim-label");
    gtk_widget_set_halign (warn, GTK_ALIGN_START);
    gtk_widget_set_margin_bottom (warn, 8);
    gtk_box_append (page, warn);
  }

  GtkWidget *entry = gtk_password_entry_new ();
  gtk_editable_set_enable_undo (GTK_EDITABLE (entry), FALSE);
  gtk_entry_set_activates_default (GTK_ENTRY (entry), TRUE);
  gtk_widget_set_size_request (entry, 300, -1);
  gtk_box_append (page, entry);

  GtkWidget *cancel = gtk_button_new_with_label ("Cancel");
  GtkWidget *unlock = gtk_button_new_with_label ("Unlock");
  gtk_widget_add_css_class (unlock, "suggested-action");

  GtkWidget *btn_box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_set_halign (btn_box, GTK_ALIGN_END);
  gtk_widget_set_margin_top (btn_box, 12);
  gtk_box_append (GTK_BOX (btn_box), cancel);
  gtk_box_append (GTK_BOX (btn_box), unlock);
  gtk_box_append (page, btn_box);

  /* The dialog closes on either button; a main loop parks here until
     then. The response code and the entry text are captured by the
     handlers before destruction. */
  int response = 0;   /* 1 = unlock, 0/-1 = cancel */
  char *result = NULL;
  PasswordCapture cap = { .out = &result, .entry = GTK_ENTRY (entry) };
  GMainLoop *loop = g_main_loop_new (NULL, FALSE);
  g_signal_connect_swapped (dlg, "destroy",
                            G_CALLBACK (g_main_loop_quit), loop);
  g_signal_connect (unlock, "clicked",
                    G_CALLBACK (password_dialog_unlock_clicked), &response);
  g_signal_connect (cancel, "clicked",
                    G_CALLBACK (password_dialog_cancel_clicked), &response);
  g_signal_connect (dlg, "destroy",
                    G_CALLBACK (password_dialog_capture_text), &cap);
  gtk_window_set_modal (dlg, TRUE);
  gtk_window_present (dlg);
  g_main_loop_run (loop);
  g_main_loop_unref (loop);
  if (response != 1) {
    g_free (result);
    return NULL;
  }
  return result;
}

/* Document-only header controls follow the pipeline state (#77): an
 * empty window shows a bare titlebar, a fixed-layout document shows
 * the page/zoom controls, a reflow document shows the progress label
 * and swapped nav glyphs. One definition instead of the construction /
 * open / failed-open copies that drifted (the initial empty window
 * used to show every document-only control). */
static void
fw_window_update_header_visible (FwWindow *self)
{
  gboolean doc    = self->document != NULL || self->reflow_doc != NULL;
  gboolean fixed  = self->document != NULL;
  gboolean reflow = self->reflow_doc != NULL;

  if (self->page_entry)
    gtk_widget_set_visible (GTK_WIDGET (self->page_entry), fixed);
  if (self->zoom_entry) {
    gtk_widget_set_visible (GTK_WIDGET (self->zoom_entry), fixed);
    gtk_widget_set_visible (GTK_WIDGET (self->zoom_in_button), fixed);
    gtk_widget_set_visible (GTK_WIDGET (self->zoom_out_button), fixed);
  }
  if (self->reflow_page_label)
    gtk_widget_set_visible (GTK_WIDGET (self->reflow_page_label), reflow);
  if (self->prev_page_button)
    gtk_widget_set_visible (GTK_WIDGET (self->prev_page_button), doc);
  if (self->next_page_button)
    gtk_widget_set_visible (GTK_WIDGET (self->next_page_button), doc);
  if (self->sidebar_button)
    gtk_widget_set_visible (GTK_WIDGET (self->sidebar_button), doc);
  if (self->search_toggle)
    gtk_widget_set_visible (GTK_WIDGET (self->search_toggle), doc);
}

/* Click-outside-to-dismiss for the floating TOC: when the sidebar is
 * revealed, a press on the content stack hides it and claims the event
 * so the same click doesn't also activate a link or page underneath.
 * When the sidebar is hidden, do nothing (let the click through). */
static void
on_content_pressed_dismiss_sidebar (GtkGestureClick *gesture,
                                    int n_press, double x, double y,
                                    gpointer user_data)
{
  (void) n_press; (void) x; (void) y;
  FwWindow *self = FW_WINDOW (user_data);
  if (gtk_revealer_get_reveal_child (self->sidebar_revealer)) {
    gtk_revealer_set_reveal_child (self->sidebar_revealer, FALSE);
    gtk_gesture_set_state (GTK_GESTURE (gesture),
                           GTK_EVENT_SEQUENCE_CLAIMED);
  }
}

/* ── Sidebar TOC navigation ───────────────────────────────────────── */

static void
on_sidebar_page_requested (FwSidebar *sidebar, int page, gpointer user_data)
{
  (void) sidebar;
  FwWindow *self = FW_WINDOW (user_data);
  if (self->document && page >= 0) {
    if (page != self->current_page)
      nav_push_current (self);
    go_to_page (self, page);
  }
}

/* ── Navigation history ───────────────────────────────────────────── */

/* Capture the current viewport as a NavEntry. */
static NavEntry
nav_capture (FwWindow *self)
{
  NavEntry e = { .page = self->current_page, .fraction = 0 };
  if (!self->view || !self->scroll || !self->document)
    return e;

  GtkAdjustment *vadj = gtk_scrolled_window_get_vadjustment (self->scroll);
  if (!vadj)
    return e;

  /* Resolve current page + intra-page fraction by querying the view's
   * layout via fw_view_get_current_page() and the y-offset arithmetic
   * the rest of fw_window does. The simplest portable approach: use
   * scroll fraction within total (close enough for restore). */
  int page = fw_view_get_current_page (self->view);
  e.page = page;

  /* Fraction = (scroll_y - page_top) / page_height — but the view owns
   * those arrays. Approximate via global scroll fraction; on jump we
   * land back on the same page anyway, which is the load-bearing part. */
  double upper = gtk_adjustment_get_upper (vadj);
  double size  = gtk_adjustment_get_page_size (vadj);
  double value = gtk_adjustment_get_value (vadj);
  if (upper > size)
    e.fraction = value / (upper - size);
  return e;
}

static void
nav_apply (FwWindow *self, NavEntry e)
{
  if (!self->view)
    return;

  self->nav_in_progress = TRUE;
  fw_view_go_to_page (self->view, e.page);
  self->current_page = e.page;
  update_page_entry (self);
  if (self->sidebar)
    fw_sidebar_set_current_page (self->sidebar, e.page);

  GtkAdjustment *vadj = gtk_scrolled_window_get_vadjustment (self->scroll);
  if (vadj && e.fraction > 0) {
    double upper = gtk_adjustment_get_upper (vadj);
    double size  = gtk_adjustment_get_page_size (vadj);
    if (upper > size)
      gtk_adjustment_set_value (vadj, e.fraction * (upper - size));
  }
  self->nav_in_progress = FALSE;
}

/* Push the current viewport onto the back stack. Clears the forward
 * stack — the standard browser history rule. */
static void
nav_push_current (FwWindow *self)
{
  if (!self->document || self->nav_in_progress)
    return;

  NavEntry e = nav_capture (self);
  g_array_append_val (self->nav_back, e);
  g_array_set_size (self->nav_forward, 0);
}

static void
on_view_page_jumped (FwView *view, int dest_page, gpointer user_data)
{
  (void) view; (void) dest_page;
  nav_push_current (FW_WINDOW (user_data));
}

static void act_nav_back (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a;(void)p;
  FwWindow *w = d;
  if (w->nav_back->len == 0)
    return;
  /* Push current → forward, then pop back → current. */
  NavEntry cur = nav_capture (w);
  g_array_append_val (w->nav_forward, cur);

  NavEntry e = g_array_index (w->nav_back, NavEntry, w->nav_back->len - 1);
  g_array_set_size (w->nav_back, w->nav_back->len - 1);
  nav_apply (w, e);
}

static void act_nav_forward (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a;(void)p;
  FwWindow *w = d;
  if (w->nav_forward->len == 0)
    return;
  NavEntry cur = nav_capture (w);
  g_array_append_val (w->nav_back, cur);

  NavEntry e = g_array_index (w->nav_forward, NavEntry,
                              w->nav_forward->len - 1);
  g_array_set_size (w->nav_forward, w->nav_forward->len - 1);
  nav_apply (w, e);
}

/* ── Window actions ───────────────────────────────────────────────── */

/* In reflow mode, Ctrl+/Ctrl- bump the body font size up/down by 1 pt
 * (clamped to the same range as the spin row in Reading Settings).
 * In fixed-layout mode they zoom the page render. */
static void act_zoom_in (GSimpleAction *a, GVariant *p, gpointer d) {
  (void)a;(void)p; FwWindow *w=d;
  if (w->reflow_doc && w->settings) {
    double s = g_settings_get_double (w->settings, "reading-font-size");
    g_settings_set_double (w->settings, "reading-font-size",
                           CLAMP (s + 1.0, 8.0, 32.0));
  } else {
    set_zoom (w, w->zoom + 0.1);
  }
}
static void act_zoom_out (GSimpleAction *a, GVariant *p, gpointer d) {
  (void)a;(void)p; FwWindow *w=d;
  if (w->reflow_doc && w->settings) {
    double s = g_settings_get_double (w->settings, "reading-font-size");
    g_settings_set_double (w->settings, "reading-font-size",
                           CLAMP (s - 1.0, 8.0, 32.0));
  } else {
    set_zoom (w, w->zoom - 0.1);
  }
}
static void act_zoom_actual(GSimpleAction *a, GVariant *p, gpointer d) {
  (void)a;(void)p; FwWindow *w=d;
  if (w->reflow_doc && w->settings) {
    g_settings_set_double (w->settings, "reading-font-size", 13.0);
  } else {
    set_zoom (w, 1.0);
  }
}
static void act_zoom_fit_w (GSimpleAction *a, GVariant *p, gpointer d) { (void)a;(void)p; FwWindow *w=d; if (w->reflow_doc != NULL || !w->view) return; int vw=gtk_widget_get_width(GTK_WIDGET(w->scroll)); set_zoom(w, fw_view_fit_width_zoom(w->view, vw)); w->fit_width_active = TRUE; w->last_fit_vw = vw; w->last_fit_vh = gtk_widget_get_height(GTK_WIDGET(w->scroll)); }
static void act_zoom_fit_p (GSimpleAction *a, GVariant *p, gpointer d) { (void)a;(void)p; FwWindow *w=d; if (w->reflow_doc != NULL || !w->view) return; int vw=gtk_widget_get_width(GTK_WIDGET(w->scroll)); int vh=gtk_widget_get_height(GTK_WIDGET(w->scroll)); set_zoom(w, fw_view_fit_page_zoom(w->view, vw, vh)); w->fit_page_active = TRUE; w->last_fit_vw = vw; w->last_fit_vh = vh; }
static void act_next_page  (GSimpleAction *a, GVariant *p, gpointer d) {
  (void)a;(void)p; FwWindow *w=d;
  if (w->reflow_doc != NULL && w->webview) fw_webview_scroll_by_page (w->webview, +1);
  else                    go_to_page (w, w->current_page + 1);
}
static void act_prev_page  (GSimpleAction *a, GVariant *p, gpointer d) {
  (void)a;(void)p; FwWindow *w=d;
  if (w->reflow_doc != NULL && w->webview) fw_webview_scroll_by_page (w->webview, -1);
  else                    go_to_page (w, w->current_page - 1);
}
static void act_first_page (GSimpleAction *a, GVariant *p, gpointer d) {
  (void)a;(void)p; FwWindow *w=d;
  if (w->reflow_doc != NULL && w->webview) fw_webview_scroll_to_start (w->webview);
  else                    go_to_page (w, 0);
}
static void act_last_page  (GSimpleAction *a, GVariant *p, gpointer d) {
  (void)a;(void)p; FwWindow *w=d;
  if (w->reflow_doc != NULL && w->webview) fw_webview_scroll_to_end (w->webview);
  else if (w->document) go_to_page (w, fw_document_get_page_count(w->document) - 1);
}
static void act_toggle_sidebar (GSimpleAction *a, GVariant *p, gpointer d) { (void)a;(void)p; FwWindow *w=d; sidebar_clicked(NULL, w); }
static void act_close_window  (GSimpleAction *a, GVariant *p, gpointer d) { (void)a;(void)p; gtk_window_destroy (GTK_WINDOW (d)); }

static void act_toggle_fullscreen (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a;(void)p;
  FwWindow *w = d;
  if (gtk_window_is_fullscreen (GTK_WINDOW (w)))
    gtk_window_unfullscreen (GTK_WINDOW (w));
  else
    gtk_window_fullscreen (GTK_WINDOW (w));
}

/* Distraction-free windowed mode: hide the header bar (and the floating
 * TOC, remembering whether it was open) so a tiled reading pane is all
 * text, without pulling the window out of the compositor's layout the
 * way F11 fullscreen does. Additive to fullscreen; toggled by the same
 * key that hid the chrome. */
static void act_toggle_chrome (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a;(void)p;
  FwWindow *w = d;
  w->chrome_hidden = !w->chrome_hidden;
  if (w->chrome_hidden) {
    w->chrome_sidebar_was_open =
      gtk_revealer_get_reveal_child (w->sidebar_revealer);
    if (w->chrome_sidebar_was_open)
      gtk_revealer_set_reveal_child (w->sidebar_revealer, FALSE);
    gtk_widget_set_visible (GTK_WIDGET (w->header_bar), FALSE);
  } else {
    gtk_widget_set_visible (GTK_WIDGET (w->header_bar), TRUE);
    if (w->chrome_sidebar_was_open)
      gtk_revealer_set_reveal_child (w->sidebar_revealer, TRUE);
  }
}

static void act_find (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a;(void)p;
  FwWindow *w = d;
  if (w->document || w->reflow_doc) {
    if (gtk_toggle_button_get_active (w->search_toggle))
      gtk_widget_grab_focus (GTK_WIDGET (w->search_entry));
    else
      gtk_toggle_button_set_active (w->search_toggle, TRUE);
  }
}

static void act_go_to_page (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a;(void)p;
  FwWindow *w = d;
  gtk_widget_grab_focus (GTK_WIDGET (w->page_entry));
  gtk_editable_select_region (GTK_EDITABLE (w->page_entry), 0, -1);
}

static void act_invert_colors (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a;(void)p;
  FwWindow *w = d;
  w->invert_colors = !w->invert_colors;
  if (w->view)
    fw_view_set_invert (w->view, w->invert_colors);
}

static void
set_rotation (FwWindow *self, int rotation)
{
  rotation = ((rotation % 360) + 360) % 360;
  FW_TRACE_WINDOW ("set_rotation: %d", rotation);
  self->rotation = rotation;

  if (self->cache)
    fw_cache_start (self->cache, self->zoom, self->rotation);

  if (self->view)
    fw_view_set_rotation (self->view, rotation);
}

static void act_rotate_cw (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a;(void)p;
  FwWindow *w = d;
  /* Rotating an empty or reflow window only mutates the carried state;
   * the next fixed-layout open would then start rotated. */
  if (!w->document)
    return;
  set_rotation (w, w->rotation + 90);
}

static void act_rotate_ccw (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a;(void)p;
  FwWindow *w = d;
  if (!w->document)
    return;
  set_rotation (w, w->rotation - 90);
}

/* ── Embedded files extraction ──────────────────────────────────── */

typedef struct {
  FwWindow    *window;      /* owned ref: the async op outlives the click */
  FwDocument  *document;    /* owned ref: the attachments belong to this doc,
                             * and the window may open a different file while
                             * the folder dialog is up */
  GArray      *attachments; /* owned */
} ExtractCtx;

static void
extract_ctx_free (ExtractCtx *ctx)
{
  g_clear_object (&ctx->window);
  g_clear_object (&ctx->document);
  if (ctx->attachments)
    g_array_unref (ctx->attachments);
  g_free (ctx);
}

static void
extract_folder_chosen (GObject *source, GAsyncResult *result,
                       gpointer user_data)
{
  ExtractCtx *ctx = user_data;
  g_autoptr (GFile) folder =
    gtk_file_dialog_select_folder_finish (GTK_FILE_DIALOG (source),
                                          result, NULL);
  if (!folder) {
    extract_ctx_free (ctx);
    return;
  }

  g_autofree char *folder_path = g_file_get_path (folder);
  if (!folder_path) {
    extract_ctx_free (ctx);
    return;
  }

  /* The window can close while the portal dialog is up; we survive that
   * (owned refs) but there is no window left to report the summary to,
   * so extraction is quietly dropped. */
  if (!gtk_widget_get_visible (GTK_WIDGET (ctx->window))) {
    extract_ctx_free (ctx);
    return;
  }

  int saved = 0, failed = 0;
  GString *errors = g_string_new (NULL);

  for (guint i = 0; i < ctx->attachments->len; i++) {
    FwAttachment *a = g_array_index (ctx->attachments, FwAttachment *, i);
    g_autofree char *out_path = g_build_filename (folder_path, a->name, NULL);

    g_autoptr (GError) err = NULL;
    if (fw_document_save_attachment (ctx->document, a,
                                     out_path, &err)) {
      saved++;
    } else {
      failed++;
      if (err && errors->len < 1024)
        g_string_append_printf (errors, "\n%s: %s", a->name, err->message);
    }
  }

  /* Extraction summary via GtkAlertDialog. */
  g_autofree char *heading = g_strdup_printf (
    "Extracted %d file%s%s",
    saved, saved == 1 ? "" : "s",
    failed > 0 ? " (some failed)" : "");
  g_autofree char *body = failed > 0
    ? g_strdup_printf ("%d failed:%s", failed, errors->str)
    : g_strdup_printf ("Saved to %s", folder_path);

  GtkAlertDialog *dlg = gtk_alert_dialog_new ("%s", heading);
  gtk_alert_dialog_set_detail (dlg, body);
  gtk_alert_dialog_show (dlg, GTK_WINDOW (ctx->window));
  g_object_unref (dlg);

  g_string_free (errors, TRUE);
  extract_ctx_free (ctx);
}

static void act_save_attachments (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a;(void)p;
  FwWindow *self = d;
  if (!self->document)
    return;

  GArray *list = fw_document_get_attachments (self->document);
  if (!list || list->len == 0) {
    if (list) g_array_unref (list);
    GtkAlertDialog *dlg = gtk_alert_dialog_new ("%s", "No Embedded Files");
    gtk_alert_dialog_set_detail (dlg,
      "This document has no attached files to extract.");
    gtk_alert_dialog_show (dlg, GTK_WINDOW (self));
    g_object_unref (dlg);
    return;
  }

  ExtractCtx *ctx = g_new0 (ExtractCtx, 1);
  ctx->window      = g_object_ref (self);
  ctx->document    = g_object_ref (self->document);
  ctx->attachments = list;

  GtkFileDialog *dialog = gtk_file_dialog_new ();
  g_autofree char *title = g_strdup_printf (
    "Extract %u file%s to folder…", list->len, list->len == 1 ? "" : "s");
  gtk_file_dialog_set_title (dialog, title);
  gtk_file_dialog_select_folder (dialog, GTK_WINDOW (self), NULL,
                                 extract_folder_chosen, ctx);
  g_object_unref (dialog);
}

/* ── Printing ───────────────────────────────────────────────────── */

/* Render quality: cap at 300 DPI to keep memory bounded. A US-letter page
 * at 300 DPI is 8.5*300 × 11*300 × 4 bytes = ~33 MB — acceptable for a
 * print-time render. The printer's actual native DPI may be 600/1200, but
 * cairo handles the upscale on the destination side. */
#define PRINT_DPI_CAP 300.0

/* The print job pins its own document reference and the user's current
 * rotation at print time: gtk_print_operation_run() runs a nested main
 * loop, and a GFileMonitor auto-reload firing mid-dialog used to swap
 * self->document under the job (different document, different page
 * count, out-of-range renders). Owned by the operation via
 * g_object_set_data_full. */
typedef struct {
  FwDocument *document;   /* strong ref */
  int         rotation;   /* 0/90/180/270 at print time */
} PrintJobCtx;

static void
print_job_ctx_free (gpointer data)
{
  PrintJobCtx *job = data;
  g_clear_object (&job->document);
  g_free (job);
}

static PrintJobCtx *
print_job_from_op (GtkPrintOperation *op)
{
  return g_object_get_data (G_OBJECT (op), "fw-print-job");
}

/* Page size in points after the job's rotation is applied. */
static void
print_job_page_pt (PrintJobCtx *job, int page_nr,
                   double *out_w, double *out_h)
{
  double w = 612, h = 792;   /* US Letter fallback */
  fw_document_get_page_size (job->document, page_nr, &w, &h);
  if (job->rotation == 90 || job->rotation == 270) {
    double tmp = w; w = h; h = tmp;
  }
  *out_w = w;
  *out_h = h;
}

static void
on_print_begin (GtkPrintOperation *op, GtkPrintContext *ctx,
                gpointer user_data)
{
  (void) ctx;
  (void) user_data;
  PrintJobCtx *job = print_job_from_op (op);
  gtk_print_operation_set_n_pages (op,
    job && job->document ? fw_document_get_page_count (job->document) : 0);
}

/* Landscape pages auto-select landscape paper for their own sheet. */
static void
on_print_request_page_setup (GtkPrintOperation *op, GtkPrintContext *ctx,
                             int page_nr, GtkPageSetup *setup,
                             gpointer user_data)
{
  (void) ctx;
  (void) user_data;
  PrintJobCtx *job = print_job_from_op (op);
  if (!job || !job->document)
    return;
  double w, h;
  print_job_page_pt (job, page_nr, &w, &h);
  gtk_page_setup_set_orientation (setup,
    w > h ? GTK_PAGE_ORIENTATION_LANDSCAPE : GTK_PAGE_ORIENTATION_PORTRAIT);
}

static void
on_print_draw_page (GtkPrintOperation *op, GtkPrintContext *ctx,
                    int page_nr, gpointer user_data)
{
  (void) user_data;
  PrintJobCtx *job = print_job_from_op (op);
  if (!job || !job->document)
    return;

  cairo_t *cr = gtk_print_context_get_cairo_context (ctx);
  if (!cr)
    return;

  /* Printable area in points (72 DPI space). */
  double ctx_w = gtk_print_context_get_width (ctx);
  double ctx_h = gtk_print_context_get_height (ctx);
  if (ctx_w <= 0 || ctx_h <= 0)
    return;

  double page_w, page_h;
  print_job_page_pt (job, page_nr, &page_w, &page_h);

  /* Fit-and-center: pages smaller than the paper print 1:1 centered;
   * pages larger than the paper (posters, landscape on portrait
   * paper, pixel-sized comic pages) scale down aspect-preserving to
   * the printable area instead of clipping at the right/bottom edge. */
  double fit = MIN (ctx_w / page_w, ctx_h / page_h);
  if (fit > 1.0)
    fit = 1.0;

  /* Render at the print context's DPI capped at 300 — same surface
     format the cache uses, so we get the v0.7 zero-copy render path.
     Oversized pages render at the reduced effective scale so the
     surface matches what actually lands on paper (no wasted pixels). */
  double dpi = gtk_print_context_get_dpi_x (ctx);
  if (dpi <= 0)              dpi = 72.0;
  if (dpi > PRINT_DPI_CAP)   dpi = PRINT_DPI_CAP;
  double zoom = (dpi / 72.0) * fit;

  cairo_surface_t *surface =
    fw_document_render_page (job->document, page_nr, zoom, job->rotation);
  if (!surface) {
    g_warning ("Print: render failed for page %d", page_nr + 1);
    return;
  }

  /* Surface is in pixels at `zoom`; convert to points. */
  double surf_w_pt = (double) cairo_image_surface_get_width (surface) / zoom;
  double surf_h_pt = (double) cairo_image_surface_get_height (surface) / zoom;

  cairo_save (cr);
  /* Center: translate composes in the current (unscaled point) space,
     so the offsets are plain points — no zoom factor here. */
  cairo_translate (cr, (ctx_w - surf_w_pt) / 2.0,
                       (ctx_h - surf_h_pt) / 2.0);
  cairo_scale (cr, 1.0 / zoom, 1.0 / zoom);
  cairo_set_source_surface (cr, surface, 0, 0);
  cairo_paint (cr);
  cairo_restore (cr);

  cairo_surface_destroy (surface);

  FW_TRACE_WINDOW ("print: page %d rendered at %.0f DPI (fit %.2f)",
                    page_nr + 1, dpi, fit);
}

/* Explicit Reload Document: reopen the current path in either
 * reading mode. Reading position restores through the ordinary state
 * save/load in fw_window_open_file. Independent of the auto-reload
 * monitor (#47) — this is the manual retry (#50). */
/* Re-evaluate the document-backed actions' enabled state (#45, #50):
 * Print exists only when a fixed-layout document is loaded (reflow
 * printing is not implemented — the honest disable, not a silent
 * no-op); Reload and Find exist whenever a document of either pipeline
 * is open. Disabled actions grey out in the menu and swallow their
 * accelerators. */
static void
fw_window_update_actions_enabled (FwWindow *self)
{
  /* Per-pipeline honesty (#77): fixed-layout-only actions gate on
     self->document (the MuPDF/DjVu/libarchive backends), properties
     gates on any open document, reload on a path. */
  gboolean has_fixed = self->document != NULL;
  struct { const char *name; gboolean enabled; } gates[] = {
    { "print",            has_fixed },
    { "save-attachments", has_fixed },
    { "zoom-fit-width",   has_fixed },
    { "zoom-fit-page",    has_fixed },
    { "invert-colors",    has_fixed },
    { "rotate-cw",        has_fixed },
    { "rotate-ccw",       has_fixed },
    { "go-to-page",       has_fixed },
    { "nav-back",         has_fixed },
    { "nav-forward",      has_fixed },
    { "properties",       self->document != NULL || self->reflow_doc != NULL },
    { "reload",           self->file_path != NULL },
    { "find",             self->document != NULL || self->reflow_doc != NULL },
  };
  for (gsize i = 0; i < G_N_ELEMENTS (gates); i++) {
    GAction *a = g_action_map_lookup_action (G_ACTION_MAP (self),
                                             gates[i].name);
    if (a && g_action_get_enabled (a) != gates[i].enabled)
      g_simple_action_set_enabled (G_SIMPLE_ACTION (a), gates[i].enabled);
  }
  gboolean can_find = self->document != NULL || self->reflow_doc != NULL;
  gtk_widget_set_sensitive (GTK_WIDGET (self->search_toggle), can_find);
}

static void act_reload (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a;(void)p;
  FwWindow *self = d;
  if (!self->file_path)
    return;
  g_autofree char *path = g_strdup (self->file_path);
  fw_window_open_file (self, path);
}

static void act_print (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a;(void)p;
  FwWindow *self = d;
  if (!self->document)
    return;

  GtkPrintOperation *op = gtk_print_operation_new ();
  gtk_print_operation_set_embed_page_setup (op, TRUE);
  gtk_print_operation_set_show_progress (op, TRUE);

  if (self->file_path) {
    g_autofree char *base = g_path_get_basename (self->file_path);
    gtk_print_operation_set_job_name (op, base);
  }

  PrintJobCtx *job = g_new0 (PrintJobCtx, 1);
  job->document = g_object_ref (self->document);
  job->rotation = self->rotation;
  g_object_set_data_full (G_OBJECT (op), "fw-print-job", job,
                          print_job_ctx_free);

  /* Handlers pull the pinned job from the operation, not the window:
     the window may swap or drop its document while the nested print
     loop is running. */
  g_signal_connect (op, "begin-print",
                    G_CALLBACK (on_print_begin), op);
  g_signal_connect (op, "request-page-setup",
                    G_CALLBACK (on_print_request_page_setup), op);
  g_signal_connect (op, "draw-page",
                    G_CALLBACK (on_print_draw_page), op);

  GError *err = NULL;
  gtk_print_operation_run (op,
                            GTK_PRINT_OPERATION_ACTION_PRINT_DIALOG,
                            GTK_WINDOW (self), &err);
  if (err) {
    g_warning ("Print: %s", err->message);
    g_error_free (err);
  }
  g_object_unref (op);
}

static void act_copy (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a;(void)p;
  FwWindow *w = d;
  if (w->reflow_doc != NULL && w->webview) {
    /* The WebView owns its selection; route through WebKit's editing
       command so Ctrl+C copies selected book text. */
    fw_webview_copy_selection (w->webview);
    return;
  }
  if (!w->view)
    return;
  const char *text = fw_view_get_selected_text (w->view);
  FW_TRACE_WINDOW ("copy: text=%s len=%d",
                    text ? "yes" : "no",
                    text ? (int) strlen (text) : 0);
  if (text && text[0]) {
    GdkDisplay *display = gtk_widget_get_display (GTK_WIDGET (w));
    GdkClipboard *clipboard = gdk_display_get_clipboard (display);
    gdk_clipboard_set_text (clipboard, text);
  }
}

/* Dialog and row helpers (fw_dialog_new / fw_pref_group / fw_value_row)
 * live in fw-dialog-widgets.c — the owned, libadwaita-free boxed-list
 * composites extracted out of this file (v0.83.0). */

/* ── Reading Settings dialog (Phase 13.1 typography prefs) ─────── */

static void
prefs_apply_preset (FwWindow *self, const char *preset)
{
  if (!self->settings || !preset) return;
  /* Each preset writes a {body, mono, size, line-height} bundle that
   * names a bundled OFL family. The fonts ship in
   * `${datadir}/framework/fonts/` and are registered with FontConfig
   * at app startup, so all three names always resolve locally. */
  if (g_str_equal (preset, "default")) {
    g_settings_set_string (self->settings, "reading-font-family",
                           "Atkinson Hyperlegible");
    g_settings_set_string (self->settings, "reading-monospace-family", "");
    g_settings_set_double (self->settings, "reading-font-size",   13.0);
    g_settings_set_double (self->settings, "reading-line-height", 1.5);
  } else if (g_str_equal (preset, "serif")) {
    g_settings_set_string (self->settings, "reading-font-family",
                           "Crimson Pro");
    g_settings_set_string (self->settings, "reading-monospace-family", "");
    g_settings_set_double (self->settings, "reading-font-size",   14.0);
    g_settings_set_double (self->settings, "reading-line-height", 1.55);
  } else if (g_str_equal (preset, "compact")) {
    g_settings_set_string (self->settings, "reading-font-family",
                           "Atkinson Hyperlegible");
    g_settings_set_string (self->settings, "reading-monospace-family", "");
    g_settings_set_double (self->settings, "reading-font-size",   11.5);
    g_settings_set_double (self->settings, "reading-line-height", 1.3);
  } else if (g_str_equal (preset, "dyslexic")) {
    g_settings_set_string (self->settings, "reading-font-family",
                           "OpenDyslexic");
    g_settings_set_string (self->settings, "reading-monospace-family", "");
    g_settings_set_double (self->settings, "reading-font-size",   14.0);
    g_settings_set_double (self->settings, "reading-line-height", 1.7);
  }
}

static void
on_preset_clicked (GtkButton *btn, gpointer user_data)
{
  FwWindow *self = FW_WINDOW (user_data);
  const char *preset = g_object_get_data (G_OBJECT (btn), "preset");
  prefs_apply_preset (self, preset);
}

/* Dropdown selection index maps 1:1 to the reading-theme enum
 * (system=0, light=1, sepia=2, dark=3). */
static void
on_theme_combo_changed (GtkDropDown *row, GParamSpec *pspec, gpointer user_data)
{
  (void) pspec;
  FwWindow *self = FW_WINDOW (user_data);
  g_settings_set_enum (self->settings, "reading-theme",
                       (int) gtk_drop_down_get_selected (row));
}

static const char *const READING_FONT_FAMILIES[] = {
  "Crimson Pro", "Atkinson Hyperlegible", "OpenDyslexic",
};

/* Mirror reading-font-family into the open dropdown (preset buttons
 * and the body-entry write the key directly). */
static void
on_reading_font_family_setting_changed (GSettings *settings,
                                        const char *key,
                                        gpointer user_data)
{
  (void) key;
  GtkWidget *font_dd = GTK_WIDGET (user_data);
  g_autofree char *family =
    g_settings_get_string (settings, "reading-font-family");
  /* Empty (the default) reads as row 0: Crimson Pro IS the fallback
     serif, so the picker shows the effective choice — otherwise a
     preset/entry writing "" leaves the picker on a stale row and
     clicking row 0 back never fires (#77). */
  if (!family || !*family) {
    gtk_drop_down_set_selected (GTK_DROP_DOWN (font_dd), 0);
    return;
  }
  for (guint i = 0; i < G_N_ELEMENTS (READING_FONT_FAMILIES); i++)
    if (g_strcmp0 (family, READING_FONT_FAMILIES[i]) == 0) {
      gtk_drop_down_set_selected (GTK_DROP_DOWN (font_dd), i);
      return;
    }
  /* A custom family: the dropdown has no matching row; leave it. */
}


static void
on_reading_font_combo_changed (GtkDropDown *row, GParamSpec *pspec,
                               gpointer user_data)
{
  (void) pspec;
  FwWindow *self = FW_WINDOW (user_data);
  guint i = gtk_drop_down_get_selected (row);
  if (i < G_N_ELEMENTS (READING_FONT_FAMILIES))
    g_settings_set_string (self->settings, "reading-font-family",
                           READING_FONT_FAMILIES[i]);
}

static void act_reading_settings (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a; (void)p;
  FwWindow *self = d;
  if (!self->settings)
    return;

  GtkBox *page = NULL;
  GtkWindow *dlg = fw_dialog_new (GTK_WINDOW (self), "Reading Settings", 480, 560, &page);

  /* Appearance group — reading theme (EPUB / WebKit path) + publisher CSS. */
  GtkListBox *g_appear = fw_pref_group (page, "Appearance",
    "Color theme for reflow documents. Applies live.");

  /* Theme dropdown; order matches ReadingTheme enum: system/light/sepia/dark. */
  const char *theme_labels[] = {
    "Follow System", "Light", "Sepia", "Dark", NULL
  };
  GtkWidget *theme_dd = gtk_drop_down_new_from_strings (theme_labels);
  gtk_drop_down_set_selected (GTK_DROP_DOWN (theme_dd),
    (guint) g_settings_get_enum (self->settings, "reading-theme"));
  /* Connect after the initial set so it doesn't fire on open. */
  g_signal_connect (theme_dd, "notify::selected",
                    G_CALLBACK (on_theme_combo_changed), self);
  gtk_list_box_append (g_appear, fw_value_row ("Theme", NULL, theme_dd));

  /* Publisher styles — honour the book's own CSS (EPUB). */
  GtkWidget *pub_sw = gtk_switch_new ();
  g_settings_bind (self->settings, "publisher-styles",
                   pub_sw, "active", G_SETTINGS_BIND_DEFAULT);
  gtk_list_box_append (g_appear, fw_value_row ("Publisher styles",
    "Use the book's own stylesheets and fonts when it ships them", pub_sw));

  /* Font group */
  GtkListBox *g_font = fw_pref_group (page, "Fonts",
    "Pick a bundled reading font, or type any installed family below. "
    "Empty falls back to the bundled serif.");

  const char *font_labels[] = {
    "Crimson Pro (serif)", "Atkinson Hyperlegible", "OpenDyslexic", NULL
  };
  GtkWidget *font_dd = gtk_drop_down_new_from_strings (font_labels);
  g_autofree char *cur_family = g_settings_get_string (self->settings,
                                                       "reading-font-family");
  for (guint i = 0; i < G_N_ELEMENTS (READING_FONT_FAMILIES); i++)
    if (g_strcmp0 (cur_family, READING_FONT_FAMILIES[i]) == 0) {
      gtk_drop_down_set_selected (GTK_DROP_DOWN (font_dd), i);
      break;
    }
  g_signal_connect (font_dd, "notify::selected",
                    G_CALLBACK (on_reading_font_combo_changed), self);
  /* Preset buttons and the free-text entry write the same GSettings key
     without touching this dropdown; mirror the family back into the
     picker whenever it changes (the dropdown lives only while the
     dialog is open, so tie the handler's lifetime to it). */
  g_signal_connect_object (self->settings, "changed::reading-font-family",
                           G_CALLBACK (on_reading_font_family_setting_changed),
                           font_dd, 0);
  gtk_list_box_append (g_font, fw_value_row ("Reading font", NULL, font_dd));

  GtkWidget *body_entry = gtk_entry_new ();
  gtk_widget_set_size_request (body_entry, 180, -1);
  g_settings_bind (self->settings, "reading-font-family",
                   body_entry, "text", G_SETTINGS_BIND_DEFAULT);
  gtk_list_box_append (g_font,
    fw_value_row ("Body font family", NULL, body_entry));

  GtkWidget *mono_entry = gtk_entry_new ();
  gtk_widget_set_size_request (mono_entry, 180, -1);
  g_settings_bind (self->settings, "reading-monospace-family",
                   mono_entry, "text", G_SETTINGS_BIND_DEFAULT);
  gtk_list_box_append (g_font,
    fw_value_row ("Monospace family", NULL, mono_entry));

  /* Size + line-height group */
  GtkListBox *g_size = fw_pref_group (page, "Size & spacing", NULL);

  GtkWidget *size_spin = gtk_spin_button_new_with_range (8.0, 32.0, 0.5);
  gtk_spin_button_set_digits (GTK_SPIN_BUTTON (size_spin), 1);
  g_settings_bind (self->settings, "reading-font-size",
                   size_spin, "value", G_SETTINGS_BIND_DEFAULT);
  gtk_list_box_append (g_size, fw_value_row ("Font size (pt)", NULL, size_spin));

  GtkWidget *lh_spin = gtk_spin_button_new_with_range (1.0, 2.5, 0.05);
  gtk_spin_button_set_digits (GTK_SPIN_BUTTON (lh_spin), 2);
  g_settings_bind (self->settings, "reading-line-height",
                   lh_spin, "value", G_SETTINGS_BIND_DEFAULT);
  gtk_list_box_append (g_size, fw_value_row ("Line height", NULL, lh_spin));

  /* Presets */
  GtkBox *g_pre = GTK_BOX (gtk_box_new (GTK_ORIENTATION_VERTICAL, 6));
  GtkWidget *pre_title = gtk_label_new ("Presets");
  gtk_widget_set_halign (pre_title, GTK_ALIGN_START);
  gtk_widget_add_css_class (pre_title, "group-title");
  gtk_box_append (g_pre, pre_title);
  GtkWidget *pre_desc = gtk_label_new (
    "Quick combinations of font, size and line-height. Apply, then "
    "fine-tune above.");
  gtk_widget_set_halign (pre_desc, GTK_ALIGN_START);
  gtk_label_set_wrap (GTK_LABEL (pre_desc), TRUE);
  gtk_label_set_xalign (GTK_LABEL (pre_desc), 0.0);
  gtk_widget_add_css_class (pre_desc, "dim-label");
  gtk_box_append (g_pre, pre_desc);

  GtkBox *btn_box = GTK_BOX (gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0));
  gtk_widget_set_margin_top    (GTK_WIDGET (btn_box), 4);
  gtk_widget_set_halign        (GTK_WIDGET (btn_box), GTK_ALIGN_CENTER);
  /* .linked joins the preset buttons into one bar; the box spacing
     must be 0 or the CSS flat edges sit next to 8 px gaps (#77). */
  gtk_widget_add_css_class     (GTK_WIDGET (btn_box), "linked");

  struct { const char *id, *label; } presets[] = {
    { "default",  "Default"   },     /* Atkinson Hyperlegible */
    { "serif",    "Serif"     },     /* Crimson Pro */
    { "compact",  "Compact"   },
    { "dyslexic", "Dyslexic"  },     /* OpenDyslexic */
  };
  for (size_t i = 0; i < G_N_ELEMENTS (presets); i++) {
    GtkButton *b = GTK_BUTTON (gtk_button_new_with_label (presets[i].label));
    g_object_set_data_full (G_OBJECT (b), "preset",
                            g_strdup (presets[i].id), g_free);
    g_signal_connect (b, "clicked",
                      G_CALLBACK (on_preset_clicked), self);
    gtk_box_append (btn_box, GTK_WIDGET (b));
  }
  gtk_box_append (g_pre, GTK_WIDGET (btn_box));
  gtk_box_append (page, GTK_WIDGET (g_pre));

  gtk_window_present (dlg);
}

/* ── Keyboard Shortcuts dialog ──────────────────────────────────── */

static void
add_shortcut_row (GtkListBox *group, const char *title, const char *accel)
{
  GtkWidget *label = gtk_shortcut_label_new (accel);
  gtk_list_box_append (group, fw_value_row (title, NULL, label));
}

static void act_shortcuts (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a; (void)p;
  FwWindow *self = d;

  GtkBox *page = NULL;
  GtkWindow *dlg = fw_dialog_new (GTK_WINDOW (self), "Keyboard Shortcuts", 520, 640, &page);

  GtkListBox *g_file = fw_pref_group (page, "File", NULL);
  add_shortcut_row (g_file, "Open",  "<Control>o");
  add_shortcut_row (g_file, "Reload", "<Control><Shift>o");
  add_shortcut_row (g_file, "Print", "<Control>p");
  add_shortcut_row (g_file, "Close window", "<Control>w");
  add_shortcut_row (g_file, "Quit",  "<Control>q");
  add_shortcut_row (g_file, "Keyboard shortcuts", "<Control>question");

  GtkListBox *g_nav = fw_pref_group (page, "Navigation", NULL);
  add_shortcut_row (g_nav, "Next page",     "Page_Down");
  add_shortcut_row (g_nav, "Previous page", "Page_Up");
  add_shortcut_row (g_nav, "First page",    "Home");
  add_shortcut_row (g_nav, "Last page",     "End");
  add_shortcut_row (g_nav, "Go to page…",   "<Control>g");
  add_shortcut_row (g_nav, "Go back",       "<Alt>Left");
  add_shortcut_row (g_nav, "Go forward",    "<Alt>Right");

  GtkListBox *g_zoom = fw_pref_group (page, "Zoom & Rotation", NULL);
  add_shortcut_row (g_zoom, "Zoom in",                  "<Control>plus");
  add_shortcut_row (g_zoom, "Zoom in (US layout)",      "<Control>equal");
  add_shortcut_row (g_zoom, "Zoom out",                 "<Control>minus");
  /* Scroll-wheel zoom is an event-controller gesture, not a plain
     accelerator: carry the display text directly (#77). */
  {
    GtkWidget *lbl = gtk_label_new ("Ctrl+Scroll Up / Down");
    gtk_widget_add_css_class (lbl, "dim-label");
    gtk_list_box_append (g_zoom, fw_value_row ("Zoom (scroll wheel)", NULL, lbl));
  }
  add_shortcut_row (g_zoom, "Actual size",              "<Control>0");
  add_shortcut_row (g_zoom, "Fit width",                "<Control>1");
  add_shortcut_row (g_zoom, "Fit page",                 "<Control>2");
  add_shortcut_row (g_zoom, "Rotate clockwise",         "<Control>r");
  add_shortcut_row (g_zoom, "Rotate counter-clockwise", "<Control><Shift>r");

  GtkListBox *g_search = fw_pref_group (page, "Search", NULL);
  add_shortcut_row (g_search, "Find",          "<Control>f");
  add_shortcut_row (g_search, "Find next",     "F3");
  add_shortcut_row (g_search, "Find previous", "<Shift>F3");

  GtkListBox *g_view = fw_pref_group (page, "View", NULL);
  add_shortcut_row (g_view, "Toggle sidebar",   "F9");
  add_shortcut_row (g_view, "Fullscreen",       "F11");
  add_shortcut_row (g_view, "Exit fullscreen",  "Escape");
  add_shortcut_row (g_view, "Hide chrome",      "F12");
  add_shortcut_row (g_view, "Invert colors",    "<Control>i");
  add_shortcut_row (g_view, "Reading ruler",    "F8");
  add_shortcut_row (g_view, "Magnifying loupe", "F7");
  add_shortcut_row (g_view, "Crop margins",     "F6");

  GtkListBox *g_comic = fw_pref_group (page, "Comic Layout", NULL);
  add_shortcut_row (g_comic, "Manga mode (RTL)", "F4");
  add_shortcut_row (g_comic, "Webtoon mode",     "F5");
  add_shortcut_row (g_comic, "Facing pages",     "F10");

  GtkListBox *g_sel = fw_pref_group (page, "Selection", NULL);
  add_shortcut_row (g_sel, "Copy", "<Control>c");

  gtk_window_present (dlg);
}

/* ── Document Properties dialog ─────────────────────────────────── */

static void
add_property_row (GtkListBox *group, const char *title, const char *value)
{
  if (!value || !*value) return;
  gtk_list_box_append (group, fw_value_row (title, value, NULL));
}

static void act_properties (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a; (void)p;
  FwWindow *self = d;

  /* Reflow documents carry their own metadata table (title, author,
     publisher, language, format) — previously Ctrl+I silently did
     nothing for every ebook format. */
  if (self->reflow_doc) {
    GtkBox *rpage = NULL;
    GtkWindow *rdlg = fw_dialog_new (GTK_WINDOW (self), "Document Properties",
                                     480, 560, &rpage);
    GHashTable *rmeta = fw_reflow_document_get_metadata (self->reflow_doc);
    GtkListBox *rdoc = fw_pref_group (rpage, "Document", NULL);
    if (rmeta) {
      add_property_row (rdoc, "Title",     g_hash_table_lookup (rmeta, "title"));
      add_property_row (rdoc, "Author",    g_hash_table_lookup (rmeta, "author"));
      add_property_row (rdoc, "Publisher", g_hash_table_lookup (rmeta, "publisher"));
      /* Reflow backends store the language under "lang" (EPUB dc:language,
       * FB2 lang attribute, MOBI EXTH 524); accept "language" as a
       * fallback in case a backend ever switches spelling. */
      const char *rlang = g_hash_table_lookup (rmeta, "lang");
      if (!rlang)
        rlang = g_hash_table_lookup (rmeta, "language");
      add_property_row (rdoc, "Language",  rlang);
      add_property_row (rdoc, "Format",    g_hash_table_lookup (rmeta, "format"));
    }
    GtkListBox *rfile = fw_pref_group (rpage, "File", NULL);
    if (self->file_path) {
      g_autofree char *rbasename = g_path_get_basename (self->file_path);
      add_property_row (rfile, "Filename", rbasename);
      GStatBuf rst;
      if (g_stat (self->file_path, &rst) == 0) {
        g_autofree char *rsize = g_format_size ((guint64) rst.st_size);
        add_property_row (rfile, "Size", rsize);
      }
      add_property_row (rfile, "Location", self->file_path);
    }
    gtk_window_present (rdlg);
    if (rmeta) g_hash_table_unref (rmeta);
    return;
  }

  if (!self->document) return;

  GtkBox *page = NULL;
  GtkWindow *dlg = fw_dialog_new (GTK_WINDOW (self), "Document Properties", 480, 560, &page);

  GHashTable *meta = fw_document_get_metadata (self->document);

  /* Document group — backend metadata (title, author, dates, etc.) */
  GtkListBox *doc_group = fw_pref_group (page, "Document", NULL);
  if (meta) {
    add_property_row (doc_group, "Title",    g_hash_table_lookup (meta, "title"));
    add_property_row (doc_group, "Author",   g_hash_table_lookup (meta, "author"));
    add_property_row (doc_group, "Subject",  g_hash_table_lookup (meta, "subject"));
    add_property_row (doc_group, "Keywords", g_hash_table_lookup (meta, "keywords"));
    add_property_row (doc_group, "Creator",  g_hash_table_lookup (meta, "creator"));
    add_property_row (doc_group, "Producer", g_hash_table_lookup (meta, "producer"));
    add_property_row (doc_group, "Created",  g_hash_table_lookup (meta, "creation-date"));
    add_property_row (doc_group, "Modified", g_hash_table_lookup (meta, "modification-date"));
    /* ComicInfo.xml extras (v0.83.0) — present only when the comic
     * archive carries the sidecar; absent keys are skipped. */
    add_property_row (doc_group, "Series",    g_hash_table_lookup (meta, "series"));
    add_property_row (doc_group, "Number",    g_hash_table_lookup (meta, "number"));
    add_property_row (doc_group, "Volume",    g_hash_table_lookup (meta, "volume"));
    add_property_row (doc_group, "Penciller", g_hash_table_lookup (meta, "penciller"));
    add_property_row (doc_group, "Publisher", g_hash_table_lookup (meta, "publisher"));
    add_property_row (doc_group, "Genre",     g_hash_table_lookup (meta, "genre"));
  }

  /* File group — derived from the open path + backend format/encryption */
  GtkListBox *file_group = fw_pref_group (page, "File", NULL);
  if (self->file_path) {
    g_autofree char *basename = g_path_get_basename (self->file_path);
    add_property_row (file_group, "Filename", basename);

    GStatBuf st;
    if (g_stat (self->file_path, &st) == 0) {
      g_autofree char *size = g_format_size ((guint64) st.st_size);
      add_property_row (file_group, "Size", size);
    }
    add_property_row (file_group, "Location", self->file_path);
  }
  if (meta) {
    add_property_row (file_group, "Format",     g_hash_table_lookup (meta, "format"));
    add_property_row (file_group, "Encryption", g_hash_table_lookup (meta, "encryption"));
  }

  g_autofree char *pages =
    g_strdup_printf ("%d", fw_document_get_page_count (self->document));
  add_property_row (file_group, "Pages", pages);

  if (meta) g_hash_table_unref (meta);

  gtk_window_present (dlg);
}

static void act_about (GSimpleAction *a, GVariant *p, gpointer d)
{
  (void)a;(void)p;
  FwWindow *w = d;
  const char *developers[] = { "Brandon LaRocque", NULL };
  /* GtkAboutDialog has no issue-url; the repo website covers it. */
  GtkAboutDialog *dlg = GTK_ABOUT_DIALOG (gtk_about_dialog_new ());
  gtk_window_set_transient_for (GTK_WINDOW (dlg), GTK_WINDOW (w));
  gtk_window_set_modal (GTK_WINDOW (dlg), TRUE);
  gtk_about_dialog_set_program_name (dlg, "Framework");
  gtk_about_dialog_set_version (dlg, APP_VERSION);
  gtk_about_dialog_set_comments (dlg,
    "A fast, native document viewer built on MuPDF and DjVuLibre.");
  gtk_about_dialog_set_logo_icon_name (dlg, APP_ID);
  gtk_about_dialog_set_license_type (dlg, GTK_LICENSE_GPL_3_0);
  gtk_about_dialog_set_website (dlg, "https://github.com/VirInvictus/Framework");
  gtk_about_dialog_set_website_label (dlg, "Project homepage");
  gtk_about_dialog_set_authors (dlg, developers);
  gtk_window_present (GTK_WINDOW (dlg));
}

/* ── Arrow key scrolling & Ctrl+Scroll zoom ─────────────────────── */

#define SCROLL_STEP        50.0

static gboolean
on_scroll (GtkEventControllerScroll *controller,
           double                    dx,
           double                    dy,
           gpointer                  user_data)
{
  (void) controller; (void) dx;
  FwWindow *self = FW_WINDOW (user_data);

  if (!self->view || dy == 0)
    return FALSE;

  /* Reflow path owns its own scrolled window with native kinetic
   * scroll. Don't intercept — let the listview handle the event. */
  if (self->reflow_doc)
    return FALSE;

  /* Ctrl+Scroll zooms; every non-Ctrl scroll event falls through so
   * GtkScrolledWindow's native wheel/trackpad/kinetic path drives the
   * document (and the floating TOC sidebar scrolls itself). The
   * per-event damping that used to live here predates the
   * velocity-driven cache: it consumed capture-phase events before the
   * sidebar ever saw them, scrolled the document instead of the TOC,
   * and silently defeated the kinetic-scrolling setting. The cache
   * keeps up via priority dispatch and render aborts, not input caps. */
  GdkModifierType state = gtk_event_controller_get_current_event_state (GTK_EVENT_CONTROLLER (controller));
  if ((state & GDK_CONTROL_MASK) != 0) {
    if (dy < 0) {
      set_zoom (self, self->zoom + 0.1);
    } else if (dy > 0) {
      double new_zoom = self->zoom - 0.1;
      if (new_zoom < 0.1) new_zoom = 0.1;
      set_zoom (self, new_zoom);
    }
    return TRUE;
  }

  return FALSE;
}

static gboolean
on_key_pressed (GtkEventControllerKey *controller,
                guint                  keyval,
                guint                  keycode,
                GdkModifierType        state,
                gpointer               user_data)
{
  (void) controller; (void) keycode;
  FwWindow *self = FW_WINDOW (user_data);

  /* Escape exits fullscreen (spec §3.6) — unless the search bar is
     open, where Escape means close-search and the search UI handles
     it. Works in both pipelines. */
  if (keyval == GDK_KEY_Escape &&
      gtk_window_is_fullscreen (GTK_WINDOW (self)) &&
      !(self->search_bar &&
        gtk_search_bar_get_search_mode (self->search_bar))) {
    gtk_window_unfullscreen (GTK_WINDOW (self));
    return TRUE;
  }

  if ((!self->document && !self->reflow_doc) ||
      (state & gtk_accelerator_get_default_mod_mask ()))
    return FALSE;

  /* A capture-phase controller runs before the focused text entry. */
  for (GtkWidget *focus = gtk_window_get_focus (GTK_WINDOW (self));
       focus && focus != GTK_WIDGET (self);
       focus = gtk_widget_get_parent (focus)) {
    if (GTK_IS_EDITABLE (focus))
      return FALSE;
  }

  /* Reflow uses Left/Right for page turns and lets WebKit handle the
   * other keys. */
  if (self->reflow_doc) {
    switch (keyval) {
    case GDK_KEY_Left:
      if (self->webview) fw_webview_scroll_by_page (self->webview, -1);
      return TRUE;
    case GDK_KEY_Right:
      if (self->webview) fw_webview_scroll_by_page (self->webview, +1);
      return TRUE;
    default:
      return FALSE;
    }
  }

  GtkAdjustment *vadj = gtk_scrolled_window_get_vadjustment (self->scroll);
  GtkAdjustment *hadj = gtk_scrolled_window_get_hadjustment (self->scroll);

  switch (keyval) {
  case GDK_KEY_Up:
    if (vadj) {
      double v = gtk_adjustment_get_value (vadj);
      gtk_adjustment_set_value (vadj, v - SCROLL_STEP);
    }
    return TRUE;
  case GDK_KEY_Down:
    if (vadj) {
      double v = gtk_adjustment_get_value (vadj);
      gtk_adjustment_set_value (vadj, v + SCROLL_STEP);
    }
    return TRUE;
  case GDK_KEY_Left:
    /* Manga mode: Left=next page (RTL reading order). Otherwise the
     * arrow scrolls horizontally, which matters for zoomed-in PDFs
     * wider than the viewport. */
    if (self->settings
        && g_settings_get_boolean (self->settings, "manga-mode")) {
      go_to_page (self, self->current_page + 1);
      return TRUE;
    }
    if (hadj) {
      double v = gtk_adjustment_get_value (hadj);
      gtk_adjustment_set_value (hadj, v - SCROLL_STEP);
    }
    return TRUE;
  case GDK_KEY_Right:
    if (self->settings
        && g_settings_get_boolean (self->settings, "manga-mode")) {
      go_to_page (self, self->current_page - 1);
      return TRUE;
    }
    if (hadj) {
      double v = gtk_adjustment_get_value (hadj);
      gtk_adjustment_set_value (hadj, v + SCROLL_STEP);
    }
    return TRUE;
  default:
    return FALSE;
  }
}

/* ── Scale factor change ─────────────────────────────────────────── */

static void
on_scale_factor_changed (GObject *object, GParamSpec *pspec, gpointer user_data)
{
  (void) pspec;
  FwWindow *self = FW_WINDOW (object);
  (void) user_data;

  if (!self->cache)
    return;

  int sf = gtk_widget_get_scale_factor (GTK_WIDGET (self));
  fw_cache_set_scale_factor (self->cache, sf);
  fw_cache_start (self->cache, self->zoom, self->rotation);
}

/* ── Drag-and-drop ──────────────────────────────────────────────── */

static gboolean
on_drop (GtkDropTarget *target, const GValue *value, double x, double y,
         gpointer user_data)
{
  (void) target; (void) x; (void) y;
  FwWindow *self = FW_WINDOW (user_data);

  if (!G_VALUE_HOLDS (value, G_TYPE_FILE))
    return FALSE;

  GFile *file = g_value_get_object (value);
  if (!file)
    return FALSE;

  g_autofree char *path = g_file_get_path (file);
  if (!path)
    return FALSE;

  FW_TRACE_WINDOW ("drop: '%s'", path);
  fw_window_open_file (self, path);
  return TRUE;
}

/* ── Close handler ───────────────────────────────────────────────── */

static gboolean
on_close_request (GtkWindow *window, gpointer user_data)
{
  (void) user_data;
  FwWindow *self = FW_WINDOW (window);
  fw_window_save_state (self);
  /* dispose would save the same state again; skip that second write. */
  self->state_saved = TRUE;
  return FALSE;  /* allow the window to close */
}

/* ── Build UI ─────────────────────────────────────────────────────── */

static void
fw_window_constructed (GObject *object)
{
  FwWindow *self = FW_WINDOW (object);
  G_OBJECT_CLASS (fw_window_parent_class)->constructed (object);

  gtk_window_set_default_size (GTK_WINDOW (self), 900, 700);
  gtk_window_set_title (GTK_WINDOW (self), "Framework");

  /* Header chrome that the reflow path manipulates needs to exist
   * before gtk_header_bar_pack_end references it. */
  self->reflow_page_label = GTK_LABEL (gtk_label_new (""));
  gtk_widget_set_size_request (GTK_WIDGET (self->reflow_page_label), 140, -1);
  gtk_widget_add_css_class    (GTK_WIDGET (self->reflow_page_label), "dim-label");
  gtk_widget_set_visible      (GTK_WIDGET (self->reflow_page_label), FALSE);

  /* ── Header bar ── */
  self->header_bar = GTK_HEADER_BAR (gtk_header_bar_new ());
  /* Tiling-first CSD posture (v0.80.0): the compositor owns window
   * controls; hide the client-side buttons. Ctrl+Q quits (app.quit). */
  gtk_header_bar_set_show_title_buttons (self->header_bar, FALSE);

  /* Left: sidebar toggle */
  self->sidebar_button = GTK_BUTTON (gtk_button_new_from_icon_name (
    "sidebar-show-symbolic"));
  gtk_widget_set_tooltip_text (GTK_WIDGET (self->sidebar_button),
                               "Toggle Sidebar (F9)");
  g_signal_connect (self->sidebar_button, "clicked",
                    G_CALLBACK (sidebar_clicked), self);
  gtk_header_bar_pack_start (self->header_bar,
                              GTK_WIDGET (self->sidebar_button));

  /* Left: zoom controls */
  self->zoom_out_button = GTK_BUTTON (gtk_button_new_from_icon_name (
    "zoom-out-symbolic"));
  g_signal_connect (self->zoom_out_button, "clicked",
                    G_CALLBACK (zoom_out_clicked), self);
  gtk_header_bar_pack_start (self->header_bar,
                              GTK_WIDGET (self->zoom_out_button));

  self->zoom_entry = GTK_ENTRY (gtk_entry_new ());
  gtk_widget_set_size_request (GTK_WIDGET (self->zoom_entry), 70, -1);
  gtk_entry_set_alignment (self->zoom_entry, 0.5);
  g_signal_connect (self->zoom_entry, "activate",
                    G_CALLBACK (zoom_entry_activated), self);
  gtk_header_bar_pack_start (self->header_bar,
                              GTK_WIDGET (self->zoom_entry));

  self->zoom_in_button = GTK_BUTTON (gtk_button_new_from_icon_name (
    "zoom-in-symbolic"));
  g_signal_connect (self->zoom_in_button, "clicked",
                    G_CALLBACK (zoom_in_clicked), self);
  gtk_header_bar_pack_start (self->header_bar,
                              GTK_WIDGET (self->zoom_in_button));

  /* Title */
  self->title_label = GTK_LABEL (gtk_label_new ("Framework"));
  gtk_label_set_ellipsize (self->title_label, PANGO_ELLIPSIZE_END);
  gtk_header_bar_set_title_widget (self->header_bar,
                                    GTK_WIDGET (self->title_label));

  /* Right: primary menu */
  GMenu *menu = g_menu_new ();
  g_menu_append (menu, "Open...", "app.open");

  GMenu *zoom_section = g_menu_new ();
  g_menu_append (zoom_section, "Fit Width", "win.zoom-fit-width");
  g_menu_append (zoom_section, "Fit Page", "win.zoom-fit-page");
  g_menu_append (zoom_section, "Actual Size (100%)", "win.zoom-actual");
  g_menu_append_submenu (menu, "Zoom", G_MENU_MODEL (zoom_section));

  g_menu_append (menu, "Invert Colors", "win.invert-colors");
  g_menu_append (menu, "Kinetic Scrolling", "win.kinetic-scrolling");
  g_menu_append (menu, "Reading Ruler", "win.reading-ruler");
  g_menu_append (menu, "Magnifying Loupe", "win.loupe");
  g_menu_append (menu, "Crop Margins", "win.crop-margins");

  GMenu *comic_section = g_menu_new ();
  g_menu_append (comic_section, "Manga Mode (RTL)",        "win.manga-mode");
  g_menu_append (comic_section, "Webtoon Mode",            "win.webtoon-mode");
  g_menu_append (comic_section, "Facing Pages",            "win.facing-pages");
  g_menu_append_submenu (menu, "Comic Layout", G_MENU_MODEL (comic_section));
  g_object_unref (comic_section);

  g_menu_append (menu, "Render as Fixed Pages", "win.prefer-fixed-layout");
  g_menu_append (menu, "Reload", "win.reload");
  g_menu_append (menu, "Print…", "win.print");
  g_menu_append (menu, "Save Embedded Files…", "win.save-attachments");
  g_menu_append (menu, "Reading Settings…", "win.reading-settings");
  g_menu_append (menu, "Document Properties…", "win.properties");
  g_menu_append (menu, "Keyboard Shortcuts", "win.show-help-overlay");
  g_menu_append (menu, "About Framework", "win.about");

  GtkMenuButton *menu_button = GTK_MENU_BUTTON (gtk_menu_button_new ());
  gtk_menu_button_set_icon_name (menu_button, "open-menu-symbolic");
  gtk_menu_button_set_menu_model (menu_button, G_MENU_MODEL (menu));
  gtk_header_bar_pack_end (self->header_bar, GTK_WIDGET (menu_button));
  g_object_unref (menu);
  g_object_unref (zoom_section);

  /* Right: search toggle */
  self->search_toggle = GTK_TOGGLE_BUTTON (gtk_toggle_button_new ());
  gtk_button_set_icon_name (GTK_BUTTON (self->search_toggle),
                            "edit-find-symbolic");
  gtk_widget_set_tooltip_text (GTK_WIDGET (self->search_toggle),
                               "Find (Ctrl+F)");
  g_signal_connect (self->search_toggle, "toggled",
                    G_CALLBACK (search_toggled), self);
  gtk_header_bar_pack_end (self->header_bar,
                            GTK_WIDGET (self->search_toggle));

  /* Right: page navigation */
  self->next_page_button = GTK_BUTTON (gtk_button_new_from_icon_name (
    "go-down-symbolic"));
  g_signal_connect (self->next_page_button, "clicked",
                    G_CALLBACK (next_page_clicked), self);
  gtk_header_bar_pack_end (self->header_bar,
                            GTK_WIDGET (self->next_page_button));

  self->prev_page_button = GTK_BUTTON (gtk_button_new_from_icon_name (
    "go-up-symbolic"));
  g_signal_connect (self->prev_page_button, "clicked",
                    G_CALLBACK (prev_page_clicked), self);
  gtk_header_bar_pack_end (self->header_bar,
                            GTK_WIDGET (self->prev_page_button));

  self->page_entry = GTK_ENTRY (gtk_entry_new ());
  gtk_widget_set_size_request (GTK_WIDGET (self->page_entry), 90, -1);
  gtk_entry_set_alignment (self->page_entry, 0.5);
  g_signal_connect (self->page_entry, "activate",
                    G_CALLBACK (page_entry_activated), self);
  gtk_header_bar_pack_end (self->header_bar,
                            GTK_WIDGET (self->page_entry));
  /* Reflow page label sits in the same slot — only one visible at a
   * time. pack_end stacks right-to-left so this lands just left of
   * the page entry, but with both invisible-by-default the visual
   * position is determined by which one we make visible. */
  gtk_header_bar_pack_end (self->header_bar,
                            GTK_WIDGET (self->reflow_page_label));

  /* ── Content area ── */
  self->view = fw_view_new ();
  g_signal_connect (self->view, "page-jumped",
                    G_CALLBACK (on_view_page_jumped), self);
  self->scroll = GTK_SCROLLED_WINDOW (gtk_scrolled_window_new ());
  gtk_scrolled_window_set_child (self->scroll, GTK_WIDGET (self->view));
  gtk_scrolled_window_set_policy (self->scroll,
                                   GTK_POLICY_AUTOMATIC,
                                   GTK_POLICY_AUTOMATIC);
  /* kinetic-scrolling reflected from GSettings further below
   * (after self->settings is allocated). */

  /* Track current page as user scrolls */
  GtkAdjustment *vadj = gtk_scrolled_window_get_vadjustment (self->scroll);
  if (vadj)
    g_signal_connect (vadj, "value-changed",
                      G_CALLBACK (on_scroll_changed), self);
  /* Both adjustments' page-size tracks the viewport, so their "changed"
   * signal is a live viewport-resize hook — drives the fit recompute. */
  GtkAdjustment *hadj = gtk_scrolled_window_get_hadjustment (self->scroll);
  if (vadj)
    g_signal_connect (vadj, "changed",
                      G_CALLBACK (on_viewport_geometry_changed), self);
  if (hadj)
    g_signal_connect (hadj, "changed",
                      G_CALLBACK (on_viewport_geometry_changed), self);
  gtk_widget_set_vexpand (GTK_WIDGET (self->scroll), TRUE);
  gtk_widget_set_hexpand (GTK_WIDGET (self->scroll), TRUE);

  /* Search bar overlay */
  self->search_entry = GTK_SEARCH_ENTRY (gtk_search_entry_new ());
  gtk_widget_set_hexpand (GTK_WIDGET (self->search_entry), TRUE);
  g_signal_connect (self->search_entry, "search-changed",
                    G_CALLBACK (on_search_entry_changed), self);
  g_signal_connect (self->search_entry, "next-match",
                    G_CALLBACK (on_search_entry_next), self);
  g_signal_connect (self->search_entry, "previous-match",
                    G_CALLBACK (on_search_entry_previous), self);
  g_signal_connect (self->search_entry, "stop-search",
                    G_CALLBACK (on_search_entry_stop), self);

  self->search_count_label = GTK_LABEL (gtk_label_new (""));
  gtk_widget_add_css_class (GTK_WIDGET (self->search_count_label), "dim-label");
  gtk_widget_set_size_request (GTK_WIDGET (self->search_count_label), 90, -1);
  gtk_label_set_xalign (self->search_count_label, 0.5);

  self->search_prev_button = GTK_BUTTON (
    gtk_button_new_from_icon_name ("go-up-symbolic"));
  gtk_widget_set_tooltip_text (GTK_WIDGET (self->search_prev_button),
                               "Previous Match (Shift+F3)");
  gtk_widget_set_sensitive (GTK_WIDGET (self->search_prev_button), FALSE);
  g_signal_connect (self->search_prev_button, "clicked",
                    G_CALLBACK (search_prev_clicked), self);

  self->search_next_button = GTK_BUTTON (
    gtk_button_new_from_icon_name ("go-down-symbolic"));
  gtk_widget_set_tooltip_text (GTK_WIDGET (self->search_next_button),
                               "Next Match (F3)");
  gtk_widget_set_sensitive (GTK_WIDGET (self->search_next_button), FALSE);
  g_signal_connect (self->search_next_button, "clicked",
                    G_CALLBACK (search_next_clicked), self);

  GtkBox *search_row = GTK_BOX (gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6));
  gtk_box_append (search_row, GTK_WIDGET (self->search_entry));
  gtk_box_append (search_row, GTK_WIDGET (self->search_count_label));
  gtk_box_append (search_row, GTK_WIDGET (self->search_prev_button));
  gtk_box_append (search_row, GTK_WIDGET (self->search_next_button));

  self->search_bar = GTK_SEARCH_BAR (gtk_search_bar_new ());
  gtk_search_bar_set_child (self->search_bar, GTK_WIDGET (search_row));
  gtk_search_bar_connect_entry (self->search_bar,
                                GTK_EDITABLE (self->search_entry));
  gtk_widget_set_valign (GTK_WIDGET (self->search_bar), GTK_ALIGN_START);

  /* Search controller — created here, populated when a doc opens. */
  self->search = fw_search_new ();
  g_signal_connect (self->search, "hits-changed",
                    G_CALLBACK (on_search_hits_changed), self);
  g_signal_connect (self->search, "current-changed",
                    G_CALLBACK (on_search_current_changed), self);
  g_signal_connect (self->search, "search-finished",
                    G_CALLBACK (on_search_finished), self);

  /* Empty-state page shown when no document is open (owned composite,
   * replacing AdwStatusPage). */
  GtkBox *empty = GTK_BOX (gtk_box_new (GTK_ORIENTATION_VERTICAL, 12));
  gtk_widget_add_css_class (GTK_WIDGET (empty), "status-page");
  gtk_widget_set_halign (GTK_WIDGET (empty), GTK_ALIGN_CENTER);
  gtk_widget_set_valign (GTK_WIDGET (empty), GTK_ALIGN_CENTER);
  gtk_widget_set_vexpand (GTK_WIDGET (empty), TRUE);
  gtk_widget_set_hexpand (GTK_WIDGET (empty), TRUE);

  GtkWidget *empty_icon = gtk_image_new_from_icon_name (APP_ID);
  gtk_image_set_pixel_size (GTK_IMAGE (empty_icon), 96);
  gtk_widget_add_css_class (empty_icon, "status-icon");
  gtk_box_append (empty, empty_icon);

  GtkWidget *empty_title = gtk_label_new ("Open a Document");
  gtk_widget_add_css_class (empty_title, "status-title");
  gtk_box_append (empty, empty_title);

  GtkWidget *empty_desc = gtk_label_new (
    "Drop a PDF, DjVu, EPUB, comic archive, or any supported document here, or use Ctrl+O.");
  gtk_widget_add_css_class (empty_desc, "status-description");
  gtk_widget_add_css_class (empty_desc, "dim-label");
  gtk_box_append (empty, empty_desc);

  GtkButton *empty_btn = GTK_BUTTON (gtk_button_new_with_label ("Open File…"));
  gtk_actionable_set_action_name (GTK_ACTIONABLE (empty_btn), "app.open");
  gtk_widget_set_halign (GTK_WIDGET (empty_btn), GTK_ALIGN_CENTER);
  gtk_widget_set_margin_top (GTK_WIDGET (empty_btn), 6);
  gtk_widget_add_css_class (GTK_WIDGET (empty_btn), "suggested-action");
  gtk_box_append (empty, GTK_WIDGET (empty_btn));

  /* WebKitGTK-backed reader — every reflow format renders here (EPUB /
   * MOBI / AZW3 / FB2 / TXT / Markdown). Constructed eagerly so the
   * WebKit web process exists by the time the first document opens
   * (saves the ~200ms cold-start hit on first open). */
  self->webview = FW_WEBVIEW (fw_webview_new ());

  /* Stack flips between the empty state and whichever reader path the
   * active document takes (fixed-layout MuPDF / DjVu / comics → "document",
   * any reflow format → "webview"). */
  self->content_stack = GTK_STACK (gtk_stack_new ());
  gtk_stack_set_transition_type (self->content_stack,
                                  GTK_STACK_TRANSITION_TYPE_CROSSFADE);
  gtk_stack_add_named (self->content_stack, GTK_WIDGET (empty), "empty");
  gtk_stack_add_named (self->content_stack, GTK_WIDGET (self->scroll), "document");
  gtk_stack_add_named (self->content_stack, GTK_WIDGET (self->webview),     "webview");
  gtk_stack_set_visible_child_name (self->content_stack, "empty");
  gtk_widget_set_vexpand (GTK_WIDGET (self->content_stack), TRUE);
  gtk_widget_set_hexpand (GTK_WIDGET (self->content_stack), TRUE);

  /* Both sidebars must outlive swaps of the scrolled window's child. */
  self->sidebar = g_object_ref_sink (fw_sidebar_new ());
  g_signal_connect (self->sidebar, "page-requested",
                    G_CALLBACK (on_sidebar_page_requested), self);
  g_signal_connect (self->sidebar, "dismiss-requested",
                    G_CALLBACK (on_sidebar_dismiss_requested), self);
  self->reflow_sidebar = g_object_ref_sink (fw_reflow_sidebar_new ());
  g_signal_connect (self->reflow_sidebar, "anchor-requested",
                    G_CALLBACK (on_reflow_sidebar_anchor_requested), self);
  g_signal_connect (self->reflow_sidebar, "dismiss-requested",
                    G_CALLBACK (on_sidebar_dismiss_requested), self);

  /* Keep the header bar's search count label fresh when WebKit's find
   * controller reports a new match total.  on_webview_search_changed
   * defers to update_search_count_label, which already knows how to
   * read out of self->webview while a reflow document is open. */
  g_signal_connect_swapped (
    self->webview, "search-changed",
    G_CALLBACK (update_search_count_label), self);

  /* Reflow reading progress: the webview's scroll listener posts a
   * fraction on every (debounced) scroll; paint it into the header. */
  g_signal_connect_swapped (self->webview, "progress-changed",
                            G_CALLBACK (update_reflow_progress), self);

  self->sidebar_scroll = GTK_SCROLLED_WINDOW (gtk_scrolled_window_new ());
  gtk_scrolled_window_set_child (self->sidebar_scroll,
                                  GTK_WIDGET (self->sidebar));
  gtk_widget_set_size_request (GTK_WIDGET (self->sidebar_scroll), 280, -1);
  gtk_widget_add_css_class (GTK_WIDGET (self->sidebar_scroll), "sidebar-panel");

  /* ── Owned overlay stack (v0.80.0, replacing AdwOverlaySplitView +
   * AdwToastOverlay). The TOC sidebar, search bar, and toast float over
   * the content stack without affecting its size. ── */
  self->root_overlay = GTK_OVERLAY (gtk_overlay_new ());
  gtk_overlay_set_child (self->root_overlay, GTK_WIDGET (self->content_stack));

  /* Floating TOC sidebar: a left-anchored revealer over the document,
   * toggled by F9 / the header button, dismissed by clicking outside. */
  self->sidebar_revealer = GTK_REVEALER (gtk_revealer_new ());
  gtk_revealer_set_transition_type (self->sidebar_revealer,
                                     GTK_REVEALER_TRANSITION_TYPE_SLIDE_RIGHT);
  gtk_revealer_set_transition_duration (self->sidebar_revealer, 200);
  gtk_revealer_set_reveal_child (self->sidebar_revealer, FALSE);
  gtk_revealer_set_child (self->sidebar_revealer,
                          GTK_WIDGET (self->sidebar_scroll));
  gtk_widget_set_halign (GTK_WIDGET (self->sidebar_revealer), GTK_ALIGN_START);
  gtk_widget_set_valign (GTK_WIDGET (self->sidebar_revealer), GTK_ALIGN_FILL);
  gtk_overlay_add_overlay (self->root_overlay,
                           GTK_WIDGET (self->sidebar_revealer));
  gtk_overlay_set_measure_overlay (self->root_overlay,
                                   GTK_WIDGET (self->sidebar_revealer), FALSE);
  gtk_overlay_add_overlay (self->root_overlay, GTK_WIDGET (self->search_bar));

  /* Click-outside-to-dismiss: a capture-phase gesture on the content
   * stack hides the sidebar and claims the click so it doesn't also hit
   * a link/page underneath. */
  GtkGesture *dismiss = GTK_GESTURE (gtk_gesture_click_new ());
  gtk_event_controller_set_propagation_phase (
    GTK_EVENT_CONTROLLER (dismiss), GTK_PHASE_CAPTURE);
  g_signal_connect (dismiss, "pressed",
                    G_CALLBACK (on_content_pressed_dismiss_sidebar), self);
  gtk_widget_add_controller (GTK_WIDGET (self->content_stack),
                             GTK_EVENT_CONTROLLER (dismiss));

  /* Toast: a bottom-center revealer notification (replacing AdwToast). */
  self->toast_label = GTK_LABEL (gtk_label_new (NULL));
  gtk_label_set_wrap (self->toast_label, TRUE);
  gtk_label_set_max_width_chars (self->toast_label, 60);
  gtk_widget_add_css_class (GTK_WIDGET (self->toast_label), "toast");
  self->toast_revealer = GTK_REVEALER (gtk_revealer_new ());
  gtk_revealer_set_transition_type (self->toast_revealer,
                                     GTK_REVEALER_TRANSITION_TYPE_SLIDE_UP);
  gtk_revealer_set_transition_duration (self->toast_revealer, 200);
  gtk_revealer_set_reveal_child (self->toast_revealer, FALSE);
  gtk_revealer_set_child (self->toast_revealer, GTK_WIDGET (self->toast_label));
  gtk_widget_set_halign (GTK_WIDGET (self->toast_revealer), GTK_ALIGN_CENTER);
  gtk_widget_set_valign (GTK_WIDGET (self->toast_revealer), GTK_ALIGN_END);
  gtk_widget_set_margin_bottom (GTK_WIDGET (self->toast_revealer), 24);
  gtk_overlay_add_overlay (self->root_overlay,
                           GTK_WIDGET (self->toast_revealer));
  gtk_overlay_set_measure_overlay (self->root_overlay,
                                   GTK_WIDGET (self->toast_revealer), FALSE);

  /* ── Window shell: flat titlebar + content ── */
  gtk_window_set_titlebar (GTK_WINDOW (self), GTK_WIDGET (self->header_bar));
  gtk_window_set_child (GTK_WINDOW (self), GTK_WIDGET (self->root_overlay));

  /* Initialize state */
  self->zoom = 1.0;
  self->rotation = 0;
  self->current_page = 0;
  self->nav_back    = g_array_new (FALSE, FALSE, sizeof (NavEntry));
  self->nav_forward = g_array_new (FALSE, FALSE, sizeof (NavEntry));
  update_zoom_entry (self);

  /* ── Window actions ── */
  static const GActionEntry win_entries[] = {
    { .name = "zoom-in",       .activate = act_zoom_in },
    { .name = "zoom-out",      .activate = act_zoom_out },
    { .name = "zoom-actual",   .activate = act_zoom_actual },
    { .name = "zoom-fit-width",.activate = act_zoom_fit_w },
    { .name = "zoom-fit-page", .activate = act_zoom_fit_p },
    { .name = "next-page",     .activate = act_next_page },
    { .name = "prev-page",     .activate = act_prev_page },
    { .name = "first-page",    .activate = act_first_page },
    { .name = "last-page",     .activate = act_last_page },
    { .name = "toggle-sidebar",.activate = act_toggle_sidebar },
    { .name = "fullscreen",    .activate = act_toggle_fullscreen },
    { .name = "toggle-chrome", .activate = act_toggle_chrome },
    { .name = "find",          .activate = act_find },
    { .name = "find-next",     .activate = act_find_next },
    { .name = "find-prev",     .activate = act_find_prev },
    { .name = "nav-back",      .activate = act_nav_back },
    { .name = "nav-forward",   .activate = act_nav_forward },
    { .name = "go-to-page",    .activate = act_go_to_page },
    { .name = "invert-colors", .activate = act_invert_colors },
    { .name = "rotate-cw",     .activate = act_rotate_cw },
    { .name = "rotate-ccw",    .activate = act_rotate_ccw },
    { .name = "copy",          .activate = act_copy },
    { .name = "print",         .activate = act_print },
    { .name = "reload",        .activate = act_reload },
    { .name = "save-attachments",  .activate = act_save_attachments },
    { .name = "properties",        .activate = act_properties },
    { .name = "close",             .activate = act_close_window },
    { .name = "reading-settings",  .activate = act_reading_settings },
    { .name = "show-help-overlay", .activate = act_shortcuts },
    { .name = "about",             .activate = act_about },
  };
  g_action_map_add_action_entries (G_ACTION_MAP (self), win_entries,
                                   G_N_ELEMENTS (win_entries), self);
  /* Empty window: no document, no path — Print and Reload start
     disabled (#45) and the document-only header controls stay hidden
     (#77). */
  fw_window_update_actions_enabled (self);
  fw_window_update_header_visible (self);

  /* ── Stateful settings-backed action: Kinetic Scrolling toggle ──
   * g_settings_create_action returns a GAction whose state is bound
   * to the GSettings key — the menu checkmark stays in sync, and
   * activating the action flips the setting; the scrolled window reads
   * the key (gtk_scrolled_window_set_kinetic_scrolling is driven by the
   * window since v0.25.0). */
  {
    /* Long-lived settings handle on the window — used both for the
     * stateful actions wired into the menu *and* for the
     * kinetic-scrolling change signal that drives the scrolled
     * window. */
    self->settings = g_settings_new (APP_ID);

    g_autoptr (GAction) kinetic_action =
      g_settings_create_action (self->settings, "kinetic-scrolling");
    g_action_map_add_action (G_ACTION_MAP (self), kinetic_action);

    g_autoptr (GAction) ruler_action =
      g_settings_create_action (self->settings, "reading-ruler");
    g_action_map_add_action (G_ACTION_MAP (self), ruler_action);

    g_autoptr (GAction) loupe_action =
      g_settings_create_action (self->settings, "loupe");
    g_action_map_add_action (G_ACTION_MAP (self), loupe_action);

    g_autoptr (GAction) crop_action =
      g_settings_create_action (self->settings, "crop-margins");
    g_action_map_add_action (G_ACTION_MAP (self), crop_action);

    g_autoptr (GAction) manga_action =
      g_settings_create_action (self->settings, "manga-mode");
    g_action_map_add_action (G_ACTION_MAP (self), manga_action);

    g_autoptr (GAction) webtoon_action =
      g_settings_create_action (self->settings, "webtoon-mode");
    g_action_map_add_action (G_ACTION_MAP (self), webtoon_action);

    g_autoptr (GAction) facing_action =
      g_settings_create_action (self->settings, "facing-pages");
    g_action_map_add_action (G_ACTION_MAP (self), facing_action);

    g_autoptr (GAction) fixed_action =
      g_settings_create_action (self->settings, "prefer-fixed-layout");
    g_action_map_add_action (G_ACTION_MAP (self), fixed_action);
    /* Toggling fixed-layout swaps the pipeline for the open document, so
     * re-open it to apply (handler dups the path first — open_file frees
     * file_path mid-call). */
    g_signal_connect (self->settings, "changed::prefer-fixed-layout",
                      G_CALLBACK (on_prefer_fixed_setting_changed), self);

    /* Apply kinetic-scrolling to the scrolled window now and on every
     * change. The previous hardcoded TRUE is now driven by the user's
     * setting. */
    gtk_scrolled_window_set_kinetic_scrolling (
      self->scroll,
      g_settings_get_boolean (self->settings, "kinetic-scrolling"));
    g_signal_connect (
      self->settings, "changed::kinetic-scrolling",
      G_CALLBACK (on_kinetic_setting_changed), self);

    /* EPUB (WebView) reading typography + theme: re-push live on any
     * relevant setting change, and on the system light/dark flip when
     * the theme is set to follow the system. */
    const char *style_keys[] = {
      "changed::reading-theme", "changed::reading-font-family",
      "changed::reading-monospace-family", "changed::reading-font-size",
      "changed::reading-line-height", "changed::publisher-styles",
    };
    for (gsize i = 0; i < G_N_ELEMENTS (style_keys); i++)
      g_signal_connect (self->settings, style_keys[i],
                        G_CALLBACK (on_reading_style_changed), self);
    FwTheme *theme = fw_theme_get_default ();
    if (theme)
      g_signal_connect (theme, "notify::dark",
                        G_CALLBACK (on_reading_dark_changed), self);
  }

  /* ── Arrow key scrolling & Ctrl+Scroll zoom ── */
  GtkEventController *key_ctl =
    gtk_event_controller_key_new ();
  gtk_event_controller_set_name (key_ctl, "document-navigation");
  gtk_event_controller_set_propagation_phase (key_ctl, GTK_PHASE_CAPTURE);
  g_signal_connect (key_ctl, "key-pressed",
                    G_CALLBACK (on_key_pressed), self);
  gtk_widget_add_controller (GTK_WIDGET (self), key_ctl);

  /* Ctrl+Scroll zoom, scoped to the document viewport: wheel events
   * over the floating TOC sidebar or popovers must not zoom the
   * document behind them. Captured here so a Ctrl-scroll consumes the
   * event before the scrolled window moves; non-Ctrl events return
   * FALSE and reach the native scroll path. */
  GtkEventController *scroll_ctl =
    gtk_event_controller_scroll_new (GTK_EVENT_CONTROLLER_SCROLL_VERTICAL);
  gtk_event_controller_set_propagation_phase (scroll_ctl, GTK_PHASE_CAPTURE);
  g_signal_connect (scroll_ctl, "scroll",
                    G_CALLBACK (on_scroll), self);
  gtk_widget_add_controller (GTK_WIDGET (self->scroll), scroll_ctl);

  /* Make view focusable and give it initial focus so arrow keys
   * don't land in the header bar entries. */
  gtk_widget_set_focusable (GTK_WIDGET (self->view), TRUE);
  gtk_widget_grab_focus (GTK_WIDGET (self->view));

  /* Save document state before the window is destroyed */
  g_signal_connect (self, "close-request",
                    G_CALLBACK (on_close_request), self);

  /* Update render resolution when moving between monitors with different
   * scale factors (e.g., 1x laptop → 2x external display) */
  g_signal_connect (self, "notify::scale-factor",
                    G_CALLBACK (on_scale_factor_changed), self);

  /* Drag-and-drop: drop a file onto the window to open it */
  GtkDropTarget *drop = gtk_drop_target_new (G_TYPE_FILE, GDK_ACTION_COPY);
  g_signal_connect (drop, "drop", G_CALLBACK (on_drop), self);
  gtk_widget_add_controller (GTK_WIDGET (self), GTK_EVENT_CONTROLLER (drop));
}

/* ── Deferred fit-width via tick callback ─────────────────────────── */

static gboolean
apply_fit_width_tick (GtkWidget *widget, GdkFrameClock *clock,
                      gpointer user_data)
{
  (void) clock;
  FwWindow *self = FW_WINDOW (user_data);

  /* The document can go away before the first layout frame (switch to
   * reflow/empty); without this guard the tick spins forever on an
   * unallocated scrolled window. */
  if (!self->document)
    return G_SOURCE_REMOVE;

  int vw = gtk_widget_get_width (GTK_WIDGET (self->scroll));
  if (vw <= 0)
    return G_SOURCE_CONTINUE;  /* not allocated yet, try next frame */

  double fit_zoom = fw_view_fit_width_zoom (self->view, vw);
  set_zoom (self, fit_zoom);
  self->fit_width_active = TRUE;
  self->last_fit_vw = vw;
  self->last_fit_vh = gtk_widget_get_height (GTK_WIDGET (self->scroll));

  /* Remove ourselves — return FALSE stops the tick callback */
  (void) widget;
  return G_SOURCE_REMOVE;
}

/* ── Live fit recompute on viewport resize (Phase 18) ─────────────────
 *
 * A tiling WM resizes Framework constantly (a sibling opens, closes, or
 * gets promoted). fw_view_fit_width_zoom / fit_page_zoom were only ever
 * applied once at open and on the CBR geometry probe, so after that the
 * active fit mode kept a stale zoom and over- or under-filled the new
 * tile. We debounce the resize storm into one recompute once motion
 * settles, and no-op when the viewport size hasn't actually changed. */
static gboolean
refit_after_resize (gpointer user_data)
{
  FwWindow *self = FW_WINDOW (user_data);
  self->resize_recompute_id = 0;

  if (!self->view || !self->scroll || !self->document)
    return G_SOURCE_REMOVE;
  if (!self->fit_width_active && !self->fit_page_active)
    return G_SOURCE_REMOVE;

  int vw = gtk_widget_get_width (GTK_WIDGET (self->scroll));
  int vh = gtk_widget_get_height (GTK_WIDGET (self->scroll));
  if (vw <= 0 || vh <= 0)
    return G_SOURCE_REMOVE;
  if (vw == self->last_fit_vw && vh == self->last_fit_vh)
    return G_SOURCE_REMOVE;  /* viewport unchanged — a zoom, not a resize */

  self->last_fit_vw = vw;
  self->last_fit_vh = vh;
  if (self->fit_page_active) {
    set_zoom (self, fw_view_fit_page_zoom (self->view, vw, vh));
    self->fit_page_active = TRUE;  /* set_zoom cleared it */
  } else {
    set_zoom (self, fw_view_fit_width_zoom (self->view, vw));
    self->fit_width_active = TRUE;
  }
  return G_SOURCE_REMOVE;
}

/* The scroll adjustments' page-size tracks the viewport extent, so their
 * "changed" signal fires on every viewport resize (and, harmlessly, on
 * content-size changes the dim guard in refit_after_resize filters out).
 * Reset the debounce timer on each change so the recompute lands ~130 ms
 * after the last resize event rather than mid-drag. */
static void
on_viewport_geometry_changed (GtkAdjustment *adj, gpointer user_data)
{
  (void) adj;
  FwWindow *self = FW_WINDOW (user_data);
  if (!self->fit_width_active && !self->fit_page_active)
    return;
  if (self->resize_recompute_id)
    g_source_remove (self->resize_recompute_id);
  self->resize_recompute_id =
    g_timeout_add (130, refit_after_resize, self);
}

/* ── Deferred state restore via tick callback ────────────────────── */

static gboolean
restore_state_tick (GtkWidget *widget, GdkFrameClock *clock,
                    gpointer user_data)
{
  (void) clock; (void) widget;
  FwWindow *self = FW_WINDOW (user_data);

  /* The document can go away before the first layout frame (switch to
   * reflow/empty); without this guard the tick spins forever on an
   * upper that never grows. */
  if (!self->document)
    return G_SOURCE_REMOVE;

  GtkAdjustment *vadj = gtk_scrolled_window_get_vadjustment (self->scroll);
  if (!vadj)
    return G_SOURCE_CONTINUE;

  double upper = gtk_adjustment_get_upper (vadj);
  if (upper <= 0)
    return G_SOURCE_CONTINUE;  /* layout not ready yet */

  /* Restore: go to saved page, then fine-tune with scroll fraction */
  if (self->view)
    fw_view_go_to_page (self->view, self->current_page);

  if (self->_restore_scroll > 0) {
    /* Re-read upper after go_to_page may have triggered layout */
    upper = gtk_adjustment_get_upper (vadj);
    gtk_adjustment_set_value (vadj, self->_restore_scroll * upper);
  }

  update_page_entry (self);
  self->_restore_pending = FALSE;
  return G_SOURCE_REMOVE;
}

/* ── Settings change handlers ────────────────────────────────────── */

static void
on_reflow_sidebar_anchor_requested (FwReflowSidebar *bar G_GNUC_UNUSED,
                                    const char      *anchor,
                                    gpointer         user_data)
{
  FwWindow *self = FW_WINDOW (user_data);
  if (self->reflow_doc != NULL && self->webview) {
    /* TOC anchors land at the DOM id of the matching element.  Within
     * a stitched-spine document, EPUB-side IDs (chapter1, sec1.3, …)
     * are preserved verbatim by epub_produce_html, so the same anchor
     * string the sidebar gave us resolves natively. */
    fw_webview_scroll_to_anchor (self->webview, anchor);
    return;
  }
}

static void
on_kinetic_setting_changed (GSettings *settings, const char *key,
                            gpointer user_data)
{
  (void) key;
  FwWindow *self = FW_WINDOW (user_data);
  if (!self->scroll)
    return;
  gboolean kinetic = g_settings_get_boolean (settings, "kinetic-scrolling");
  gtk_scrolled_window_set_kinetic_scrolling (self->scroll, kinetic);
  FW_TRACE_WINDOW ("kinetic-scrolling=%d", kinetic);
}

static void
on_prefer_fixed_setting_changed (GSettings *settings, const char *key,
                                 gpointer user_data)
{
  (void) settings; (void) key;
  FwWindow *self = FW_WINDOW (user_data);
  /* Only formats that can actually take the fixed pipeline change
   * routing (TXT, Markdown, and .fb2.zip have no fixed backend and
   * re-opening them here used to close the document with
   * "Unsupported file type"); re-open the current document to apply.
   * Dup the path first — fw_window_open_file clears self->file_path
   * while tearing down the old document. */
  if (self->file_path && fw_format_has_fixed (self->file_path)) {
    g_autofree char *path = g_strdup (self->file_path);
    fw_window_open_file (self, path);
  }
}

/* ── Auto-reload via GFileMonitor ────────────────────────────────── */

static gboolean
toast_hide_cb (gpointer user_data)
{
  FwWindow *self = FW_WINDOW (user_data);
  self->toast_hide_id = 0;
  gtk_revealer_set_reveal_child (self->toast_revealer, FALSE);
  return G_SOURCE_REMOVE;
}

static void
fw_window_show_toast (FwWindow *self, const char *text)
{
  if (!self->toast_revealer)
    return;
  /* Newest-wins: cancel any pending auto-hide so back-to-back toasts
   * don't dismiss each other early. */
  if (self->toast_hide_id) {
    g_source_remove (self->toast_hide_id);
    self->toast_hide_id = 0;
  }
  gtk_label_set_text (self->toast_label, text);
  gtk_revealer_set_reveal_child (self->toast_revealer, TRUE);
  self->toast_hide_id = g_timeout_add_seconds (2, toast_hide_cb, self);
}

static gboolean
reload_document_idle (gpointer user_data)
{
  FwWindow *self = FW_WINDOW (user_data);
  self->reload_debounce_id = 0;

  /* A failed attempt leaves the window empty (file_path NULL) but
     keeps its reload target: the next change at that path reopens
     (#47). A user-initiated open that fails leaves no target and no
     watch, so this only re-engages after an auto-reload failure. */
  const char *target =
    self->file_path ? self->file_path : self->reload_target_path;
  if (!target)
    return G_SOURCE_REMOVE;

  /* fw_window_open_file frees self->file_path early — copy first. */
  g_autofree char *path = g_strdup (target);
  FW_TRACE_WINDOW ("auto-reload: '%s'", path);
  /* An auto-reload open that fails must not kill the watch: the
     failure path re-arms the monitor for this same path and stays
     quiet until the next change (#47). */
  self->reload_in_progress = TRUE;
  fw_window_open_file (self, path);
  self->reload_in_progress = FALSE;
  /* Only celebrate when something actually opened: a reload of a file
   * that no longer parses drops the window to the empty page, and
   * "Document updated" over an error dialog was a lie. */
  if (self->document || self->reflow_doc)
    fw_window_show_toast (self, "Document updated");
  return G_SOURCE_REMOVE;
}

static void
on_file_monitor_changed (GFileMonitor      *monitor,
                         GFile             *file,
                         GFile             *other_file,
                         GFileMonitorEvent  event,
                         gpointer           user_data)
{
  (void) monitor; (void) file; (void) other_file;
  FwWindow *self = FW_WINDOW (user_data);

  /* CHANGES_DONE_HINT fires when the writer finishes (after the inotify
   * close-write equivalent). CREATED covers atomic-rename editors that
   * unlink+create rather than write in place. Both events trigger a
   * debounced reload — multiple events in quick succession (LaTeX often
   * writes auxiliary files in the same directory) collapse to a single
   * reload that runs after a 200 ms quiet window. */
  if (event != G_FILE_MONITOR_EVENT_CHANGES_DONE_HINT &&
      event != G_FILE_MONITOR_EVENT_CREATED)
    return;

  if (self->reload_debounce_id)
    g_source_remove (self->reload_debounce_id);
  self->reload_debounce_id = g_timeout_add (200, reload_document_idle, self);
}

static void
fw_window_stop_monitor (FwWindow *self)
{
  if (self->reload_debounce_id) {
    g_source_remove (self->reload_debounce_id);
    self->reload_debounce_id = 0;
  }
  if (self->file_monitor) {
    g_signal_handlers_disconnect_by_func (self->file_monitor,
                                          on_file_monitor_changed, self);
    g_file_monitor_cancel (self->file_monitor);
    g_clear_object (&self->file_monitor);
  }
}

static void
fw_window_start_monitor (FwWindow *self, const char *path)
{
  if (!path)
    return;
  g_autoptr (GFile) gfile = g_file_new_for_path (path);
  g_autoptr (GError) error = NULL;
  /* WATCH_HARD_LINKS makes inotify track the inode, so atomic-rename
   * patterns (write-to-tmp, rename-over) still produce events. */
  GFileMonitor *m = g_file_monitor_file (gfile,
                                          G_FILE_MONITOR_WATCH_HARD_LINKS,
                                          NULL, &error);
  if (!m) {
    g_warning ("auto-reload: could not watch '%s': %s",
               path, error ? error->message : "(null)");
    return;
  }
  self->file_monitor = m;
  g_signal_connect (m, "changed",
                    G_CALLBACK (on_file_monitor_changed), self);
}

/* ── Open file ────────────────────────────────────────────────────── */

static void
fw_window_close_active_document (FwWindow *self)
{
  /* Tear down whichever pipeline is active so the next open starts
   * from a clean slate. Both branches are safe to no-op when nothing
   * is loaded. */
  if (self->cache) {
    FW_TRACE_MEM ("closing previous doc: cache=%p doc=%p",
                  (void *) self->cache, (void *) self->document);
    fw_cache_stop (self->cache);
    g_clear_object (&self->cache);
  }
  if (self->document)
    g_signal_handlers_disconnect_by_data (self->document, self);
  g_clear_object (&self->document);

  /* Detach the view and the UI state that points at the old document,
   * so a failed open (or plain close) can't leave the old document's
   * surfaces, search binding, or TOCs alive behind the dialog. */
  if (self->view)
    fw_view_set_document (self->view, NULL, NULL);
  fw_search_set_document (self->search, NULL);
  /* Drop the reflow document and clear the WebView's search state
   * BEFORE the label update: the label reads the live hit count, so a
   * stale reflow count must be gone by the time it runs. The session
   * password dies with its document (#83). */
  g_clear_pointer (&self->doc_password, g_free);
  g_clear_object (&self->reflow_doc);
  if (self->webview)
    fw_webview_clear_search (self->webview);
  if (self->search_entry)
    gtk_editable_set_text (GTK_EDITABLE (self->search_entry), "");
  update_search_count_label (self);
  fw_sidebar_set_toc (self->sidebar, NULL);
  fw_reflow_sidebar_set_toc (self->reflow_sidebar, NULL);

  if (self->webview) {
    /* Clear the WebView's content and drop the image/resource-table
     * refs so the next document doesn't pick up stale URIs. */
    fw_webview_load_html (self->webview, "<html><body></body></html>",
                          NULL, NULL);
  }

  g_clear_pointer (&self->file_path, g_free);

  /* The window is back to the empty state: bare titlebar + gated
     actions (#77). */
  fw_window_update_header_visible (self);
  fw_window_update_actions_enabled (self);
}

/* Resolve the reading-theme setting (following the system light/dark
 * preference when set to "system") to CSS colors. The dark theme is
 * Kanagawa Dragon-flavored. */
static void
reading_theme_colors (FwWindow *self,
                      const char **fg, const char **bg, const char **link)
{
  int theme = g_settings_get_enum (self->settings, "reading-theme");
  if (theme == 0)  /* system */
    theme = fw_theme_get_dark (fw_theme_get_default ())
              ? 3 : 1;
  switch (theme) {
    case 2:  *fg = "#5b4636"; *bg = "#f4ecd8"; *link = "#8a5a2b"; break; /* sepia */
    case 3:  *fg = "#c5c9c5"; *bg = "#181616"; *link = "#8ba4b0"; break; /* Kanagawa dark */
    default: *fg = "#1a1a1a"; *bg = "#fdfdfb"; *link = "#1a5fb4"; break; /* light */
  }
}

/* Push the current reading typography + theme onto the WebView. No-op
 * unless an EPUB is showing through the WebView. fw_webview_set_reading_style
 * queues until the load finishes, so this is safe to call right after
 * load_html. */
static void
apply_reading_style (FwWindow *self)
{
  if (!self->reflow_doc || !self->webview)
    return;

  g_autofree char *family = g_settings_get_string (self->settings,
                                                   "reading-font-family");
  g_autofree char *mono   = g_settings_get_string (self->settings,
                                                   "reading-monospace-family");
  /* Empty family leaves the stylesheet's serif default (Crimson Pro). */
  g_autofree char *body_css = (family && *family)
    ? g_strdup_printf ("'%s', Georgia, serif", family) : NULL;
  g_autofree char *mono_css = (mono && *mono)
    ? g_strdup_printf ("'%s', monospace", mono) : NULL;

  const char *fg, *bg, *link;
  reading_theme_colors (self, &fg, &bg, &link);

  FwReadingStyle style = {
    .body_font    = body_css,
    .mono_font    = mono_css,
    .font_size_pt = g_settings_get_double (self->settings, "reading-font-size"),
    .line_height  = g_settings_get_double (self->settings, "reading-line-height"),
    .fg = fg, .bg = bg, .link = link,
  };
  fw_webview_set_reading_style (self->webview, &style);
  fw_webview_set_publisher_styles (self->webview,
    g_settings_get_boolean (self->settings, "publisher-styles"));

  /* Dark reading themes need publisher-CSS color transformation so an
   * author's light inner-container backgrounds don't glare (see
   * fw_webview_set_dark_transform). Resolve "system" against the desktop
   * preference, matching reading_theme_colors. */
  int rt = g_settings_get_enum (self->settings, "reading-theme");
  gboolean dark = (rt == 0)
    ? fw_theme_get_dark (fw_theme_get_default ())
    : (rt == 3);
  fw_webview_set_dark_transform (self->webview, dark);
}

static void
on_reading_style_changed (GSettings *settings, const char *key,
                          gpointer user_data)
{
  (void) settings; (void) key;
  apply_reading_style (FW_WINDOW (user_data));
}

static void
on_reading_dark_changed (GObject *theme, GParamSpec *pspec,
                         gpointer user_data)
{
  (void) theme; (void) pspec;
  FwWindow *self = FW_WINDOW (user_data);
  /* Only the "system" theme tracks the desktop dark preference. */
  if (g_settings_get_enum (self->settings, "reading-theme") == 0)
    apply_reading_style (self);
}

static gboolean
fw_window_open_reflow (FwWindow *self, const char *path)
{
  g_autoptr (GError) error = NULL;
  FwReflowDocument *doc = fw_reflow_document_new_for_path (path, &error);
  if (!doc) {
    /* Reflow refused — return FALSE quietly so fw_window_open_file
     * can fall through to the fixed-layout MuPDF backend (which
     * handles EPUB / FB2 / MOBI / AZW3 acceptably even if the
     * reflow port doesn't yet). The fixed-layout path's own alert
     * dialog covers final failures. */
    return FALSE;
  }

  /* Every reflow backend now produces HTML for the WebView (Phase 17.5
   * retired the native block-model renderer). Convert and load; if a
   * backend can't produce HTML, bail so fw_window_open_file falls
   * through to the fixed-layout MuPDF backend. */
  g_autofree char *html  = NULL;
  GHashTable     *images = NULL;
  g_autoptr (GError) html_err = NULL;
  if (!self->webview ||
      !fw_reflow_document_produce_html (doc,
                                        fw_webview_get_doc_id (self->webview),
                                        &html, &images, &html_err)) {
    if (html_err)
      g_warning ("produce_html failed: %s", html_err->message);
    g_object_unref (doc);
    return FALSE;
  }

  self->reflow_doc = doc;
  self->file_path  = g_strdup (path);
  g_clear_pointer (&self->reload_target_path, g_free);

  /* Reflow windows have no fixed-layout document: Print stays
     disabled, Reload is available (#45, #50). */
  fw_window_update_actions_enabled (self);

  fw_webview_load_html (self->webview, html, images,
                        fw_reflow_document_get_resources (doc));
  apply_reading_style (self);        /* font + theme; queues until load */
  if (images)
    g_hash_table_unref (images);     /* fw_webview_load_html took a ref */

  if (self->content_stack)
    gtk_stack_set_visible_child_name (self->content_stack, "webview");

  g_autofree char *basename = g_path_get_basename (path);
  gtk_label_set_text (self->title_label, basename);
  gtk_widget_set_tooltip_text (GTK_WIDGET (self->title_label), path);

  /* Reflow view doesn't expose page-count or zoom — the shared
   * helper hides the fixed-layout chrome and shows the progress
   * label; swap the page-nav arrows from vertical (scroll) to
   * horizontal (page-turn) glyphs below. */
  if (self->reflow_page_label) {
    /* Reflow has no fixed pages; this slot carries the reading
     * percentage instead (updated by the webview's progress-changed
     * signal). Starts at 0% until the page's first position report. */
    gtk_label_set_text (self->reflow_page_label, "0%");
  }
  fw_window_update_header_visible (self);
  if (self->prev_page_button) {
    gtk_button_set_icon_name (self->prev_page_button, "go-previous-symbolic");
    gtk_widget_set_tooltip_text (GTK_WIDGET (self->prev_page_button),
                                 "Previous page (Left, Page Up)");
  }
  if (self->next_page_button) {
    gtk_button_set_icon_name (self->next_page_button, "go-next-symbolic");
    gtk_widget_set_tooltip_text (GTK_WIDGET (self->next_page_button),
                                 "Next page (Right, Page Down)");
  }

  /* Swap the sidebar to the reflow variant and feed it the TOC model. */
  fw_sidebar_set_toc (self->sidebar, NULL);
  if (self->sidebar_scroll)
    gtk_scrolled_window_set_child (self->sidebar_scroll,
                                    GTK_WIDGET (self->reflow_sidebar));
  fw_reflow_sidebar_set_toc (self->reflow_sidebar,
                             fw_reflow_document_get_toc (self->reflow_doc));

  /* Restore reading position. The WebView restore queues internally if
   * the page hasn't finished loading, so this is safe to call before
   * load-finished (FwWebView). */
  FwDocumentState *saved = fw_state_load (path);
  if (saved) {
    if (saved->webview_pos)
      fw_webview_restore_position (self->webview, saved->webview_pos);
    fw_document_state_free (saved);
  }

  /* No file-monitor on the reflow path (fixed-layout has had one since
   * v0.21; reflow parity is tracked as Phase 21 rank 1). State restore
   * above IS wired. */

  FW_TRACE_WINDOW ("open_file (reflow) done: '%s'", path);
  return TRUE;
}

/* A backend refined its page geometry after open (the CBR probe).
 * Relayout so the view adopts the corrected sizes, then re-apply
 * fit-width if we were tracking it — so an anomalous cover/spread no
 * longer determines the zoom for the whole book. */
static void
on_doc_geometry_changed (FwDocument *doc, gpointer user_data)
{
  (void) doc;
  FwWindow *self = FW_WINDOW (user_data);
  if (!self->view)
    return;

  fw_view_set_zoom (self->view, self->zoom);  /* forces recompute_layout */

  if (self->fit_width_active && self->scroll) {
    int vw = gtk_widget_get_width (GTK_WIDGET (self->scroll));
    if (vw > 0) {
      set_zoom (self, fw_view_fit_width_zoom (self->view, vw));
      self->fit_width_active = TRUE;  /* set_zoom cleared it */
    }
  }
}

void
fw_window_open_file (FwWindow *self, const char *path)
{
  g_return_if_fail (FW_IS_WINDOW (self));
  g_return_if_fail (path != NULL);

  FW_TRACE_WINDOW ("open_file: '%s'", path);

  /* Save state of previous document before switching */
  fw_window_save_state (self);
  self->state_saved = FALSE;   /* the next document's state is unsaved */

  /* New document → clear navigation history */
  if (self->nav_back)    g_array_set_size (self->nav_back, 0);
  if (self->nav_forward) g_array_set_size (self->nav_forward, 0);

  /* Stop watching the old file before tearing it down — avoids spurious
   * change events firing on the path we're about to swap. */
  fw_window_stop_monitor (self);

  /* Tear down whichever pipeline was active. */
  fw_window_close_active_document (self);

  /* Reflow path — TXT / FB2 / EPUB / MOBI handled natively. If
   * reflow refuses (e.g. corrupt file, KF8 hybrid we don't yet
   * understand), fall through to the fixed-layout MuPDF backend
   * which can also read these formats. The "Render as Fixed Pages"
   * toggle (prefer-fixed-layout) forces that fall-through up front. */
  gboolean prefer_fixed = self->settings &&
    g_settings_get_boolean (self->settings, "prefer-fixed-layout");
  /* The bypass applies only when the format actually has a fixed
   * backend: routing TXT / Markdown / .fb2.zip at MuPDF under
   * prefer-fixed-layout used to fail the open and drop the window to
   * empty (those formats are reflow-only). */
  if (!prefer_fixed || !fw_format_has_fixed (path)) {
    if (fw_reflow_path_is_supported (path)) {
      if (fw_window_open_reflow (self, path))
        return;
    }
  }

  /* Open new document (fixed-layout backend). An encrypted document
   * prompts for a session-only password and retries (#83): the wrong
   * password re-prompts, cancel falls through to the empty state.
   * Auto-reload reuses the stored password for the same path without
   * prompting; a password change falls back into the prompt. */
  g_autoptr (GError) error = NULL;
  const char *try_pw = (self->doc_password &&
                        g_strcmp0 (self->doc_password, "") != 0)
    ? self->doc_password : NULL;
  self->document = try_pw
    ? fw_document_new_for_path_with_password (path, try_pw, &error)
    : fw_document_new_for_path (path, &error);
  while (!self->document &&
         error && error->domain == FW_DOCUMENT_ERROR &&
         error->code == FW_DOCUMENT_ERROR_PASSWORD_REQUIRED) {
    g_clear_error (&error);
    g_clear_pointer (&self->doc_password, g_free);
    char *entered = prompt_document_password (self, try_pw != NULL);
    try_pw = entered;
    if (!entered)
      break;   /* user cancelled: fall to the empty state below */
    self->document =
      fw_document_new_for_path_with_password (path, entered, &error);
    g_free (entered);
  }
  if (self->document && try_pw) {
    /* Session-only reuse for this window's current document. */
    g_clear_pointer (&self->doc_password, g_free);
    self->doc_password = g_strdup (try_pw);
  }

  if (!self->document) {
    /* close_active_document already detached the old document, so the
     * window must follow it to the empty page: leaving the "document"
     * stack child visible would keep painting a view with no document
     * behind the error dialog. */
    gtk_toggle_button_set_active (self->search_toggle, FALSE);
    if (self->content_stack)
      gtk_stack_set_visible_child_name (self->content_stack, "empty");
    gtk_label_set_text (self->title_label, "Framework");
    gtk_widget_set_tooltip_text (GTK_WIDGET (self->title_label), NULL);
    fw_window_update_header_visible (self);
    fw_window_update_actions_enabled (self);
    /* Reflow chrome must reset too: the closed document may have been
     * an EPUB (auto-reload of a file that stopped parsing is exactly
     * this path), and a stale "N%" label and turn-page arrows would
     * otherwise sit over the empty page. */
    if (self->reflow_page_label)
      gtk_widget_set_visible (GTK_WIDGET (self->reflow_page_label), FALSE);
    if (self->prev_page_button) {
      gtk_button_set_icon_name (self->prev_page_button, "go-up-symbolic");
      gtk_widget_set_tooltip_text (GTK_WIDGET (self->prev_page_button),
                                   "Previous page (Page Up)");
    }
    if (self->next_page_button) {
      gtk_button_set_icon_name (self->next_page_button, "go-down-symbolic");
      gtk_widget_set_tooltip_text (GTK_WIDGET (self->next_page_button),
                                   "Next page (Page Down)");
    }
    if (self->reload_in_progress) {
      /* Auto-reload of a file that is momentarily invalid (an editor
         mid-write): keep the success toast suppressed, do not stack a
         modal per filesystem event, and KEEP WATCHING the same path so
         the next valid replacement reopens automatically (#47). */
      FW_TRACE_WINDOW ("auto-reload failed; re-arming the watch: '%s'",
                       path);
      g_free (self->reload_target_path);
      self->reload_target_path = g_strdup (path);
      fw_window_start_monitor (self, path);
      fw_window_show_toast (self, "Reload failed — waiting for changes");
    } else {
      /* A user-initiated open that fails ends the auto-reload lane:
         the empty window is theirs, not a wait-for-changes state. */
      g_clear_pointer (&self->reload_target_path, g_free);
      GtkAlertDialog *dlg =
        gtk_alert_dialog_new ("%s", "Cannot Open Document");
      gtk_alert_dialog_set_detail (dlg, error->message);
      gtk_alert_dialog_show (dlg, GTK_WINDOW (self));
      g_object_unref (dlg);
    }
    /* Nothing is open: document-backed actions must be disabled. */
    fw_window_update_actions_enabled (self);
    return;
  }

  self->file_path = g_strdup (path);
  g_clear_pointer (&self->reload_target_path, g_free);

  /* Start watching the new file for changes — auto-reload on
   * recompile (LaTeX, Typst, anything that rewrites the same path). */
  fw_window_start_monitor (self, self->file_path);

  /* Switch from empty state to the document view. */
  if (self->content_stack)
    gtk_stack_set_visible_child_name (self->content_stack, "document");

  /* Restore the fixed-layout sidebar in case we just switched away
   * from a reflow document. */
  if (self->sidebar_scroll)
    gtk_scrolled_window_set_child (self->sidebar_scroll,
                                    GTK_WIDGET (self->sidebar));

  /* Restore the fixed-layout header chrome. */
  if (self->page_entry)
    gtk_widget_set_visible (GTK_WIDGET (self->page_entry), TRUE);
  if (self->reflow_page_label)
    gtk_widget_set_visible (GTK_WIDGET (self->reflow_page_label), FALSE);
  if (self->zoom_entry) {
    gtk_widget_set_visible (GTK_WIDGET (self->zoom_entry),     TRUE);
    gtk_widget_set_visible (GTK_WIDGET (self->zoom_in_button), TRUE);
    gtk_widget_set_visible (GTK_WIDGET (self->zoom_out_button),TRUE);
  }
  if (self->prev_page_button) {
    gtk_button_set_icon_name (self->prev_page_button, "go-up-symbolic");
    gtk_widget_set_tooltip_text (GTK_WIDGET (self->prev_page_button),
                                 "Previous page (Page Up)");
  }
  if (self->next_page_button) {
    gtk_button_set_icon_name (self->next_page_button, "go-down-symbolic");
    gtk_widget_set_tooltip_text (GTK_WIDGET (self->next_page_button),
                                 "Next page (Page Down)");
  }

  /* Update title */
  g_autofree char *basename = g_path_get_basename (path);
  gtk_label_set_text (self->title_label, basename);
  gtk_widget_set_tooltip_text (GTK_WIDGET (self->title_label), path);

  /* Document-backed actions (Print, Reload) follow the open state. */
  fw_window_update_actions_enabled (self);

  /* Load saved state for this document */
  FwDocumentState *saved = fw_state_load (path);

  /* Configure view */
  self->cache = fw_cache_new (self->document, GTK_WIDGET (self->view));
  fw_cache_set_scale_factor (self->cache,
    gtk_widget_get_scale_factor (GTK_WIDGET (self)));
  fw_view_set_document (self->view, self->document, self->cache);

  /* Some backends (CBR) refine their page sizes after open via a
   * background probe. Relayout and re-fit when that lands. Disconnect
   * on close because the probe may keep the document alive. */
  g_signal_connect (self->document, "geometry-changed",
                    G_CALLBACK (on_doc_geometry_changed), self);

  /* Hand the new document to search; clear any prior query. */
  fw_search_set_document (self->search, self->document);
  fw_view_set_search (self->view, self->search);
  if (self->search_entry)
    gtk_editable_set_text (GTK_EDITABLE (self->search_entry), "");
  update_search_count_label (self);

  /* Apply saved zoom or default to fit-width.
   * set_zoom() already calls fw_cache_start() internally — do NOT call
   * fw_cache_start() again here.  A redundant call bumps the generation
   * counter, making the workers that set_zoom() just submitted stale.
   * For DjVu (serialized rendering), this means the first visible pages
   * sit in the "stale" queue and never produce surfaces until the user
   * scrolls, which is the "pages don't render on open" bug. */
  if (saved) {
    self->rotation = saved->rotation;
    /* Tell the view directly (NOT via the set_rotation helper: that
     * bumps the cache generation, and set_zoom below does its own
     * fw_cache_start — a second call here would stale the workers
     * set_zoom just submitted). Without this, the view lays out with
     * the previous document's rotation while the cache renders the
     * saved one. */
    fw_view_set_rotation (self->view, saved->rotation);
    set_zoom (self, saved->zoom_level);
    /* Resume fit tracking from the persisted mode so fit-width /
     * fit-page keep following window resizes after a reopen. Older
     * state entries always say "fit-width" (the old hardcoded save),
     * which restores exactly the behavior those saves were written
     * under; "webview" entries reaching the fixed-layout path leave
     * manual zoom. */
    if (g_strcmp0 (saved->zoom_mode, "fit-width") == 0)
      self->fit_width_active = TRUE;
    else if (g_strcmp0 (saved->zoom_mode, "fit-page") == 0)
      self->fit_page_active = TRUE;
    self->current_page = saved->page;
  } else {
    /* A document with no saved state starts upright: self->rotation and
     * the view's rotation carry over from whatever was open (or from a
     * Ctrl+R pressed in an empty window) otherwise. Reset BEFORE
     * set_zoom: set_zoom starts the cache at self->rotation, and a
     * stale rotation here would submit rotated renders into an
     * upright layout. */
    self->rotation = 0;
    fw_view_set_rotation (self->view, 0);
    set_zoom (self, 1.0);
    self->current_page = 0;
  }

  update_page_entry (self);

  /* Defer scroll position restore (and fit-width for new docs) until
   * the scrolled window has a real allocation. */
  if (saved) {
    /* Store the scroll fraction to restore after layout */
    self->_restore_scroll = saved->scroll_position;
    self->_restore_pending = TRUE;
    gtk_widget_add_tick_callback (GTK_WIDGET (self->scroll),
                                  restore_state_tick, self, NULL);
    fw_document_state_free (saved);
  } else {
    self->_restore_pending = FALSE;
    gtk_widget_add_tick_callback (GTK_WIDGET (self->scroll),
                                  apply_fit_width_tick, self, NULL);
  }

  FW_TRACE_WINDOW ("open_file done: zoom=%.2f page=%d restore=%s",
                    self->zoom, self->current_page,
                    self->_restore_pending ? "yes" : "no");

  /* Load TOC into sidebar */
  FwTocNode *toc = fw_document_get_toc (self->document);
  fw_sidebar_set_toc (self->sidebar, toc);
  fw_toc_node_free (toc);

  /* Restore the full fixed-layout header + honest action gates (#77):
     construction starts the window bare, so every open must re-apply. */
  fw_window_update_header_visible (self);
  fw_window_update_actions_enabled (self);
}

/* ── GObject boilerplate ──────────────────────────────────────────── */

static void
fw_window_save_state (FwWindow *self)
{
  if (!self->file_path)
    return;

  /* Reflow path (every ebook format): persist the cached reading
   * position from the WebView. */
  if (self->reflow_doc != NULL && self->webview) {
    const char *pos = fw_webview_get_cached_position (self->webview);
    FwDocumentState state = {
      .page            = 0,
      .scroll_position = 0,
      .zoom_level      = 1.0,
      .zoom_mode       = (char *) "webview",
      .rotation        = 0,
      .webview_pos     = (char *) pos,
    };
    fw_state_save (self->file_path, &state);
    return;
  }

  if (!self->document)
    return;

  /* Get current page and scroll position from the view */
  int page = self->view ? fw_view_get_current_page (self->view) : 0;

  double scroll_frac = 0;
  GtkAdjustment *vadj = gtk_scrolled_window_get_vadjustment (self->scroll);
  if (vadj) {
    double upper = gtk_adjustment_get_upper (vadj);
    if (upper > 0)
      scroll_frac = gtk_adjustment_get_value (vadj) / upper;
  }

  FwDocumentState state = {
    .page            = page,
    .scroll_position = scroll_frac,
    .zoom_level      = self->zoom,
    /* Persist the real mode so a reopen can resume fit-width /
     * fit-page resize tracking (this used to hardcode "fit-width",
     * silently ending that tracking for manual-zoom readers). */
    .zoom_mode       = self->fit_page_active  ? (char *) "fit-page"
                     : self->fit_width_active ? (char *) "fit-width"
                                              : (char *) "manual",
    .rotation        = self->rotation,
  };

  fw_state_save (self->file_path, &state);
}

static void
fw_window_dispose (GObject *object)
{
  FwWindow *self = FW_WINDOW (object);

  if (!self->state_saved)
    fw_window_save_state (self);
  fw_window_stop_monitor (self);
  g_clear_pointer (&self->reload_target_path, g_free);

  if (self->toast_hide_id) {
    g_source_remove (self->toast_hide_id);
    self->toast_hide_id = 0;
  }

  if (self->resize_recompute_id) {
    g_source_remove (self->resize_recompute_id);
    self->resize_recompute_id = 0;
  }

  FwTheme *theme = fw_theme_get_default ();
  if (theme)
    g_signal_handlers_disconnect_by_data (theme, self);
  if (self->settings) {
    g_signal_handlers_disconnect_by_data (self->settings, self);
    g_clear_object (&self->settings);
  }

  /* Disconnect view from document/cache FIRST — the view holds refs to both,
   * and GTK widget teardown order is unpredictable. Without this, the cache
   * refcount never reaches zero during window dispose. */
  if (self->view) {
    fw_view_set_search (self->view, NULL);
    fw_view_set_document (self->view, NULL, NULL);
  }
  if (self->search) {
    g_signal_handlers_disconnect_by_data (self->search, self);
    fw_search_set_document (self->search, NULL);
    g_clear_object (&self->search);
  }

  if (self->cache) {
    FW_TRACE_MEM ("window dispose: stopping cache=%p", (void *) self->cache);
    fw_cache_stop (self->cache);
    g_clear_object (&self->cache);
  }
  FW_TRACE_MEM ("window dispose: clearing doc=%p path='%s'",
                (void *) self->document,
                self->file_path ? self->file_path : "(null)");
  if (self->document)
    g_signal_handlers_disconnect_by_data (self->document, self);
  g_clear_object (&self->document);
  g_clear_object (&self->reflow_doc);
  if (self->sidebar)
    g_signal_handlers_disconnect_by_data (self->sidebar, self);
  if (self->reflow_sidebar)
    g_signal_handlers_disconnect_by_data (self->reflow_sidebar, self);
  g_clear_object (&self->sidebar);
  g_clear_object (&self->reflow_sidebar);
  g_clear_pointer (&self->file_path, g_free);
  g_clear_pointer (&self->nav_back,    g_array_unref);
  g_clear_pointer (&self->nav_forward, g_array_unref);

  G_OBJECT_CLASS (fw_window_parent_class)->dispose (object);
}

static void
fw_window_class_init (FwWindowClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  object_class->constructed = fw_window_constructed;
  object_class->dispose     = fw_window_dispose;
}

static void
fw_window_init (FwWindow *self)
{
  (void) self;
}

FwWindow *
fw_window_new (FwApplication *app)
{
  return g_object_new (FW_TYPE_WINDOW,
                       "application", app,
                       NULL);
}
