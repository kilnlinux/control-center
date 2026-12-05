/* kiln-center: the Kiln Linux control center. */
#include "backends/updates.h"
#include "pages/pages.h"
#include "system/sysinfo.h"
#include "ui/widgets.h"
#include "utils/util.h"
#include <gtk/gtk.h>

static const struct { const char *id, *title, *icon; GtkWidget *(*build)(void); } pages[] = {
    {"overview", "Overview", "computer", kc_page_dashboard_new},
    {"software", "Software", "system-software-install", kc_page_software_new},
    {"lightness", "Lightness", "utilities-system-monitor", kc_page_lightness_new},
    {"maintenance", "Maintenance", "system-software-update", kc_page_maintenance_new},
    {"appearance", "Appearance", "preferences-desktop-theme", kc_page_appearance_new},
    {"about", "About", "help-about", kc_page_about_new},
};

#define ABOUT_PAGE (G_N_ELEMENTS(pages) - 1)
#define TOAST_SECONDS 12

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

/* --- update toast ---------------------------------------------------------
 * One `kiln-update --check` per launch, in a subprocess; if Kiln has updates,
 * a toast in the bottom corner says so and leads to the About page. */

typedef struct {
    GtkWidget *revealer, *label;
    GtkListBox *sidebar;
    guint timer;
} Toast;

static void toast_hide(Toast *t)
{
    g_clear_handle_id(&t->timer, g_source_remove);
    gtk_revealer_set_reveal_child(GTK_REVEALER(t->revealer), FALSE);
}

static gboolean toast_timeout(gpointer user)
{
    Toast *t = user;
    t->timer = 0;
    toast_hide(t);
    return G_SOURCE_REMOVE;
}

static void toast_view(Toast *t)
{
    toast_hide(t);
    gtk_list_box_select_row(t->sidebar, gtk_list_box_get_row_at_index(t->sidebar, ABOUT_PAGE));
}

static void toast_free(gpointer p)
{
    Toast *t = p;
    g_clear_handle_id(&t->timer, g_source_remove);
    g_free(t);
}

static void startup_checked(const char *out, int status, GError *error, gpointer user)
{
    Toast *t = user;
    if (error || status != 0)
        return;  /* offline, or no kiln-update: say nothing at startup */
    KcUpdates *u = kc_updates_parse(out);
    if (kc_updates_any(u)) {
        g_autofree char *text = u->packages->len == 1
            ? g_strdup_printf("Update available: %s", (char *)u->packages->pdata[0])
            : u->packages->len > 1 ? g_strdup_printf("%u Kiln updates are available", u->packages->len)
            : g_strdup_printf("Kiln Linux %s is out", u->release);
        gtk_label_set_text(GTK_LABEL(t->label), text);
        gtk_revealer_set_reveal_child(GTK_REVEALER(t->revealer), TRUE);
        t->timer = g_timeout_add_seconds(TOAST_SECONDS, toast_timeout, t);
    }
    kc_updates_free(u);
}

static GtkWidget *toast_new(GtkListBox *sidebar, Toast **out)
{
    Toast *t = g_new0(Toast, 1);
    t->sidebar = sidebar;
    t->revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(t->revealer), GTK_REVEALER_TRANSITION_TYPE_SLIDE_UP);
    gtk_widget_set_halign(t->revealer, GTK_ALIGN_END);
    gtk_widget_set_valign(t->revealer, GTK_ALIGN_END);
    g_object_set_data_full(G_OBJECT(t->revealer), "kc-toast", t, toast_free);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(box), "app-notification");
    gtk_style_context_add_class(gtk_widget_get_style_context(box), "kc-toast");
    gtk_container_add(GTK_CONTAINER(box), gtk_image_new_from_icon_name("software-update-available", GTK_ICON_SIZE_LARGE_TOOLBAR));
    t->label = gtk_label_new("");
    gtk_container_add(GTK_CONTAINER(box), t->label);
    GtkWidget *view = gtk_button_new_with_mnemonic("_View");
    g_signal_connect_swapped(view, "clicked", G_CALLBACK(toast_view), t);
    gtk_container_add(GTK_CONTAINER(box), view);
    GtkWidget *close = gtk_button_new_from_icon_name("window-close-symbolic", GTK_ICON_SIZE_BUTTON);
    gtk_button_set_relief(GTK_BUTTON(close), GTK_RELIEF_NONE);
    gtk_widget_set_tooltip_text(close, "Dismiss");
    g_signal_connect_swapped(close, "clicked", G_CALLBACK(toast_hide), t);
    gtk_container_add(GTK_CONTAINER(box), close);
    gtk_container_add(GTK_CONTAINER(t->revealer), box);
    *out = t;
    return t->revealer;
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
    GtkWidget *overlay = gtk_overlay_new();
    gtk_container_add(GTK_CONTAINER(overlay), main_box);
    Toast *toast;
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), toast_new(GTK_LIST_BOX(list), &toast));
    gtk_container_add(GTK_CONTAINER(win), overlay);

    gtk_widget_show_all(win);
    gtk_list_box_select_row(GTK_LIST_BOX(list), gtk_list_box_get_row_at_index(GTK_LIST_BOX(list), 0));

    const char *check[] = {KC_KILN_UPDATE, "--check", NULL};
    kc_capture_async(check, kc_widget_cancellable(toast->revealer), startup_checked, toast);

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
