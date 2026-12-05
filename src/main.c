/* kiln-center: the Kiln Linux control center. */
#include "pages/pages.h"
#include "system/sysinfo.h"
#include <gtk/gtk.h>

static const struct { const char *id, *title, *icon; GtkWidget *(*build)(void); } pages[] = {
    {"overview", "Overview", "computer", kc_page_dashboard_new},
    {"software", "Software", "system-software-install", kc_page_software_new},
    {"lightness", "Lightness", "utilities-system-monitor", kc_page_lightness_new},
    {"maintenance", "Maintenance", "system-software-update", kc_page_maintenance_new},
    {"appearance", "Appearance", "preferences-desktop-theme", kc_page_appearance_new},
};

static gint64 started_us;

/* Build a page the first time it is shown; until then its slot is an empty box. */
static void show_page(GtkStack *stack, guint i)
{
    GtkWidget *slot = gtk_stack_get_child_by_name(stack, pages[i].id);
    g_autoptr(GList) kids = gtk_container_get_children(GTK_CONTAINER(slot));
    if (!kids) {
        GtkWidget *page = pages[i].build();
        gtk_widget_set_hexpand(page, TRUE);
        gtk_widget_set_vexpand(page, TRUE);
        gtk_container_add(GTK_CONTAINER(slot), page);
        gtk_widget_show_all(page);
    }
    gtk_stack_set_visible_child(stack, slot);
}

static void on_row_selected(GtkListBox *box, GtkListBoxRow *row, GtkStack *stack)
{
    if (row)
        show_page(stack, (guint)gtk_list_box_row_get_index(row));
}

static GtkWidget *sidebar_row(guint i)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_container_add(GTK_CONTAINER(box), gtk_image_new_from_icon_name(pages[i].icon, GTK_ICON_SIZE_LARGE_TOOLBAR));
    gtk_container_add(GTK_CONTAINER(box), gtk_label_new(pages[i].title));
    GtkWidget *row = gtk_list_box_row_new();
    gtk_container_add(GTK_CONTAINER(row), box);
    return row;
}

static gboolean quit_app(gpointer app)
{
    g_application_quit(app);
    return G_SOURCE_REMOVE;
}

/* KC_BENCH=1: print the time from process start to the first frame, then quit. */
static gboolean first_frame(GtkWidget *w, cairo_t *cr, gpointer user)
{
    g_signal_handlers_disconnect_by_func(w, first_frame, user);
    g_print("first frame after %.1f ms\n", (double)(g_get_monotonic_time() - started_us) / 1000.0);
    g_idle_add(quit_app, user);
    return FALSE;
}

static void activate(GtkApplication *app, gpointer user)
{
    GtkWindow *existing = gtk_application_get_active_window(app);
    if (existing) {
        gtk_window_present(existing);
        return;
    }

    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_resource(css, "/org/kilnlinux/Center/style.css");
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(css),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);

    GtkWidget *win = gtk_application_window_new(app);
    gtk_window_set_default_size(GTK_WINDOW(win), 880, 620);
    gtk_window_set_icon_name(GTK_WINDOW(win), "preferences-system");

    KcOsRelease os;
    kc_os_release_load(&os);
    GtkWidget *header = gtk_header_bar_new();
    gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(header), TRUE);
    gtk_header_bar_set_title(GTK_HEADER_BAR(header), "Control Center");
    gtk_header_bar_set_subtitle(GTK_HEADER_BAR(header), os.name);
    gtk_window_set_titlebar(GTK_WINDOW(win), header);
    kc_os_release_clear(&os);

    GtkWidget *stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(stack), GTK_STACK_TRANSITION_TYPE_NONE);
    GtkWidget *list = gtk_list_box_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(list), "kc-sidebar");
    for (guint i = 0; i < G_N_ELEMENTS(pages); i++) {
        gtk_stack_add_named(GTK_STACK(stack), gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), pages[i].id);
        gtk_container_add(GTK_CONTAINER(list), sidebar_row(i));
    }
    g_signal_connect(list, "row-selected", G_CALLBACK(on_row_selected), stack);

    GtkWidget *side = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(side), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(side), list);
    GtkWidget *main_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_container_add(GTK_CONTAINER(main_box), side);
    gtk_container_add(GTK_CONTAINER(main_box), gtk_separator_new(GTK_ORIENTATION_VERTICAL));
    gtk_box_pack_start(GTK_BOX(main_box), stack, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(win), main_box);

    gtk_widget_show_all(win);
    gtk_list_box_select_row(GTK_LIST_BOX(list), gtk_list_box_get_row_at_index(GTK_LIST_BOX(list), 0));

    if (g_getenv("KC_BENCH"))
        g_signal_connect(win, "draw", G_CALLBACK(first_frame), app);
}

int main(int argc, char **argv)
{
    started_us = g_get_monotonic_time();
    g_set_prgname("kiln-center");
    GtkApplication *app = gtk_application_new("org.kilnlinux.Center", G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
    int status = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    return status;
}
