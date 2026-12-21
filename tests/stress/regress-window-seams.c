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
#include "minimal-pdf.h"

#include <glib.h>
#include <glib/gstdio.h>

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

/* ── Window action seams (#45, #47, #50 pins) ─────────────────────── *
 *
 * Print is a fixed-layout-only capability: it must be genuinely
 * DISABLED on empty and reflow windows (the honest disable, not a
 * silent no-op) and enabled on fixed-layout ones. Reload must be
 * enabled for any open document. The observables are the actions'
 * enabled state; print doubles as the "is a document alive" probe for
 * the auto-reload recovery net: a failed auto-reload must keep the
 * file watch armed so the next valid replacement reopens (#47). */

static void
test_window_print_reload_seams (void)
{
  if (!have_display) {
    g_test_skip ("GTK display unavailable");
    return;
  }

  FwWindow *win = FW_WINDOW (g_object_ref_sink (fw_window_new (NULL)));
  gtk_window_present (GTK_WINDOW (win));
  pump_main (200);

  /* Empty window: both actions disabled (#45). */
  g_assert_false (window_action_enabled (win, "print"));
  g_assert_false (window_action_enabled (win, "reload"));

  g_autofree char *dir = g_dir_make_tmp ("fw-regress-winseam-XXXXXX", NULL);
  g_autofree char *pdf = g_build_filename (dir, "doc.pdf", NULL);
  g_autofree char *txt = g_build_filename (dir, "doc.txt", NULL);
  g_assert_true (g_file_set_contents (txt,
    "# Seam fixture\n\nPlain reflow body.\n", -1, NULL));

  /* Fixed-layout open: both enabled. */
  write_minimal_pdf (pdf, 1);
  fw_window_open_file (win, pdf);
  pump_main (300);
  g_assert_true (window_action_enabled (win, "print"));
  g_assert_true (window_action_enabled (win, "reload"));

  /* Reflow open: Print honestly disabled, Reload available (#45).
   * WebKit's activity timer queries the display's keyboard seat when a
   * WebView exists, and a headless compositor announces no seat, so
   * this half of the pin needs a seat-capable display; the fixed-
   * layout half below runs anywhere. */
  gboolean has_seat =
    gdk_display_get_default_seat (gdk_display_get_default ()) != NULL;
  if (has_seat)
    {
      fw_window_open_file (win, txt);
      pump_main (300);
      g_assert_false (window_action_enabled (win, "print"));
      g_assert_true (window_action_enabled (win, "reload"));
    }
  else
    g_test_message ("reflow print-disable pin skipped: no keyboard seat "
                    "on this display");

  /* #47: the file watch must survive a failed auto-reload. Switch
     back to the PDF, overwrite it with garbage (an editor mid-write),
     and let the auto-reload drop the window to empty — then a valid
     replacement at the SAME path must reopen automatically, twice. */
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
  (void) g_remove (txt);
  g_rmdir (dir);
}


int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);

  /* fw_window_open_file round-trips state.json: isolate the state
     root before anything resolves it (same pattern as regress-phase20). */
  char *state_dir = g_dir_make_tmp ("fw-regress-seams-state-XXXXXX", NULL);
  g_assert_nonnull (state_dir);
  g_setenv ("XDG_DATA_HOME", state_dir, TRUE);

  have_display = gtk_init_check ();
  g_test_add_func ("/window/print-reload-seams",
                   test_window_print_reload_seams);
  int status = g_test_run ();

  g_free (state_dir);
  return status;
}
