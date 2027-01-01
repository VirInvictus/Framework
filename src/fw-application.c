/* fw-application.c
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "fw-config.h"
#include "fw-application.h"
#include "fw-format.h"
#include "fw-window.h"
#include "fw-state.h"
#include "fw-fonts.h"
#include "fw-theme.h"

struct _FwApplication {
  GtkApplication parent_instance;
};

G_DEFINE_FINAL_TYPE (FwApplication, fw_application, GTK_TYPE_APPLICATION)

static void
fw_application_open (GApplication  *app,
                     GFile        **files,
                     int            n_files,
                     const char    *hint)
{
  (void) hint;

  for (int i = 0; i < n_files; i++) {
    FwWindow *win = fw_window_new (FW_APPLICATION (app));
    g_autofree char *path = g_file_get_path (files[i]);
    if (path)
      fw_window_open_file (win, path);
    gtk_window_present (GTK_WINDOW (win));
  }
}

static void
fw_application_activate (GApplication *app)
{
  FwWindow *win = fw_window_new (FW_APPLICATION (app));
  gtk_window_present (GTK_WINDOW (win));
}

static void
open_file_cb (GObject *source, GAsyncResult *result, gpointer user_data)
{
  GtkFileDialog *dialog = GTK_FILE_DIALOG (source);
  g_autoptr (FwWindow) origin = FW_WINDOW (user_data);

  g_autoptr (GFile) file = gtk_file_dialog_open_finish (dialog, result, NULL);
  if (!file)
    return;  /* user cancelled */

  g_autofree char *path = g_file_get_path (file);
  if (!path) {
    /* Non-local URI (remote share, portal-exported sandbox file):
       say so instead of silently doing nothing (#77). */
    g_autofree char *uri = g_file_get_uri (file);
    GtkWindow *win = gtk_application_get_active_window (
      GTK_APPLICATION (g_application_get_default ()));
    if (win) {
      g_autofree char *detail = g_strdup_printf (
        "%s is not a local file; Framework reads local documents only.",
        uri ? uri : "The selected location");
      GtkAlertDialog *dlg = gtk_alert_dialog_new (
        "%s", "Cannot open remote location");
      gtk_alert_dialog_set_detail (dlg, detail);
      gtk_alert_dialog_show (dlg, win);
      g_object_unref (dlg);
    }
    return;
  }

  /* The chooser can outlive the window that raised it (the user opened
   * another Framework window or closed this one mid-pick). Honor the
   * initiating window while it is still attached to the application;
   * only once it has been destroyed fall back to the active window. */
  GtkWindow *win = GTK_WINDOW (origin);
  if (!gtk_window_get_application (win)) {
    FwApplication *app = FW_APPLICATION (g_application_get_default ());
    win = gtk_application_get_active_window (GTK_APPLICATION (app));
  }
  if (win && FW_IS_WINDOW (win))
    fw_window_open_file (FW_WINDOW (win), path);
}

static void
open_action (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  (void) action;
  (void) parameter;

  FwApplication *self = FW_APPLICATION (user_data);
  GtkWindow *win = gtk_application_get_active_window (GTK_APPLICATION (self));

  if (!win)
    return;

  /* gtk_file_dialog_open does not take ownership of the dialog; keep
   * it alive only for this call (the async callback reads the finished
   * result off the source object, not off this instance). */
  g_autoptr (GtkFileDialog) dialog = gtk_file_dialog_new ();
  gtk_file_dialog_set_title (dialog, "Open Document");

  GtkFileFilter *filter = gtk_file_filter_new ();
  gtk_file_filter_set_name (filter, "Supported Documents");
  /* The format table (fw-format.h) is the one list of supported
   * suffixes and MIME associations; the chooser reads its union and
   * nothing else. */
  for (const char *const *mime = fw_format_all_mimes (); *mime; mime++)
    gtk_file_filter_add_mime_type (filter, *mime);
  for (const char *const *pat = fw_format_all_patterns (); *pat; pat++)
    gtk_file_filter_add_pattern (filter, *pat);

  /* "All Files" fallback: a misnamed or uppercase-suffixed file the
     pattern filter greys out can still be picked and routed (#77). */
  GtkFileFilter *all = gtk_file_filter_new ();
  gtk_file_filter_set_name (all, "All Files");
  gtk_file_filter_add_pattern (all, "*");

  GListStore *filters = g_list_store_new (GTK_TYPE_FILE_FILTER);
  g_list_store_append (filters, filter);
  g_list_store_append (filters, all);
  gtk_file_dialog_set_filters (dialog, G_LIST_MODEL (filters));
  gtk_file_dialog_set_default_filter (dialog, filter);

  g_object_unref (filter);
  g_object_unref (filters);

  gtk_file_dialog_open (dialog, win, NULL,
                        (GAsyncReadyCallback) open_file_cb,
                        g_object_ref (win));
}

static void
quit_action (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
  (void) action;
  (void) parameter;
  /* Close each window rather than calling g_application_quit directly:
   * g_application_quit returns straight from the main loop without
   * emitting close-request, so per-document state (reading position,
   * zoom, rotation) never gets saved.  gtk_window_close fires
   * close-request — where fw_window saves state — and once the last
   * window is gone the application auto-quits (nothing holds it). */
  GtkApplication *app = GTK_APPLICATION (user_data);
  GList *windows = g_list_copy (gtk_application_get_windows (app));
  for (GList *l = windows; l; l = l->next)
    gtk_window_close (GTK_WINDOW (l->data));
  g_list_free (windows);
}

static void
fw_application_startup (GApplication *app)
{
  G_APPLICATION_CLASS (fw_application_parent_class)->startup (app);

  /* Register bundled reading fonts with FontConfig before any view
   * widget tries to resolve a font family. Must happen before window
   * construction so the CSS provider's first load sees them. */
  fw_fonts_register ();

  /* Install the owned stylesheet + portal-driven dark/light theming
   * (the libadwaita replacement, v0.80.0). A display exists here
   * (post chain-up), which the CSS providers need. */
  fw_theme_install ();

  /* Prune stale state entries */
  fw_state_init ();

  /* Actions */
  static const GActionEntry entries[] = {
    { .name = "open", .activate = open_action },
    { .name = "quit", .activate = quit_action },
  };
  g_action_map_add_action_entries (G_ACTION_MAP (app), entries,
                                   G_N_ELEMENTS (entries), app);

  /* Accelerators — registered here because the app object is needed */
  struct { const char *action; const char *accels[4]; } shortcuts[] = {
    { "app.open",            { "<Control>o", NULL } },
    { "app.quit",            { "<Control>q", NULL } },
    { "win.zoom-in",         { "<Control>plus", "<Control>equal", NULL } },
    { "win.zoom-out",        { "<Control>minus", NULL } },
    { "win.zoom-actual",     { "<Control>0", NULL } },
    { "win.zoom-fit-width",  { "<Control>1", NULL } },
    { "win.zoom-fit-page",   { "<Control>2", NULL } },
    { "win.next-page",       { "Page_Down", NULL } },
    { "win.prev-page",       { "Page_Up", NULL } },
    { "win.first-page",      { "Home", "<Control>Home", NULL } },
    { "win.last-page",       { "End", "<Control>End", NULL } },
    { "win.toggle-sidebar",  { "F9", NULL } },
    { "win.reading-ruler",   { "F8", NULL } },
    { "win.loupe",           { "F7", NULL } },
    { "win.crop-margins",    { "F6", NULL } },
    { "win.manga-mode",      { "F4", NULL } },
    { "win.webtoon-mode",    { "F5", NULL } },
    { "win.facing-pages",    { "F10", NULL } },
    { "win.fullscreen",      { "F11", NULL } },
    { "win.toggle-chrome",   { "F12", NULL } },
    { "win.find",            { "<Control>f", NULL } },
    { "win.find-next",       { "F3", NULL } },
    { "win.find-prev",       { "<Shift>F3", NULL } },
    { "win.nav-back",        { "<Alt>Left", NULL } },
    { "win.nav-forward",     { "<Alt>Right", NULL } },
    { "win.go-to-page",      { "<Control>g", NULL } },
    { "win.invert-colors",   { "<Control>i", NULL } },
    { "win.rotate-cw",       { "<Control>r", NULL } },
    { "win.rotate-ccw",      { "<Control><Shift>r", NULL } },
    { "win.close",           { "<Control>w", NULL } },
    { "win.copy",            { "<Control>c", NULL } },
    { "win.print",            { "<Control>p", NULL } },
    { "win.reload",           { "<Control><Shift>o", NULL } },
    { "win.show-help-overlay",{ "<Control>question", "F1", NULL } },
  };
  for (size_t i = 0; i < G_N_ELEMENTS (shortcuts); i++)
    gtk_application_set_accels_for_action (GTK_APPLICATION (app),
                                            shortcuts[i].action,
                                            shortcuts[i].accels);
}

static void
fw_application_class_init (FwApplicationClass *klass)
{
  GApplicationClass *app_class = G_APPLICATION_CLASS (klass);
  app_class->activate = fw_application_activate;
  app_class->open     = fw_application_open;
  app_class->startup  = fw_application_startup;
}

static void
fw_application_init (FwApplication *self)
{
  (void) self;
}

FwApplication *
fw_application_new (void)
{
  return g_object_new (FW_TYPE_APPLICATION,
                       "application-id", APP_ID,
                       "flags", G_APPLICATION_HANDLES_OPEN,
                       NULL);
}
