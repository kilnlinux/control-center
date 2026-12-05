#pragma once
#include <gtk/gtk.h>

/* A scrolling page with a title and subtitle; *content is the box to fill. */
GtkWidget *kc_page_new(const char *title, const char *subtitle, GtkWidget **content);

/* A titled card; *body is its vertical box. */
GtkWidget *kc_card_new(const char *title, GtkWidget **body);

/* "label ........ value" row, for cards. */
GtkWidget *kc_row_new(const char *label, GtkWidget *value);

/* Right-aligned, selectable value text. */
GtkWidget *kc_value_new(const char *text);

/* Small dimmed explanation that wraps. */
GtkWidget *kc_hint_new(const char *text);

/* Cancelled when `w` is destroyed, so async work never touches a dead page. */
GCancellable *kc_widget_cancellable(GtkWidget *w);

gboolean kc_confirm(GtkWidget *from, const char *primary, const char *secondary,
                    const char *accept, gboolean destructive);
void kc_show_error(GtkWidget *from, const char *primary, const char *secondary);

/* Run argv (no shell) in a dialog that shows its output as it comes.
 * done gets the exit status (-1: could not start). */
typedef void (*KcRunDone)(GtkWidget *from, int status, gpointer data);
void kc_run_with_log(GtkWidget *from, const char *title, char **argv, KcRunDone done, gpointer data);

/* Start a program without waiting for it. FALSE (and an error dialog) if it can't. */
gboolean kc_launch(GtkWidget *from, const char *const *argv);

/* GtkCallback that destroys each child of a container. */
void kc_destroy_child(GtkWidget *w, gpointer unused);

/* "1.2 GiB" */
char *kc_size(guint64 bytes);
