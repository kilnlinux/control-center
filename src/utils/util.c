#include "utils/util.h"
#include <string.h>

char *kc_read_file(const char *path)
{
    char *text = NULL;
    return g_file_get_contents(path, &text, NULL, NULL) ? text : NULL;
}

char *kc_read_line(const char *path)
{
    char *text = kc_read_file(path);
    if (text)
        text[strcspn(text, "\n")] = '\0';
    return text;
}

typedef struct {
    KcCaptureFunc done;
    gpointer data;
} Capture;

static void capture_finished(GObject *source, GAsyncResult *res, gpointer user)
{
    Capture *c = user;
    GSubprocess *proc = G_SUBPROCESS(source);
    g_autofree char *out = NULL;
    g_autoptr(GError) error = NULL;

    if (!g_subprocess_communicate_utf8_finish(proc, res, &out, NULL, &error)) {
        if (!g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
            c->done(NULL, -1, error, c->data);
    } else {
        int status = g_subprocess_get_if_exited(proc) ? g_subprocess_get_exit_status(proc) : -1;
        c->done(out ? out : "", status, NULL, c->data);
    }
    g_object_unref(proc);
    g_free(c);
}

void kc_capture_async(const char *const *argv, GCancellable *cancel, KcCaptureFunc done, gpointer data)
{
    g_autoptr(GError) error = NULL;
    GSubprocess *proc = g_subprocess_newv(argv,
        G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_MERGE, &error);
    if (!proc) {
        done(NULL, -1, error, data);
        return;
    }
    Capture *c = g_new(Capture, 1);
    *c = (Capture){done, data};
    g_subprocess_communicate_utf8_async(proc, NULL, cancel, capture_finished, c);
}

gboolean kc_valid_package_name(const char *name)
{
    if (!name || !*name || name[0] == '-' || name[0] == '.')
        return FALSE;
    for (const char *p = name; *p; p++)
        if (!g_ascii_isalnum(*p) && !strchr("@._+-", *p))
            return FALSE;
    return TRUE;
}
