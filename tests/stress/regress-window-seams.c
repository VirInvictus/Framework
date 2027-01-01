/* regress-window-seams.c — Regression net for the window-level action
 * seams (2026-12-20, #45 #47 #50).
 *
 * Print is a fixed-layout-only capability: genuinely DISABLED on empty
 * and reflow windows (the honest disable, not a silent no-op) and
 * enabled on fixed-layout ones. Reload is enabled for any open
 * document. The observables are the actions' enabled state; print
 * doubles as the "is a document alive" probe for the auto-reload
 * recovery net: a failed auto-reload must keep the file watch armed so
 * the next valid replacement at the same path reopens (#47), twice.
 *
 * Display requirements: the fixed-layout half runs under any GTK
 * display; the reflow half needs a display whose WebKit works —
 * WebKitGTK's modifier-key query needs a keyboard seat (headless
 * Wayland compositors have none, so the reflow half skips there), and
 * WebKit crashes inside GitHub Actions' docker containers even with a
 * seat (this net deliberately runs outside CI's Xvfb job; run it on a
 * desktop session or weston-for-seat environments).
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "fw-window.h"
#include "fw-webview.h"
#include "minimal-pdf.h"

#include <glib.h>
#include <glib/gstdio.h>
#include <webkit/webkit.h>

static gboolean have_display;

static void
pump_main (guint ms)
{
  gint64 deadline = g_get_monotonic_time () + (gint64) ms * 1000;
  GMainContext *mc = g_main_context_default ();
  while (g_get_monotonic_time () < deadline)
    {
      while (g_main_context_pending (mc))
        g_main_context_iteration (mc, FALSE);
      g_usleep (10000);
    }
}

static gboolean
window_action_enabled (FwWindow *win, const char *action)
{
  return g_action_group_get_action_enabled (G_ACTION_GROUP (win), action);
}

static gboolean
wait_window_action (FwWindow *win, const char *action, gboolean want,
                    guint timeout_ms)
{
  GTimer *t = g_timer_new ();
  GMainContext *mc = g_main_context_default ();
  while (g_timer_elapsed (t, NULL) < timeout_ms / 1000.0)
    {
      if (window_action_enabled (win, action) == want)
        {
          g_timer_destroy (t);
          return TRUE;
        }
      while (g_main_context_pending (mc))
        g_main_context_iteration (mc, FALSE);
      g_usleep (20000);
    }
  g_timer_destroy (t);
  return FALSE;
}

static GtkWidget *
find_widget (GtkWidget *root, GType type)
{
  if (G_TYPE_CHECK_INSTANCE_TYPE (root, type))
    return root;
  for (GtkWidget *child = gtk_widget_get_first_child (root); child;
       child = gtk_widget_get_next_sibling (child)) {
    GtkWidget *found = find_widget (child, type);
    if (found)
      return found;
  }
  return NULL;
}

static gboolean
window_consumes_arrow (FwWindow *win, guint key, GdkModifierType modifiers)
{
  g_autoptr (GListModel) controllers =
    gtk_widget_observe_controllers (GTK_WIDGET (win));
  for (guint i = 0; i < g_list_model_get_n_items (controllers); i++) {
    g_autoptr (GtkEventController) controller =
      g_list_model_get_item (controllers, i);
    if (g_strcmp0 (gtk_event_controller_get_name (controller),
                   "document-navigation") == 0) {
      gboolean handled = FALSE;
      g_signal_emit_by_name (controller, "key-pressed", key, 0, modifiers, &handled);
      return handled;
    }
  }
  g_assert_not_reached ();
}

static void
test_document_search (FwWindow *win, gboolean reflow)
{
  GtkWidget *content = gtk_window_get_child (GTK_WINDOW (win));
  GtkWidget *bar = gtk_widget_get_first_child (content);
  while (bar && !GTK_IS_SEARCH_BAR (bar))
    bar = gtk_widget_get_next_sibling (bar);
  g_assert_nonnull (bar);
  GtkWidget *entry = find_widget (bar, GTK_TYPE_SEARCH_ENTRY);
  g_assert_nonnull (entry);

  g_assert_true (window_action_enabled (win, "find"));
  g_assert_false (window_consumes_arrow (win, GDK_KEY_Left, GDK_ALT_MASK));
  g_assert_false (window_consumes_arrow (win, GDK_KEY_Right, GDK_ALT_MASK));
  g_action_group_activate_action (G_ACTION_GROUP (win), "find", NULL);
  pump_main (350);
  g_assert_true (gtk_widget_get_mapped (entry));
  GtkWidget *focus = gtk_window_get_focus (GTK_WINDOW (win));
  g_assert_nonnull (focus);
  g_assert_true (focus == entry || gtk_widget_is_ancestor (focus, entry));
  g_assert_false (window_consumes_arrow (win, GDK_KEY_Left, 0));
  g_assert_false (window_consumes_arrow (win, GDK_KEY_Right, GDK_CONTROL_MASK));

  if (reflow) {
    GtkWidget *widget = find_widget (content, FW_TYPE_WEBVIEW);
    g_assert_nonnull (widget);
    FwWebView *reader = FW_WEBVIEW (widget);
    WebKitWebView *web = fw_webview_get_web_view (reader);
    gint64 deadline = g_get_monotonic_time () + 5 * G_USEC_PER_SEC;
    while ((!webkit_web_view_get_uri (web) || webkit_web_view_is_loading (web)) &&
           g_get_monotonic_time () < deadline)
      pump_main (20);

    gtk_editable_set_text (GTK_EDITABLE (entry), "Plain reflow body");
    deadline = g_get_monotonic_time () + 5 * G_USEC_PER_SEC;
    while (fw_webview_get_hit_count (reader) == 0 &&
           g_get_monotonic_time () < deadline)
      pump_main (20);
    g_assert_cmpuint (fw_webview_get_hit_count (reader), ==, 1);
  }

  g_signal_emit_by_name (entry, "stop-search");
  g_assert_false (gtk_search_bar_get_search_mode (GTK_SEARCH_BAR (bar)));
}

/* ── Window action seams (#45, #47, #50 pins) ─────────────────────── *
 *
 * Print is a fixed-layout-only capability: it must be genuinely
 * DISABLED on empty and reflow windows (the honest disable, not a
 * silent no-op) and enabled on fixed-layout ones. Reload must be
 * enabled for any open document. The observables are the actions'
 * enabled state; print doubles as the "is a document alive" probe for
 * the auto-reload recovery net: a failed auto-reload must keep the
 * file watch armed so the next valid replacement reopens (#47). */

/* Empty-window pins + the fixed-layout open/close cycle + the #47
 * auto-reload recovery net: everything here is MuPDF-only and runs
 * under any GTK display, including CI's Xvfb job (which runs this path
 * with -p). */
static void
test_window_fixed_seams (void)
{
  if (!have_display) {
    g_test_skip ("GTK display unavailable");
    return;
  }

  FwWindow *win = FW_WINDOW (g_object_ref_sink (fw_window_new (NULL)));
  gtk_window_present (GTK_WINDOW (win));
  pump_main (200);

  /* Empty window: document-only actions disabled (#45, #77 gates). */
  g_assert_false (window_action_enabled (win, "print"));
  g_assert_false (window_action_enabled (win, "reload"));
  g_assert_false (window_action_enabled (win, "find"));
  g_assert_false (window_action_enabled (win, "properties"));
  g_assert_false (window_action_enabled (win, "save-attachments"));
  g_assert_false (window_consumes_arrow (win, GDK_KEY_Down, 0));

  g_autofree char *dir = g_dir_make_tmp ("fw-regress-winseam-XXXXXX", NULL);
  g_autofree char *pdf = g_build_filename (dir, "doc.pdf", NULL);

  /* Fixed-layout open: fixed actions enabled, reflow-only ones not. */
  write_minimal_pdf (pdf, 1);
  fw_window_open_file (win, pdf);
  pump_main (300);
  g_assert_true (window_action_enabled (win, "print"));
  g_assert_true (window_action_enabled (win, "reload"));
  g_assert_true (window_action_enabled (win, "properties"));
  g_assert_true (window_action_enabled (win, "save-attachments"));
  g_assert_true (window_action_enabled (win, "find"));
  test_document_search (win, FALSE);

  /* #47: the file watch must survive a failed auto-reload. Overwrite
     the PDF with garbage (an editor mid-write), and let the
     auto-reload drop the window to empty — then a valid replacement
     at the SAME path must reopen automatically, twice. */
  fw_window_open_file (win, pdf);
  pump_main (300);
  g_assert_true (window_action_enabled (win, "print"));

  /* The reload attempt on garbage makes MuPDF emit a warning through
     the backend's callback; this binary makes warnings fatal (g_test),
     so drop the always-fatal mask to the default for the failure
     cycles and restore it after. */
  GLogLevelFlags saved_fatal = g_log_set_always_fatal (G_LOG_FATAL_MASK);
  for (int cycle = 0; cycle < 2; cycle++)
    {
      g_assert_true (g_file_set_contents (pdf, "not a pdf", -1, NULL));
      if (!wait_window_action (win, "print", FALSE, 8000))
        {
          g_test_fail ();
          g_test_message ("cycle %d: auto-reload of garbage did not "
                          "drop the window to empty", cycle);
          break;
        }
      /* The stale monitor from before the failed attempt must still
         be armed: the next valid write reopens. */
      g_autofree char *tmp = g_strdup_printf ("%s.replacement", pdf);
      write_minimal_pdf (tmp, cycle + 1);
      g_assert_true (g_rename (tmp, pdf) == 0);
      if (!wait_window_action (win, "print", TRUE, 8000))
        {
          g_test_fail ();
          g_test_message ("cycle %d: the file watch died after the "
                          "failed auto-reload (#47)", cycle);
          break;
        }
    }
  g_log_set_always_fatal (saved_fatal);

  gtk_window_destroy (GTK_WINDOW (win));
  g_object_unref (win);
  (void) g_remove (pdf);
  g_rmdir (dir);
}

/* The WebKit half: Print honestly disabled on a reflow window while
 * Reload and Find stay available (#45), and reflow search. WebKit's
 * activity timer queries the display's keyboard seat when a WebView
 * exists, and a headless compositor announces no seat, so this path
 * runs on desktop sessions only (CI's Xvfb job covers the fixed path
 * above; WebKit crashes inside the Actions container). */
static void
test_window_reflow_seams (void)
{
  if (!have_display) {
    g_test_skip ("GTK display unavailable");
    return;
  }
  gboolean has_seat =
    gdk_display_get_default_seat (gdk_display_get_default ()) != NULL;
  if (!has_seat) {
    g_test_skip ("no keyboard seat on this display");
    return;
  }

  FwWindow *win = FW_WINDOW (g_object_ref_sink (fw_window_new (NULL)));
  gtk_window_present (GTK_WINDOW (win));
  pump_main (200);

  g_autofree char *dir = g_dir_make_tmp ("fw-regress-winseam-rf-XXXXXX", NULL);
  g_autofree char *txt = g_build_filename (dir, "doc.txt", NULL);
  g_assert_true (g_file_set_contents (txt,
    "# Seam fixture\n\nPlain reflow body.\n", -1, NULL));

  fw_window_open_file (win, txt);
  pump_main (300);
  g_assert_false (window_action_enabled (win, "print"));
  g_assert_true (window_action_enabled (win, "reload"));
  g_assert_true (window_action_enabled (win, "find"));
  g_assert_false (window_action_enabled (win, "save-attachments"));
  test_document_search (win, TRUE);

  gtk_window_destroy (GTK_WINDOW (win));
  g_object_unref (win);
  (void) g_remove (txt);
  g_rmdir (dir);
}


int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);
  /* WebKit uses the program name for its sandboxed media-key directory. */
  g_set_prgname ("regress-window-seams");

  /* fw_window_open_file round-trips state.json: isolate the state
     root before anything resolves it (same pattern as regress-phase20). */
  char *state_dir = g_dir_make_tmp ("fw-regress-seams-state-XXXXXX", NULL);
  g_assert_nonnull (state_dir);
  g_setenv ("XDG_DATA_HOME", state_dir, TRUE);
  g_setenv ("GSETTINGS_BACKEND", "memory", TRUE);

  have_display = gtk_init_check ();
  g_test_add_func ("/window/fixed-seams", test_window_fixed_seams);
  g_test_add_func ("/window/reflow-seams", test_window_reflow_seams);
  int status = g_test_run ();

  /* Remove the isolated state tree (framework/state.json under it):
   * a bare g_free leaked the /tmp directory on every run. */
  char *sub = g_build_filename (state_dir, "framework", NULL);
  char *json = g_build_filename (sub, "state.json", NULL);
  g_remove (json);
  g_rmdir (sub);
  g_rmdir (state_dir);
  g_free (json);
  g_free (sub);
  g_free (state_dir);
  return status;
}
