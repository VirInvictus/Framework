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

#include "minimal-pdf.h"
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

/* write_minimal_pdf comes from the shared minimal-pdf.h. */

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
  write_minimal_pdf (pdf, 1);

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
