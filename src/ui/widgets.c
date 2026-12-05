#include "ui/widgets.h"

static GtkWidget *label_with_class(const char *text, const char *cls)
{
    GtkWidget *l = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_style_context_add_class(gtk_widget_get_style_context(l), cls);
    return l;
}

GtkWidget *kc_page_new(const char *title, const char *subtitle, GtkWidget **content)
{
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(box), "kc-page");
    gtk_container_add(GTK_CONTAINER(box), label_with_class(title, "kc-title"));
    if (subtitle)
        gtk_container_add(GTK_CONTAINER(box), label_with_class(subtitle, "kc-subtitle"));
    gtk_container_add(GTK_CONTAINER(scroll), box);
    *content = box;
    return scroll;
}

GtkWidget *kc_card_new(const char *title, GtkWidget **body)
{
    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(card), "kc-card");
    if (title)
        gtk_container_add(GTK_CONTAINER(card), label_with_class(title, "kc-card-title"));
    *body = card;
    return card;
}

GtkWidget *kc_row_new(const char *label, GtkWidget *value)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *l = gtk_label_new(label);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(l), "kc-key");
    gtk_box_pack_start(GTK_BOX(row), l, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(row), value, TRUE, TRUE, 0);
    return row;
}

GtkWidget *kc_value_new(const char *text)
{
    GtkWidget *l = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(l), 1);
    gtk_label_set_selectable(GTK_LABEL(l), TRUE);
    gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
    gtk_widget_set_can_focus(l, FALSE);
    return l;
}

GtkWidget *kc_hint_new(const char *text)
{
    return label_with_class(text, "kc-hint");
}

GCancellable *kc_widget_cancellable(GtkWidget *w)
{
    GCancellable *c = g_object_get_data(G_OBJECT(w), "kc-cancellable");
    if (!c) {
        c = g_cancellable_new();
        g_object_set_data_full(G_OBJECT(w), "kc-cancellable", c, g_object_unref);
        g_signal_connect_swapped(w, "destroy", G_CALLBACK(g_cancellable_cancel), c);
    }
    return c;
}

static GtkWindow *toplevel(GtkWidget *w)
{
    GtkWidget *top = w ? gtk_widget_get_toplevel(w) : NULL;
    return GTK_IS_WINDOW(top) ? GTK_WINDOW(top) : NULL;
}

gboolean kc_confirm(GtkWidget *from, const char *primary, const char *secondary,
                    const char *accept, gboolean destructive)
{
    GtkWidget *d = gtk_message_dialog_new(toplevel(from), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
                                          GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE, "%s", primary);
    if (secondary)
        gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(d), "%s", secondary);
    gtk_dialog_add_button(GTK_DIALOG(d), "_Cancel", GTK_RESPONSE_CANCEL);
    GtkWidget *ok = gtk_dialog_add_button(GTK_DIALOG(d), accept, GTK_RESPONSE_ACCEPT);
    gtk_style_context_add_class(gtk_widget_get_style_context(ok),
                                destructive ? "destructive-action" : "suggested-action");
    gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_CANCEL);
    gboolean yes = gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT;
    gtk_widget_destroy(d);
    return yes;
}

void kc_show_error(GtkWidget *from, const char *primary, const char *secondary)
{
    GtkWidget *d = gtk_message_dialog_new(toplevel(from), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
                                          GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "%s", primary);
    if (secondary)
        gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(d), "%s", secondary);
    g_signal_connect(d, "response", G_CALLBACK(gtk_widget_destroy), NULL);
    gtk_widget_show(d);
}

/* --- kc_run_with_log ----------------------------------------------------- */

typedef struct {
    GtkWidget *from;        /* ref held */
    GtkWidget *dialog;
    GtkTextBuffer *buf;
    GtkWidget *view, *status, *close;
    GDataInputStream *in;
    GSubprocess *proc;
    gboolean running;
    GtkWindow *parent;      /* ref held while running */
    gulong parent_close;
    KcRunDone done;
    gpointer data;
} Run;

static void run_free(Run *r)
{
    g_clear_object(&r->in);
    g_clear_object(&r->proc);
    g_object_unref(r->from);
    g_free(r);
}

static void append(Run *r, const char *text)
{
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(r->buf, &end);
    gtk_text_buffer_insert(r->buf, &end, text, -1);
    gtk_text_buffer_get_end_iter(r->buf, &end);
    GtkTextMark *mark = gtk_text_buffer_create_mark(r->buf, NULL, &end, FALSE);
    gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(r->view), mark);
    gtk_text_buffer_delete_mark(r->buf, mark);
}

static void finish(Run *r, int status)
{
    r->running = FALSE;
    if (r->parent) {
        g_signal_handler_disconnect(r->parent, r->parent_close);
        g_clear_object(&r->parent);
    }
    /* pkexec: 126 = authentication dismissed or refused, 127 = not authorised. */
    const char *msg = status == 0 ? "Done."
                    : status == 126 || status == 127 ? "Cancelled: no permission was given."
                    : "Failed. The output above says why.";
    gtk_label_set_text(GTK_LABEL(r->status), msg);
    gtk_widget_set_sensitive(r->close, TRUE);
    gtk_widget_grab_focus(r->close);
    if (r->done)
        r->done(r->from, status, r->data);
}

static void waited(GObject *src, GAsyncResult *res, gpointer user)
{
    Run *r = user;
    int status = -1;
    if (g_subprocess_wait_finish(r->proc, res, NULL) && g_subprocess_get_if_exited(r->proc))
        status = g_subprocess_get_exit_status(r->proc);
    finish(r, status);
}

static void read_line(GObject *src, GAsyncResult *res, gpointer user)
{
    Run *r = user;
    gsize len;
    g_autofree char *line = g_data_input_stream_read_line_finish_utf8(r->in, res, &len, NULL);
    if (line) {
        append(r, line);
        append(r, "\n");
        g_data_input_stream_read_line_async(r->in, G_PRIORITY_DEFAULT, NULL, read_line, r);
    } else {
        g_subprocess_wait_async(r->proc, NULL, waited, r);
    }
}

static gboolean block_close_while_running(GtkWidget *w, GdkEvent *e, gpointer user)
{
    return ((Run *)user)->running;  /* never leave pacman half-done unattended */
}

static void run_closed(GtkDialog *d, int response, gpointer user)
{
    Run *r = user;
    if (r->running)
        return;
    gtk_widget_destroy(GTK_WIDGET(d));
    run_free(r);
}

void kc_run_with_log(GtkWidget *from, const char *title, char **argv, KcRunDone done, gpointer data)
{
    Run *r = g_new0(Run, 1);
    r->from = g_object_ref(from);
    r->done = done;
    r->data = data;

    r->dialog = gtk_dialog_new_with_buttons(title, toplevel(from),
                                            GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
                                            NULL, NULL);
    gtk_window_set_default_size(GTK_WINDOW(r->dialog), 640, 380);
    r->close = gtk_dialog_add_button(GTK_DIALOG(r->dialog), "_Close", GTK_RESPONSE_CLOSE);
    gtk_widget_set_sensitive(r->close, FALSE);

    GtkWidget *area = gtk_dialog_get_content_area(GTK_DIALOG(r->dialog));
    gtk_container_set_border_width(GTK_CONTAINER(area), 12);
    gtk_box_set_spacing(GTK_BOX(area), 8);
    g_autofree char *cmd = g_strjoinv(" ", argv);
    GtkWidget *cmd_label = kc_hint_new(cmd);
    gtk_label_set_selectable(GTK_LABEL(cmd_label), TRUE);
    gtk_container_add(GTK_CONTAINER(area), cmd_label);

    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_widget_set_vexpand(scroll, TRUE);
    r->view = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(r->view), FALSE);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(r->view), TRUE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(r->view), GTK_WRAP_CHAR);
    r->buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(r->view));
    gtk_container_add(GTK_CONTAINER(scroll), r->view);
    gtk_container_add(GTK_CONTAINER(area), scroll);

    r->status = gtk_label_new("Running… your password may be asked for.");
    gtk_label_set_xalign(GTK_LABEL(r->status), 0);
    gtk_container_add(GTK_CONTAINER(area), r->status);

    g_signal_connect(r->dialog, "delete-event", G_CALLBACK(block_close_while_running), r);
    g_signal_connect(r->dialog, "response", G_CALLBACK(run_closed), r);
    gtk_widget_show_all(r->dialog);

    g_autoptr(GError) error = NULL;
    r->proc = g_subprocess_newv((const char *const *)argv,
                                G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_MERGE, &error);
    if (!r->proc) {
        append(r, error->message);
        finish(r, -1);
        return;
    }
    r->running = TRUE;
    /* Closing the main window would destroy this dialog mid-run. */
    r->parent = toplevel(from);
    if (r->parent) {
        g_object_ref(r->parent);
        r->parent_close = g_signal_connect(r->parent, "delete-event", G_CALLBACK(block_close_while_running), r);
    }
    r->in = g_data_input_stream_new(g_subprocess_get_stdout_pipe(r->proc));
    g_data_input_stream_read_line_async(r->in, G_PRIORITY_DEFAULT, NULL, read_line, r);
}

gboolean kc_launch(GtkWidget *from, const char *const *argv)
{
    g_autoptr(GError) error = NULL;
    g_autoptr(GSubprocess) p = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_NONE, &error);
    if (!p) {
        kc_show_error(from, "Could not start the program", error->message);
        return FALSE;
    }
    return TRUE;
}

void kc_destroy_child(GtkWidget *w, gpointer unused)
{
    gtk_widget_destroy(w);
}

char *kc_size(guint64 bytes)
{
    return g_format_size_full(bytes, G_FORMAT_SIZE_IEC_UNITS);
}
