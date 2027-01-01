/* regress-webview-anchor.c — Regression net for the position-reporter
 * anchor pick, the position-restore policy, and the reflow Home jump.
 *
 * History: the reflow position reporter picks an [id] element as the
 * restore anchor. Without a rendered-box guard, our own injected reading
 * stylesheet — <style id=fw-reading-css> in head, non-rendered,
 * rect.top always 0 — always won the pick, so every saved position
 * carried that anchor and every restore scrolled back to the top of the
 * document (pinned 2026-09-16 by requiring r.height > 0). The pick then
 * meant "first id at or below the viewport top": in an id-sparse chapter
 * that element can be the NEXT chapter's heading several screens below
 * the fold, and because restore preferred the anchor over the saved
 * scroll offset, a plain close/reopen skipped most of a chapter
 * (2026-12-20). The pick now requires the box to intersect the viewport,
 * saves the document height, and restore prefers the exact saved offset
 * whenever the layout is unchanged, honors a resolvable anchor under
 * relayout, and distrusts a legacy anchor that disagrees wildly with the
 * saved offset. Home in reflow mode now scrolls to the absolute document
 * start instead of a spine-0 element that TXT/Markdown/FB2 never emit.
 *
 * The JS executes inside a real WebKitWebView. Without a display
 * (headless CI until the display job lands) gtk_init_check fails and the
 * integration cases skip; the guard's shape is additionally pinned by
 * source inspection so the regression cannot return silently.
 * G_TEST_SRCDIR resolves the source tree; a bare run falls back to ./src
 * relative to the working directory.
 */

#include "fw-webview.h"

#include <jsc/jsc.h>
#include <json-glib/json-glib.h>
#include <webkit/webkit.h>
#include <glib.h>
#include <math.h>

static gboolean have_display;

static char *
source_path (const char *relative)
{
  const char *srcdir = g_getenv ("G_TEST_SRCDIR");
  if (srcdir && srcdir[0])
    return g_build_filename (srcdir, relative, NULL);
  return g_strdup (relative);
}

/* ── Source inspection (runs everywhere) ──────────────────────────── */

static void
test_position_reporter_requires_rendered_box (void)
{
  g_autofree char *path = source_path ("src/fw-webview.c");
  g_autofree char *text = NULL;

  if (!g_file_test (path, G_FILE_TEST_IS_REGULAR))
    {
      g_test_skip ("src/fw-webview.c not found (run via meson test)");
      return;
    }
  if (!g_file_get_contents (path, &text, NULL, NULL))
    {
      g_test_fail ();
      g_test_message ("could not read src/fw-webview.c");
      return;
    }

  g_test_message ("the anchor pick must require a rendered box that "
                  "intersects the viewport");
  if (!strstr (text, "r.top >= 0 && r.top < window.innerHeight &&"
                     " r.bottom > 0 && r.height > 0"))
    {
      g_test_fail ();
      g_test_message ("viewport-intersection guard missing from the "
                      "position reporter; restores can skip ahead to "
                      "the next chapter again");
    }

  g_test_message ("the below-the-fold pick must stay gone");
  if (strstr (text, "if (r.top >= 0 && r.height > 0)"))
    {
      g_test_fail ();
      g_test_message ("unguarded (top >= 0 only) anchor pick "
                      "reintroduced");
    }
}

/* The reflow Home jump: the window action must use the absolute
 * scroll_to_start helper, not a spine-0 anchor that TXT/Markdown/FB2
 * never emit.  The integration cases exercise the helper on exactly
 * such a document; this pin keeps the window wiring honest too, which
 * the helper-level tests cannot see. */
static void
test_home_wiring_uses_scroll_to_start (void)
{
  g_autofree char *path = source_path ("src/fw-window.c");
  g_autofree char *text = NULL;

  if (!g_file_test (path, G_FILE_TEST_IS_REGULAR))
    {
      g_test_skip ("src/fw-window.c not found (run via meson test)");
      return;
    }
  if (!g_file_get_contents (path, &text, NULL, NULL))
    {
      g_test_fail ();
      g_test_message ("could not read src/fw-window.c");
      return;
    }

  if (!strstr (text, "fw_webview_scroll_to_start (w->webview);"))
    {
      g_test_fail ();
      g_test_message ("act_first_page's reflow branch must call "
                      "fw_webview_scroll_to_start");
    }
  if (strstr (text, "fw_webview_scroll_to_anchor (w->webview, \"spine-0\");"))
    {
      g_test_fail ();
      g_test_message ("the spine-0 anchor jump returned: TXT/Markdown/"
                      "FB2 have no spine-0, Home would stop working");
    }
}

/* ── WebKit integration harness (needs a display) ─────────────────── */

typedef struct {
  GMainLoop *loop;
  char     **out;
} EvalCtx;

static void
on_eval_done (GObject *source, GAsyncResult *res, gpointer data)
{
  EvalCtx *ctx = data;
  GError *err = NULL;
  JSCValue *v = webkit_web_view_evaluate_javascript_finish (
    WEBKIT_WEB_VIEW (source), res, &err);
  if (v)
    {
      *ctx->out = g_strdup (jsc_value_to_string (v));
      g_object_unref (v);
    }
  if (err)
    {
      g_test_message ("evaluate_javascript failed: %s", err->message);
      g_error_free (err);
    }
  g_main_loop_quit (ctx->loop);
}

/* Run one JS snippet and return its ToString() result, pumping the
 * default main context until the async evaluation answers. */
static char *
eval_js (FwWebView *view, const char *js)
{
  char *result = NULL;
  EvalCtx ctx = { g_main_loop_new (g_main_context_default (), FALSE),
                  &result };
  webkit_web_view_evaluate_javascript (
    fw_webview_get_web_view (view), js, -1, NULL, NULL, NULL,
    on_eval_done, &ctx);
  g_main_loop_run (ctx.loop);
  g_main_loop_unref (ctx.loop);
  return result;
}

/* Pump the main loop until fn says yes or timeout_ms elapses. */
static gboolean
wait_until (GSourceFunc fn, gpointer data, guint timeout_ms)
{
  GTimer *t = g_timer_new ();
  GMainContext *mc = g_main_context_default ();
  while (g_timer_elapsed (t, NULL) < timeout_ms / 1000.0)
    {
      if (fn (data))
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

static void
on_load_done_set_flag (FwWebView *view, gpointer user_data)
{
  (void) view;
  *(gboolean *) user_data = TRUE;
}

/* Read the live scroll offset as a double. NaN on eval failure. */
static double
read_scroll_y (FwWebView *view)
{
  g_autofree char *s = eval_js (view, "String(window.scrollY)");
  if (!s)
    return (double) NAN;
  return g_ascii_strtod (s, NULL);
}

/* Build the synthetic stitched document: an id'd heading at the very
 * top, a long run of id-less paragraphs (so a full viewport can easily
 * sit between ids, the #53 shape), then chapter two under id spine-1.
 * Deliberately NO spine-0 wrapper: TXT/Markdown/FB2 emit none, which is
 * exactly the shape the old Home anchor jump silently failed on. */
static char *
build_fixture (void)
{
  GString *g = g_string_new ("<!DOCTYPE html><html><head></head><body>");
  g_string_append (g, "<h1 id=\"cover\">Cover heading</h1>");
  for (int i = 0; i < 240; i++)
    g_string_append_printf (g,
      "<p>Paragraph %d of the long id-less first chapter keeps flowing "
      "without any element carrying an id attribute at all.</p>", i);
  g_string_append (g, "<section id=\"spine-1\">Chapter two.</section>");
  /* Trailing filler so spine-1 is more than one viewport from the
   * document end: a scrollIntoView block:'start' on it must be able to
   * reach its top without clamping at max scroll. */
  for (int i = 0; i < 15; i++)
    g_string_append_printf (g,
      "<p>Trailing paragraph %d gives chapter two room below.</p>", i);
  g_string_append (g, "</body></html>");
  return g_string_free (g, FALSE);
}

/* A mapped window hosting one FwWebView with the fixture loaded. */
typedef struct {
  GtkWindow *window;
  FwWebView *view;      /* owned by the window */
  gboolean   load_done;
} Fixture;

static gboolean
fixture_loaded (gpointer p)
{
  Fixture *f = p;
  return f->load_done;
}

static Fixture *
fixture_new (void)
{
  Fixture *f = g_new0 (Fixture, 1);
  char *html = build_fixture ();

  f->window = GTK_WINDOW (gtk_window_new ());
  gtk_window_set_default_size (f->window, 800, 600);
  f->view = FW_WEBVIEW (fw_webview_new ());
  g_signal_connect (f->view, "load-done",
                    G_CALLBACK (on_load_done_set_flag), &f->load_done);
  gtk_window_set_child (f->window, GTK_WIDGET (f->view));
  gtk_window_present (f->window);

  fw_webview_load_html (f->view, html, NULL, NULL);
  g_free (html);

  if (!wait_until (fixture_loaded, f, 20000))
    {
      g_test_fail ();
      g_test_message ("fixture document never finished loading");
      return f;
    }
  /* The in-page snap runs at document end and again on load; give the
   * 200 ms debounce a beat so the first cached position exists. */
  g_usleep (600000);
  while (g_main_context_pending (g_main_context_default ()))
    g_main_context_iteration (g_main_context_default (), FALSE);
  return f;
}

static void
fixture_free (Fixture *f)
{
  if (!f)
    return;
  gtk_window_destroy (f->window);
  g_free (f);
}

/* Pull a string member out of the cached position JSON. NULL when the
 * member is absent, JSON null (no anchor picked), or unparsable. */
static char *
cached_member (FwWebView *view, const char *member)
{
  const char *json = fw_webview_get_cached_position (view);
  if (!json)
    return NULL;
  g_autoptr (JsonParser) parser = json_parser_new ();
  if (!json_parser_load_from_data (parser, json, -1, NULL))
    return NULL;
  JsonNode *root = json_parser_get_root (parser);
  if (!root || !JSON_NODE_HOLDS_OBJECT (root))
    return NULL;
  JsonNode *node = json_object_get_member (json_node_get_object (root),
                                           member);
  if (!node || !JSON_NODE_HOLDS_VALUE (node) ||
      json_node_get_value_type (node) != G_TYPE_STRING)
    return NULL;
  return g_strdup (json_node_get_string (node));
}

static double
cached_number (FwWebView *view, const char *member)
{
  const char *json = fw_webview_get_cached_position (view);
  if (!json)
    return (double) NAN;
  g_autoptr (JsonParser) parser = json_parser_new ();
  if (!json_parser_load_from_data (parser, json, -1, NULL))
    return (double) NAN;
  JsonNode *root = json_parser_get_root (parser);
  if (!root || !JSON_NODE_HOLDS_OBJECT (root))
    return (double) NAN;
  JsonNode *node = json_object_get_member (json_node_get_object (root),
                                           member);
  if (!node || !JSON_NODE_HOLDS_VALUE (node))
    return (double) NAN;
  GType vt = json_node_get_value_type (node);
  if (vt == G_TYPE_DOUBLE)
    return json_node_get_double (node);
  if (vt == G_TYPE_INT64)
    return (double) json_node_get_int (node);
  return (double) NAN;
}

typedef struct {
  FwWebView *view;
  double     target;
  double     tol;
} Settle;

static gboolean
scroll_settled (gpointer p)
{
  Settle *s = p;
  double y = read_scroll_y (s->view);
  return !isnan (y) && fabs (y - s->target) <= s->tol;
}

/* TRUE when the debounced in-page snap has observed the target offset
 * (the cached position's scroll_y reached it). */
static gboolean
cached_reaches (gpointer p)
{
  Settle *s = p;
  double y = cached_number (s->view, "scroll_y");
  return !isnan (y) && fabs (y - s->target) <= s->tol;
}

static gboolean
scroll_y_positive (gpointer user_data)
{
  return read_scroll_y (FW_WEBVIEW (user_data)) > 100.0;
}

static void
wait_scroll (FwWebView *view, double target, double tol, guint timeout_ms)
{
  Settle s = { view, target, tol };
  if (!wait_until (scroll_settled, &s, timeout_ms))
    {
      double y = read_scroll_y (view);
      g_test_fail ();
      g_test_message ("scroll never reached %.1f (observed %.1f, tol %.1f)",
                      target, y, tol);
    }
}

static void
spine1_document_top (FwWebView *view, double *out)
{
  g_autofree char *s = eval_js (view,
    "String(document.getElementById('spine-1').getBoundingClientRect().top"
    " + window.scrollY)");
  *out = s ? g_ascii_strtod (s, NULL) : (double) NAN;
}

/* ── Integration cases (skip without a display) ───────────────────── */

/* The load-time snap must pick the id'd heading that actually intersects
 * the viewport, not merely the first id in document order. */
static void
test_anchor_pick_intersecting (void)
{
  if (!have_display)
    {
      g_test_skip ("GTK display unavailable");
      return;
    }
  Fixture *f = fixture_new ();
  char *anchor = cached_member (f->view, "anchor");
  if (!anchor || g_strcmp0 (anchor, "cover") != 0)
    {
      g_test_fail ();
      g_test_message ("anchor at the top is %s, expected cover",
                      anchor ? anchor : "(null)");
    }
  g_free (anchor);
  fixture_free (f);
}

/* THE #53 shape: scrolled one viewport into an id-sparse chapter, the
 * next chapter's spine-1 heading sits far below the fold. The pick must
 * stay null and the restore must land back at the saved offset, not at
 * spine-1. */
static void
test_restore_no_offscreen_chapter_jump (void)
{
  if (!have_display)
    {
      g_test_skip ("GTK display unavailable");
      return;
    }
  Fixture *f = fixture_new ();

  g_autofree char *ih_s = eval_js (f->view, "String(window.innerHeight)");
  double inner_h = g_ascii_strtod (ih_s, NULL);
  g_assert_cmpfloat (inner_h, >, 0);

  g_autofree char *js = g_strdup_printf ("window.scrollTo(0, %.0f);",
                                         inner_h);
  g_free (eval_js (f->view, js));

  /* WebKit under a headless compositor scrolls the page (scrollY moves)
   * but never delivers the scroll event for a programmatic scroll, so
   * the debounced listener would never observe it here.  Real
   * interactive sessions do deliver it; drive the real listener
   * directly so the snap runs against the genuinely scrolled state. */
  g_free (eval_js (f->view, "window.dispatchEvent(new Event('scroll'));"));

  /* Wait for the debounced snap to observe the new offset. */
  Settle s = { f->view, inner_h, inner_h * 0.15 };
  if (!wait_until (cached_reaches, &s, 5000))
    {
      g_autofree char *live = eval_js (f->view,
        "String(window.scrollY) + '/' + document.scrollingElement.scrollHeight");
      const char *cached = fw_webview_get_cached_position (f->view);
      g_test_fail ();
      g_test_message ("cached position never observed the scrolled "
                      "offset (live scroll/height: %s; cached: %s)",
                      live ? live : "(eval failed)",
                      cached ? cached : "(none)");
      fixture_free (f);
      return;
    }
  double saved = cached_number (f->view, "scroll_y");
  g_assert_cmpfloat (fabs (saved - inner_h), <=, inner_h * 0.15);

  char *anchor = cached_member (f->view, "anchor");
  if (anchor && g_strcmp0 (anchor, "spine-1") == 0)
    {
      g_test_fail ();
      g_test_message ("anchor picked the below-the-fold next chapter "
                      "(spine-1); restores would skip ahead");
    }
  g_free (anchor);

  /* Restore through the real save/reopen path: same JSON, scroll reset
   * to the top first to prove the restore actually moves the page. */
  g_free (eval_js (f->view, "window.scrollTo(0, 0);"));
  const char *json = fw_webview_get_cached_position (f->view);
  fw_webview_restore_position (f->view, json);
  wait_scroll (f->view, saved, 2.0, 5000);

  double spine1 = 0;
  spine1_document_top (f->view, &spine1);
  double y = read_scroll_y (f->view);
  if (!isnan (spine1) && fabs (y - spine1) < inner_h)
    {
      g_test_fail ();
      g_test_message ("reopened at %.1f, next chapter sits at %.1f: the "
                      "skip-ahead regression is back", y, spine1);
    }
  fixture_free (f);
}

/* A legacy entry carries a below-the-fold anchor and no doc_height.
 * Restore must distrust the anchor when it disagrees with the saved
 * offset and land on the saved offset instead of skipping ahead. */
static void
test_restore_poisoned_legacy_anchor (void)
{
  if (!have_display)
    {
      g_test_skip ("GTK display unavailable");
      return;
    }
  Fixture *f = fixture_new ();
  fw_webview_restore_position (f->view,
                               "{\"anchor\":\"spine-1\",\"scroll_y\":545}");
  wait_scroll (f->view, 545.0, 5.0, 5000);
  double y = read_scroll_y (f->view);
  g_assert_cmpfloat (y, <, 1200);   /* stayed in chapter one */
  fixture_free (f);
}

/* A saved id that no longer resolves falls through to the saved offset. */
static void
test_restore_missing_id_fallback (void)
{
  if (!have_display)
    {
      g_test_skip ("GTK display unavailable");
      return;
    }
  Fixture *f = fixture_new ();
  fw_webview_restore_position (f->view,
                               "{\"anchor\":\"vanished-id\","
                               "\"scroll_y\":300}");
  wait_scroll (f->view, 300.0, 5.0, 5000);
  fixture_free (f);
}

/* Relayout (doc_height no longer matches): a resolvable, consistent
 * anchor drives the jump so the reader lands near their text. */
static void
test_restore_relayout_honors_anchor (void)
{
  if (!have_display)
    {
      g_test_skip ("GTK display unavailable");
      return;
    }
  Fixture *f = fixture_new ();
  double spine1 = 0;
  spine1_document_top (f->view, &spine1);
  g_assert_cmpfloat (spine1, >, 0);

  g_autofree char *json = g_strdup_printf (
    "{\"anchor\":\"spine-1\",\"scroll_y\":%.0f,\"doc_height\":999999}",
    spine1);
  fw_webview_restore_position (f->view, json);
  wait_scroll (f->view, spine1, 150.0, 5000);
  fixture_free (f);
}

/* Home (scroll_to_start) returns to the absolute document start. */
static void
test_home_goes_to_start (void)
{
  if (!have_display)
    {
      g_test_skip ("GTK display unavailable");
      return;
    }
  Fixture *f = fixture_new ();

  fw_webview_scroll_to_end (f->view);
  if (!wait_until (scroll_y_positive, f->view, 5000))
    {
      g_test_fail ();
      g_test_message ("scroll_to_end never moved the page");
      fixture_free (f);
      return;
    }

  fw_webview_scroll_to_start (f->view);
  wait_scroll (f->view, 0.0, 1.0, 5000);
  fixture_free (f);
}

/* Disposing the webview while the async remote-block filter compile is
 * still in flight must not touch the detached WebKitWebView (#73): the
 * callback sees the NULL web and bails. g_test makes criticals fatal,
 * so any G_IS_OBJECT complaint or use-after-free aborts this test. */
static void
test_dispose_before_filter_saved (void)
{
  if (!have_display)
    {
      g_test_skip ("GTK display unavailable");
      return;
    }

  FwWebView *view = FW_WEBVIEW (g_object_ref_sink (fw_webview_new ()));
  /* No pump between construction and dispose: the filter store save is
   * still pending when the widget goes away. */
  g_object_run_dispose (G_OBJECT (view));
  /* Give the queued callback its delivery tick (the save answers from
   * the on-disk compile cache after the first ever run; give a cold
   * compile up to ~10 s). */
  for (int i = 0; i < 100; i++)
    {
      while (g_main_context_pending (g_main_context_default ()))
        g_main_context_iteration (g_main_context_default (), FALSE);
      g_usleep (100000);
    }
  g_object_unref (view);
}

/* A jump queued for document A must not fire on document B (#73):
 * load_html drops the previous load's queued jumps, while a jump
 * queued after the new load_html still belongs to the new document. */
static void
test_load_html_clears_stale_pending (void)
{
  if (!have_display)
    {
      g_test_skip ("GTK display unavailable");
      return;
    }
  Fixture *f = fixture_new ();
  char *html = build_fixture ();

  /* Reload: load_done drops back to FALSE, so the End jump below
   * queues for the previous load generation. */
  fw_webview_load_html (f->view, html, NULL, NULL);
  fw_webview_scroll_to_end (f->view);
  /* The second load must drop that stale queued jump; the reader
     settles at the top, not at the bottom of the old document. */
  fw_webview_load_html (f->view, html, NULL, NULL);
  g_free (html);

  f->load_done = FALSE;
  if (!wait_until (fixture_loaded, f, 20000))
    {
      g_test_fail ();
      g_test_message ("final document never finished loading");
      fixture_free (f);
      return;
    }
  wait_scroll (f->view, 0.0, 100.0, 5000);
  fixture_free (f);
}

/* A Home arriving while the load is still pending queues up and lands
 * at the start once the document finishes. */
static void
test_home_queued_before_load (void)
{
  if (!have_display)
    {
      g_test_skip ("GTK display unavailable");
      return;
    }
  Fixture f0 = { NULL, NULL, FALSE };
  f0.window = GTK_WINDOW (gtk_window_new ());
  gtk_window_set_default_size (f0.window, 800, 600);
  f0.view = FW_WEBVIEW (fw_webview_new ());
  g_signal_connect (f0.view, "load-done",
                    G_CALLBACK (on_load_done_set_flag), &f0.load_done);
  gtk_window_set_child (f0.window, GTK_WIDGET (f0.view));
  gtk_window_present (f0.window);

  char *html = build_fixture ();
  fw_webview_load_html (f0.view, html, NULL, NULL);
  g_free (html);

  /* Home arrives while the load is still pending: must queue and fire
   * after FINISHED. */
  fw_webview_scroll_to_start (f0.view);

  if (!wait_until (fixture_loaded, &f0, 20000))
    {
      g_test_fail ();
      g_test_message ("fixture document never finished loading");
    }
  wait_scroll (f0.view, 0.0, 1.0, 5000);
  gtk_window_destroy (f0.window);
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);
  /* WebKit uses the program name for its sandboxed media-key directory;
   * with no prgname the bwrap bind source doesn't exist and every
   * WebKitWebView spawn dies mid-credentials (same workaround as
   * regress-window-seams). */
  g_set_prgname ("regress-webview-anchor");
  have_display = gtk_init_check ();
  g_test_add_func ("/regress/webview/position-reporter-rendered-box",
                   test_position_reporter_requires_rendered_box);
  g_test_add_func ("/regress/webview/home-wiring-uses-scroll-to-start",
                   test_home_wiring_uses_scroll_to_start);
  g_test_add_func ("/regress/webview/dispose-before-filter-saved",
                   test_dispose_before_filter_saved);
  g_test_add_func ("/regress/webview/load-html-clears-stale-pending",
                   test_load_html_clears_stale_pending);
  g_test_add_func ("/regress/webview/anchor-pick-intersecting",
                   test_anchor_pick_intersecting);
  g_test_add_func ("/regress/webview/restore-no-offscreen-chapter-jump",
                   test_restore_no_offscreen_chapter_jump);
  g_test_add_func ("/regress/webview/restore-poisoned-legacy-anchor",
                   test_restore_poisoned_legacy_anchor);
  g_test_add_func ("/regress/webview/restore-missing-id-fallback",
                   test_restore_missing_id_fallback);
  g_test_add_func ("/regress/webview/restore-relayout-honors-anchor",
                   test_restore_relayout_honors_anchor);
  g_test_add_func ("/regress/webview/home-goes-to-start",
                   test_home_goes_to_start);
  g_test_add_func ("/regress/webview/home-queued-before-load",
                   test_home_queued_before_load);
  return g_test_run ();
}
