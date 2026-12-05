#include "backends/pacman.h"
#include "pages/pages.h"
#include "ui/widgets.h"
#include "utils/util.h"
#include <string.h>

typedef struct {
    GtkWidget *page;
    GtkWidget *updates, *check, *update_now;
    GtkWidget *cache, *clean;
    GtkWidget *orphans, *remove_orphans;
    GPtrArray *orphan_list;
} Maint;

static void maint_free(gpointer p)
{
    Maint *m = p;
    g_clear_pointer(&m->orphan_list, g_ptr_array_unref);
    g_free(m);
}

/* --- updates ------------------------------------------------------------- */

static void updates_checked(const char *out, int status, GError *error, gpointer user)
{
    Maint *m = user;
    gtk_widget_set_sensitive(m->check, TRUE);
    if (error) {
        gtk_label_set_text(GTK_LABEL(m->updates), "checkupdates is missing (package pacman-contrib).");
        return;
    }
    g_autoptr(GPtrArray) names = kc_parse_update_lines(out);
    /* checkupdates: 0 = updates, 2 = none, anything else = it failed. */
    if (status == 2 || (status == 0 && names->len == 0)) {
        gtk_label_set_text(GTK_LABEL(m->updates), "Everything is up to date.");
    } else if (status == 0) {
        g_autofree char *s = g_strdup_printf("%u update%s available.", names->len, names->len == 1 ? "" : "s");
        gtk_label_set_text(GTK_LABEL(m->updates), s);
        g_ptr_array_add(names, NULL);
        g_autofree char *list = g_strjoinv(", ", (char **)names->pdata);
        gtk_widget_set_tooltip_text(m->updates, list);
    } else {
        g_autofree char *s = g_strdup_printf("Could not check: %s", g_strstrip((char *)out));
        gtk_label_set_text(GTK_LABEL(m->updates), s);
    }
}

static void on_check(Maint *m)
{
    gtk_widget_set_sensitive(m->check, FALSE);
    gtk_label_set_text(GTK_LABEL(m->updates), "Checking…");
    const char *argv[] = {"checkupdates", NULL};
    kc_capture_async(argv, kc_widget_cancellable(m->page), updates_checked, m);
}

/* pacman stays interactive on purpose: on Arch an update can ask questions
 * (replacements, conflicts) whose right answer isn't always the default. */
static void on_update_now(Maint *m)
{
    static const char *const terminals[][7] = {
        {"xfce4-terminal", "--hold", "-x", "sudo", "pacman", "-Syu", NULL},
        {"konsole", "--hold", "-e", "sudo", "pacman", "-Syu", NULL},
        {"gnome-terminal", "--", "sudo", "pacman", "-Syu", NULL},
        {"foot", "--hold", "sudo", "pacman", "-Syu", NULL},
        {"xterm", "-hold", "-e", "sudo", "pacman", "-Syu", NULL},
    };
    for (size_t i = 0; i < G_N_ELEMENTS(terminals); i++) {
        g_autofree char *path = g_find_program_in_path(terminals[i][0]);
        if (path) {
            kc_launch(m->page, terminals[i]);
            return;
        }
    }
    kc_show_error(m->page, "No terminal found", "Run “sudo pacman -Syu” in a terminal.");
}

/* --- package cache ------------------------------------------------------- */

static void cache_thread(GTask *task, gpointer src, gpointer data, GCancellable *c)
{
    guint64 *size = g_new(guint64, 1);
    *size = kc_pacman_cache_size();
    g_task_return_pointer(task, size, g_free);
}

static void cache_measured(GObject *src, GAsyncResult *res, gpointer user)
{
    g_autofree guint64 *size = g_task_propagate_pointer(G_TASK(res), NULL);
    if (g_cancellable_is_cancelled(g_task_get_cancellable(G_TASK(res))) || !size)
        return;
    Maint *m = user;
    g_autofree char *s = kc_size(*size);
    g_autofree char *text = g_strdup_printf("Downloaded packages take %s.", s);
    gtk_label_set_text(GTK_LABEL(m->cache), text);
}

static void measure_cache(Maint *m)
{
    GTask *task = g_task_new(m->page, kc_widget_cancellable(m->page), cache_measured, m);
    g_task_run_in_thread(task, cache_thread);
    g_object_unref(task);
}

static void cleaned(GtkWidget *from, int status, gpointer user)
{
    measure_cache(user);
}

static void cache_previewed(const char *out, int status, GError *error, gpointer user)
{
    Maint *m = user;
    gtk_widget_set_sensitive(m->clean, TRUE);
    if (error || status != 0) {
        kc_show_error(m->page, "Could not preview the cleanup",
                      error ? "paccache is missing (package pacman-contrib)." : out);
        return;
    }
    /* paccache -d ends with "==> finished dry run: N candidates (disk space saved: X)"
     * or "==> no candidate packages found for pruning". */
    g_auto(GStrv) lines = g_strsplit(g_strstrip((char *)out), "\n", -1);
    const char *summary = lines[0] ? lines[g_strv_length(lines) - 1] : "";
    if (g_str_has_prefix(summary, "==> "))
        summary += 4;
    if (strstr(summary, "no candidate")) {
        kc_confirm(m->page, "Nothing to clean", "Only the newest version of each package is cached.", "_OK", FALSE);
        return;
    }
    g_autofree char *detail = g_strdup_printf(
        "Removes old versions of downloaded packages and keeps the newest one of each, "
        "so you can still reinstall without downloading.\n\npaccache: %s", summary);
    if (!kc_confirm(m->page, "Clean the package cache?", detail, "_Clean", TRUE))
        return;
    char *argv[] = {"pkexec", "/usr/bin/paccache", "-rk" KC_PACCACHE_KEEP, NULL};
    kc_run_with_log(m->page, "Cleaning the package cache", argv, cleaned, m);
}

static void on_clean(Maint *m)
{
    gtk_widget_set_sensitive(m->clean, FALSE);
    const char *argv[] = {"paccache", "-dk" KC_PACCACHE_KEEP, NULL};
    kc_capture_async(argv, kc_widget_cancellable(m->page), cache_previewed, m);
}

/* --- orphans ------------------------------------------------------------- */

static void find_orphans(Maint *m);

static void orphans_found(const char *out, int status, GError *error, gpointer user)
{
    Maint *m = user;
    g_clear_pointer(&m->orphan_list, g_ptr_array_unref);
    if (error) {
        gtk_label_set_text(GTK_LABEL(m->orphans), error->message);
        return;
    }
    /* pacman -Qdtq exits 1 when there are none. */
    m->orphan_list = kc_parse_package_list(status == 0 ? out : "");
    guint n = m->orphan_list->len;
    g_autofree char *s = n ? g_strdup_printf("%u package%s nothing needs anymore.", n, n == 1 ? "" : "s")
                           : g_strdup("None: every installed dependency is still needed.");
    gtk_label_set_text(GTK_LABEL(m->orphans), s);
    gtk_widget_set_sensitive(m->remove_orphans, n > 0);
}

static void orphans_removed(GtkWidget *from, int status, gpointer user)
{
    find_orphans(user);
}

static void on_remove_orphans(Maint *m)
{
    if (!m->orphan_list || m->orphan_list->len == 0)
        return;
    g_ptr_array_add(m->orphan_list, NULL);
    g_autofree char *list = g_strjoinv("\n", (char **)m->orphan_list->pdata);
    g_ptr_array_remove_index(m->orphan_list, m->orphan_list->len - 1);
    g_autofree char *detail = g_strdup_printf(
        "These were installed as dependencies and nothing uses them now:\n\n%s", list);
    if (!kc_confirm(m->page, "Remove unused packages?", detail, "_Remove", TRUE))
        return;
    g_auto(GStrv) argv = kc_pacman_remove_argv(m->orphan_list);
    if (argv)
        kc_run_with_log(m->page, "Removing unused packages", argv, orphans_removed, m);
}

static void find_orphans(Maint *m)
{
    gtk_widget_set_sensitive(m->remove_orphans, FALSE);
    const char *argv[] = {"pacman", "-Qdtq", NULL};
    kc_capture_async(argv, kc_widget_cancellable(m->page), orphans_found, m);
}

/* --- page ---------------------------------------------------------------- */

static GtkWidget *button_row(GtkWidget *body, GtkWidget *a, GtkWidget *b)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_add(GTK_CONTAINER(row), a);
    if (b)
        gtk_container_add(GTK_CONTAINER(row), b);
    gtk_container_add(GTK_CONTAINER(body), row);
    return row;
}

GtkWidget *kc_page_maintenance_new(void)
{
    Maint *m = g_new0(Maint, 1);
    GtkWidget *content, *body;
    m->page = kc_page_new("Maintenance", "Keep the system current and tidy. Nothing here runs without asking.", &content);
    g_object_set_data_full(G_OBJECT(m->page), "kc-maint", m, maint_free);

    gtk_container_add(GTK_CONTAINER(content), kc_card_new("Updates", &body));
    m->updates = kc_value_new("Not checked yet.");
    gtk_label_set_xalign(GTK_LABEL(m->updates), 0);
    gtk_container_add(GTK_CONTAINER(body), m->updates);
    m->check = gtk_button_new_with_mnemonic("_Check");
    m->update_now = gtk_button_new_with_mnemonic("_Update in a terminal…");
    gtk_style_context_add_class(gtk_widget_get_style_context(m->update_now), "suggested-action");
    g_signal_connect_swapped(m->check, "clicked", G_CALLBACK(on_check), m);
    g_signal_connect_swapped(m->update_now, "clicked", G_CALLBACK(on_update_now), m);
    button_row(body, m->check, m->update_now);
    gtk_container_add(GTK_CONTAINER(body), kc_hint_new(
        "Checking downloads the package lists to a temporary place and changes nothing. "
        "Updating runs “sudo pacman -Syu” where you can read and answer it."));

    gtk_container_add(GTK_CONTAINER(content), kc_card_new("Package cache", &body));
    m->cache = kc_value_new("Measuring…");
    gtk_label_set_xalign(GTK_LABEL(m->cache), 0);
    gtk_container_add(GTK_CONTAINER(body), m->cache);
    m->clean = gtk_button_new_with_mnemonic("C_lean…");
    g_signal_connect_swapped(m->clean, "clicked", G_CALLBACK(on_clean), m);
    button_row(body, m->clean, NULL);

    gtk_container_add(GTK_CONTAINER(content), kc_card_new("Unused packages", &body));
    m->orphans = kc_value_new("Looking…");
    gtk_label_set_xalign(GTK_LABEL(m->orphans), 0);
    gtk_container_add(GTK_CONTAINER(body), m->orphans);
    m->remove_orphans = gtk_button_new_with_mnemonic("_Remove…");
    g_signal_connect_swapped(m->remove_orphans, "clicked", G_CALLBACK(on_remove_orphans), m);
    button_row(body, m->remove_orphans, NULL);

    measure_cache(m);
    find_orphans(m);
    return m->page;
}
