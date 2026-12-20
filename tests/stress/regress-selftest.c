/* regress-selftest.c — Regression net for the headless smoke gate
 * (2026-12-20).
 *
 * `--self-test` is documented as display-free, but the probe called
 * gtk_init() (not gtk_init_check), so on a machine with neither X11
 * nor Wayland the process exited "Failed to open display" before ever
 * opening the document — the developer smoke gate failed before
 * exercising rendering. The probe now continues headless when GTK
 * cannot connect: the FwDocument/FwCache/GdkTexture path it drives
 * needs no display.
 *
 * This net spawns the real binary with the display environment
 * stripped (exactly the documented headless invocation) against a
 * generated one-page PDF, asserting the pass path (exit 0, "PASS")
 * and the missing-file path (exit 1, open diagnostic). Runs
 * everywhere; needs no display, no corpus.
 */

#include <glib.h>
#include <glib/gstdio.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

static const char *
selftest_bin (void)
{
  const char *bin = g_getenv ("FW_TEST_BIN");
  if (!bin || !*bin)
    g_error ("FW_TEST_BIN not set (run via meson test)");
  return bin;
}

/* Generate a valid one-page PDF (Helvetica text) with correct xref
 * offsets into `path`. MuPDF repairs broken xrefs, but a correct one
 * keeps the fixture honest. */
static void
write_minimal_pdf (const char *path)
{
  GString *g = g_string_new (NULL);
  guint offsets[5];
  int n = 0;

  g_string_append (g, "%PDF-1.4\n");

  struct { int num; const char *body; } objs[] = {
    { 1, "<< /Type /Catalog /Pages 2 0 R >>" },
    { 2, "<< /Type /Pages /Kids [3 0 R] /Count 1 >>" },
    { 3, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
         "/Contents 4 0 R /Resources << /Font << /F1 5 0 R >> >> >>" },
    { 4, "<< /Length 43 >>\nstream\nBT /F1 24 Tf 72 720 Td (fw) Tj ET\n"
         "endstream" },
    { 5, "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>" },
  };

  for (gsize i = 0; i < G_N_ELEMENTS (objs); i++) {
    offsets[n++] = g->len;
    g_string_append_printf (g, "%d 0 obj\n%s\nendobj\n",
                            objs[i].num, objs[i].body);
  }

  guint xref_off = g->len;
  g_string_append_printf (g, "xref\n0 %u\n", n + 1);
  g_string_append (g, "0000000000 65535 f \n");
  for (int i = 0; i < n; i++)
    g_string_append_printf (g, "%010u 00000 n \n", offsets[i]);
  g_string_append (g, "trailer\n<< /Size 6 /Root 1 0 R >>\n"
                      "startxref\n");
  g_string_append_printf (g, "%u\n%%%%EOF\n", xref_off);

  g_assert_true (g_file_set_contents (path, g->str, -1, NULL));
  g_string_free (g, TRUE);
}

/* Spawn the binary with every display variable stripped: the
 * documented headless invocation.  The status comes from a direct
 * waitpid in this process: g_subprocess's child-watch path reported a
 * bogus "killed by SIGHUP" for a child that provably never received
 * one (a handler installed before the first marker never fired), so
 * the raw status is taken at the source instead.  Returns exit status
 * + stderr. */
static int
run_selftest (const char *arg, char **out_stderr)
{
  int err_pipe[2];
  g_assert_cmpint (pipe (err_pipe), ==, 0);

  pid_t pid = fork ();
  g_assert_cmpint (pid, >=, 0);
  if (pid == 0)
    {
      /* Child: strip display vars, wire stderr to the pipe, exec. */
      g_unsetenv ("DISPLAY");
      g_unsetenv ("WAYLAND_DISPLAY");
      g_unsetenv ("GDK_BACKEND");
      dup2 (err_pipe[1], STDERR_FILENO);
      close (err_pipe[0]);
      close (err_pipe[1]);
      int devnull = open ("/dev/null", O_WRONLY);
      if (devnull >= 0) { dup2 (devnull, STDOUT_FILENO); close (devnull); }
      char *argv[4] = { (char *) selftest_bin (), (char *) "--self-test",
                        (char *) arg, NULL };
      execv (argv[0], argv);
      _exit (127);   /* exec failed */
    }
  close (err_pipe[1]);

  /* Read the child's stderr to EOF, then reap. */
  GString *err = g_string_new (NULL);
  char buf[4096];
  for (;;)
    {
      ssize_t n = read (err_pipe[0], buf, sizeof buf);
      if (n <= 0)
        break;
      g_string_append_len (err, buf, (gssize) n);
    }
  close (err_pipe[0]);

  int wait_status = 0;
  g_assert_cmpint (waitpid (pid, &wait_status, 0), ==, pid);
  if (out_stderr)
    *out_stderr = g_string_free (err, FALSE);
  else
    g_string_free (err, TRUE);
  return wait_status;
}

static void
test_selftest_valid_pdf_headless (void)
{
  g_autofree char *dir = g_dir_make_tmp ("fw-selftest-XXXXXX", NULL);
  g_autofree char *pdf = g_build_filename (dir, "fixture.pdf", NULL);
  write_minimal_pdf (pdf);

  char *stderr_buf = NULL;
  int status = run_selftest (pdf, &stderr_buf);
  g_autofree char *err = stderr_buf;

  g_assert_cmpint (WIFEXITED (status), ==, 1);
  g_assert_cmpint (WEXITSTATUS (status), ==, 0);
  g_assert_nonnull (strstr (err, "self-test: opening"));
  g_assert_nonnull (strstr (err, "self-test: PASS"));
  g_assert_nonnull (strstr (err, "no display available"));

  g_remove (pdf);
  g_rmdir (dir);
}

static void
test_selftest_missing_pdf (void)
{
  char *stderr_buf = NULL;
  int status = run_selftest ("/nonexistent/fw-selftest-missing.pdf",
                             &stderr_buf);
  g_autofree char *err = stderr_buf;

  if (!WIFEXITED (status))
    g_test_message ("child killed by signal %d; stderr=[%s]",
                    WTERMSIG (status), err ? err : "(null)");
  g_assert_cmpint (WIFEXITED (status), ==, 1);
  g_assert_cmpint (WEXITSTATUS (status), ==, 1);
  g_assert_nonnull (strstr (err, "self-test: open failed"));
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);
  g_test_add_func ("/regress/selftest/valid-pdf-headless",
                   test_selftest_valid_pdf_headless);
  g_test_add_func ("/regress/selftest/missing-pdf",
                   test_selftest_missing_pdf);
  return g_test_run ();
}
