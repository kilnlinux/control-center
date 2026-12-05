#include "backends/kiln.h"
#include "pages/pages.h"
#include "ui/widgets.h"

/* Friendlier titles for the profiles Kiln ships; others show their name. */
static const struct { const char *name, *title; gboolean desktop; } known[] = {
    {"core", "Base system", FALSE},     {"apps", "Everyday apps", FALSE},
    {"audio", "Sound", FALSE},          {"developer", "Developer tools", FALSE},
    {"xfce", "XFCE desktop", TRUE},     {"plasma", "KDE Plasma desktop", TRUE},
    {"gnome", "GNOME desktop", TRUE},   {"twmx", "twmx tiling desktop", TRUE},
    {"i3", "i3 tiling desktop", TRUE},  {"sway", "Sway tiling desktop", TRUE},
    {"hyprland", "Hyprland tiling desktop", TRUE},
};

static const char *title_of(const char *name, gboolean *desktop)
{
    for (size_t i = 0; i < G_N_ELEMENTS(known); i++)
        if (g_str_equal(known[i].name, name)) {
            *desktop = known[i].desktop;
            return known[i].title;
        }
    *desktop = FALSE;
    return name;
}

/* Software sets first, then desktops; each alphabetical by title. */
static gint by_kind_then_title(gconstpointer x, gconstpointer y)
{
    const KcProfile *a = *(KcProfile *const *)x, *b = *(KcProfile *const *)y;
    gboolean da, db;
    const char *ta = title_of(a->name, &da), *tb = title_of(b->name, &db);
    return da != db ? da - db : g_utf8_collate(ta, tb);
}

static void reload(GtkWidget *list);

static void action_done(GtkWidget *list, int status, gpointer data)
{
    reload(list);
}

static void on_add(GtkButton *b, GtkWidget *list)
{
    KcProfile *p = g_object_get_data(G_OBJECT(b), "kc-profile");
    g_auto(GStrv) argv = kc_kiln_apply_argv(p);
    if (!argv) {
        kc_show_error(list, "This profile can't be installed", p->path);
        return;
    }
    gboolean desktop;
    g_autofree char *title = g_strdup_printf("Adding %s", title_of(p->name, &desktop));
    kc_run_with_log(list, title, argv, action_done, NULL);
}

static void on_remove(GtkButton *b, GtkWidget *list)
{
    KcProfile *p = g_object_get_data(G_OBJECT(b), "kc-profile");
    gboolean desktop;
    const char *title = title_of(p->name, &desktop);
    const char *current = g_getenv("XDG_CURRENT_DESKTOP");
    if (current && g_ascii_strcasecmp(current, "KDE") == 0)
        current = "plasma";
    gboolean in_use = desktop && current && g_ascii_strcasecmp(current, p->name) == 0;

    g_autofree char *q = g_strdup_printf("Remove %s?", title);
    const char *detail = in_use
        ? "You are using this desktop right now. After removing it you will need another desktop installed to log in graphically."
        : "Kiln uninstalls only what it installed for this set. Packages you installed yourself, and anything another set needs, stay.";
    if (!kc_confirm(list, q, detail, "_Remove", TRUE))
        return;
    g_auto(GStrv) argv = kc_kiln_remove_argv(p);
    if (!argv)
        return;
    g_autofree char *t = g_strdup_printf("Removing %s", title);
    kc_run_with_log(list, t, argv, action_done, NULL);
}

static GtkWidget *profile_row(GtkWidget *list, KcProfile *p)
{
    gboolean desktop;
    const char *title = title_of(p->name, &desktop);

    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(row), "kc-list-row");
    GtkWidget *text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    GtkWidget *name = gtk_label_new(title);
    gtk_label_set_xalign(GTK_LABEL(name), 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(name), "kc-strong");
    gtk_container_add(GTK_CONTAINER(text), name);
    g_autofree char *sub = g_strdup_printf("%s%s%s", p->description ? p->description : "",
                                           p->description ? "  ·  " : "", p->name);
    gtk_container_add(GTK_CONTAINER(text), kc_hint_new(sub));
    gtk_box_pack_start(GTK_BOX(row), text, TRUE, TRUE, 0);

    GtkWidget *action;
    if (g_str_equal(p->name, "core") && p->active) {
        /* Removing core would purge networking and sudo. */
        action = gtk_label_new("Installed");
        gtk_style_context_add_class(gtk_widget_get_style_context(action), "kc-hint");
    } else if (p->active) {
        action = gtk_button_new_with_mnemonic("_Remove…");
        g_signal_connect(action, "clicked", G_CALLBACK(on_remove), list);
    } else {
        action = gtk_button_new_with_mnemonic("_Add");
        gtk_style_context_add_class(gtk_widget_get_style_context(action), "suggested-action");
        g_signal_connect(action, "clicked", G_CALLBACK(on_add), list);
    }
    g_object_set_data(G_OBJECT(action), "kc-profile", p);
    gtk_widget_set_valign(action, GTK_ALIGN_CENTER);
    gtk_box_pack_end(GTK_BOX(row), action, FALSE, FALSE, 0);
    return row;
}

static void reload(GtkWidget *list)
{
    gtk_container_foreach(GTK_CONTAINER(list), kc_destroy_child, NULL);
    /* Rows point into this array; it lives as long as the list shows them. */
    GPtrArray *profiles = kc_kiln_profiles();
    g_ptr_array_sort(profiles, by_kind_then_title);
    g_object_set_data_full(G_OBJECT(list), "kc-profiles", profiles, (GDestroyNotify)g_ptr_array_unref);

    if (profiles->len == 0)
        gtk_container_add(GTK_CONTAINER(list), kc_hint_new("No kiln profiles found. Is kiln installed?"));
    for (guint i = 0; i < profiles->len; i++)
        gtk_container_add(GTK_CONTAINER(list), profile_row(list, profiles->pdata[i]));
    gtk_widget_show_all(list);
}

GtkWidget *kc_page_software_new(void)
{
    GtkWidget *content;
    GtkWidget *page = kc_page_new("Software",
        "Add or remove whole sets of software in one step. Each set is a kiln profile: "
        "a plain list of packages you can read and edit.", &content);

    GtkWidget *body;
    gtk_container_add(GTK_CONTAINER(content), kc_card_new(NULL, &body));
    GtkWidget *list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(body), list);
    reload(list);

    gtk_container_add(GTK_CONTAINER(content), kc_hint_new(
        "Your own sets live in ~/.config/kiln/profiles (create one with “kiln profile create NAME”). "
        "A new desktop shows up in the session menu of the login screen."));
    return page;
}
