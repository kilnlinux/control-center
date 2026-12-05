#include "pages/pages.h"
#include "ui/widgets.h"
#include "utils/util.h"

/* XFCE's own settings dialogs already do this well: open them, don't redo them. */
static const struct { const char *title, *detail, *icon, *argv[3]; } dialogs[] = {
    {"Theme, icons and fonts", "Light or dark style, icon theme, font and scaling",
     "preferences-desktop-theme", {"xfce4-appearance-settings", NULL}},
    {"Mouse and cursor", "Pointer speed and the cursor theme (Theme tab)",
     "preferences-desktop-peripherals", {"xfce4-mouse-settings", NULL}},
    {"Window manager", "Window title bar theme, buttons, focus and keyboard shortcuts",
     "xfwm4", {"xfwm4-settings", NULL}},
    {"Window manager tweaks", "Compositor details, window cycling and placement",
     "wmtweaks", {"xfwm4-tweaks-settings", NULL}},
    {"Panel", "Panel position, size and items", "xfce4-panel", {"xfce4-panel", "--preferences", NULL}},
    {"Displays", "Resolution, scale and multiple monitors", "video-display", {"xfce4-display-settings", NULL}},
    {"All settings", "Every XFCE settings dialog", "preferences-system", {"xfce4-settings-manager", NULL}},
};

static const char *const get_compositing[] = {"xfconf-query", "-c", "xfwm4", "-p", "/general/use_compositing", NULL};

static void on_open(GtkButton *b, gpointer user)
{
    kc_launch(GTK_WIDGET(b), dialogs[GPOINTER_TO_UINT(user)].argv);
}

static void compositing_set(const char *out, int status, GError *error, gpointer user)
{
    GtkSwitch *sw = user;
    if (error || status != 0)
        kc_show_error(GTK_WIDGET(sw), "Could not change the compositor", error ? error->message : out);
}

static void on_compositor(GtkSwitch *sw, GParamSpec *ps, gpointer user)
{
    const char *argv[] = {"xfconf-query", "-c", "xfwm4", "-p", "/general/use_compositing",
                          "-s", gtk_switch_get_active(sw) ? "true" : "false", NULL};
    kc_capture_async(argv, kc_widget_cancellable(GTK_WIDGET(sw)), compositing_set, sw);
}

static void compositing_read(const char *out, int status, GError *error, gpointer user)
{
    GtkSwitch *sw = user;
    if (error || status != 0)
        return;  /* stays insensitive: no xfwm4 setting to show */
    gtk_switch_set_active(sw, g_str_has_prefix(out, "true"));
    g_signal_connect(sw, "notify::active", G_CALLBACK(on_compositor), NULL);
    gtk_widget_set_sensitive(GTK_WIDGET(sw), TRUE);
}

GtkWidget *kc_page_appearance_new(void)
{
    GtkWidget *content, *body;
    GtkWidget *page = kc_page_new("Appearance", "How the desktop looks and behaves.", &content);

    gtk_container_add(GTK_CONTAINER(content), kc_card_new(NULL, &body));
    guint shown = 0;
    for (guint i = 0; i < G_N_ELEMENTS(dialogs); i++) {
        g_autofree char *path = g_find_program_in_path(dialogs[i].argv[0]);
        if (!path)
            continue;
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        gtk_style_context_add_class(gtk_widget_get_style_context(row), "kc-list-row");
        gtk_container_add(GTK_CONTAINER(row), gtk_image_new_from_icon_name(dialogs[i].icon, GTK_ICON_SIZE_DND));
        GtkWidget *text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        GtkWidget *t = gtk_label_new(dialogs[i].title);
        gtk_label_set_xalign(GTK_LABEL(t), 0);
        gtk_style_context_add_class(gtk_widget_get_style_context(t), "kc-strong");
        gtk_container_add(GTK_CONTAINER(text), t);
        gtk_container_add(GTK_CONTAINER(text), kc_hint_new(dialogs[i].detail));
        gtk_box_pack_start(GTK_BOX(row), text, TRUE, TRUE, 0);
        GtkWidget *open = gtk_button_new_with_label("Open");
        gtk_widget_set_valign(open, GTK_ALIGN_CENTER);
        g_signal_connect(open, "clicked", G_CALLBACK(on_open), GUINT_TO_POINTER(i));
        gtk_box_pack_end(GTK_BOX(row), open, FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(body), row);
        shown++;
    }
    if (!shown)
        gtk_container_add(GTK_CONTAINER(body), kc_hint_new(
            "XFCE's settings dialogs aren't installed. Your desktop has its own settings app."));

    g_autofree char *xfconf = g_find_program_in_path("xfconf-query");
    if (xfconf) {
        gtk_container_add(GTK_CONTAINER(content), kc_card_new("Compositor", &body));
        GtkWidget *sw = gtk_switch_new();
        gtk_widget_set_sensitive(sw, FALSE);
        GtkWidget *value = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_box_pack_end(GTK_BOX(value), sw, FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(body), kc_row_new("Window effects", value));
        gtk_container_add(GTK_CONTAINER(body), kc_hint_new(
            "On: window shadows, transparency and tear-free video. Off: none of those, and xfwm4 "
            "draws windows directly. The Lightness page shows what xfwm4 uses either way."));
        kc_capture_async(get_compositing, kc_widget_cancellable(sw), compositing_read, sw);
    }
    return page;
}
