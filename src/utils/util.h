#pragma once
#include <gio/gio.h>

/* File contents, or NULL if it can't be read. Free with g_free. */
char *kc_read_file(const char *path);

/* First line of a file with the trailing newline removed, or NULL. */
char *kc_read_line(const char *path);

/* Called with stdout (merged with stderr) and the exit status; output is
 * NULL and error set if the program could not run. Not called after the
 * cancellable is cancelled. */
typedef void (*KcCaptureFunc)(const char *output, int exit_status, GError *error, gpointer data);

/* Run argv (no shell) and collect its output without blocking. */
void kc_capture_async(const char *const *argv, GCancellable *cancel, KcCaptureFunc done, gpointer data);

/* pacman package-name rules (as kiln checks them): alphanumerics and
 * @._+-, not starting with - or . */
gboolean kc_valid_package_name(const char *name);
