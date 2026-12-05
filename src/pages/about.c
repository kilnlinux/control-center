#include "backends/updates.h"
#include "pages/pages.h"
#include "system/sysinfo.h"
#include "ui/widgets.h"
#include "utils/util.h"

#define SOURCE_URL "https://github.com/kilnlinux/control-center"

typedef struct {
    GtkWidget *page;
    GtkWidget *status, *list, *check, *install;
    gboolean self_updated;   /* kiln-center itself was in the last install */
} About;

static void check_now(About *a);

static void set_status(About *a, const char *text)
{
    gtk_label_set_text(GTK_LABEL(a->status), text);
}

static void add_line(About *a, const char *text)
{
    GtkWidget *l = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_selectable(GTK_LABEL(l), TRUE);
    gtk_container_add(GTK_CONTAINER(a->list), l);
    gtk_widget_show(l);
}

static void checked(const char *out, int status, GError *error, gpointer user)
{
    About *a = user;
    gtk_widget_set_sensitive(a->check, TRUE);
    gtk_container_foreach(GTK_CONTAINER(a->list), kc_destroy_child, NULL);
    gtk_widget_hide(a->install);
    if (error) {
        set_status(a, "kiln-update isn't installed (package kiln-updates), so updates can't be checked.");
        return;
    }
    if (status != 0) {
        g_autofree char *s = g_strdup_printf("Could not check: %s", g_strstrip((char *)out));
        set_status(a, s);
        return;
    }
    KcUpdates *u = kc_updates_parse(out);
    if (!kc_updates_any(u))
        set_status(a, a->self_updated ? "Up to date. Close and reopen the Control Center to use the new version."
                                      : "Everything from Kiln is up to date.");
    else
        set_status(a, "Updates are available:");
    for (guint i = 0; i < u->packages->len; i++)
        add_line(a, u->packages->pdata[i]);
    if (u->release) {
        g_autofree char *s = g_strdup_printf(
            "Kiln Linux %s is out. This system keeps itself current through updates; "
            "the new ISO is for new installs.", u->release);
        add_line(a, s);
    }
    gtk_widget_set_visible(a->install, u->packages->len > 0);
    kc_updates_free(u);
}

static void check_now(About *a)
{
    gtk_widget_set_sensitive(a->check, FALSE);
    set_status(a, "Checking…");
    const char *argv[] = {KC_KILN_UPDATE, "--check", NULL};
    kc_capture_async(argv, kc_widget_cancellable(a->page), checked, a);
}

static void installed(GtkWidget *from, int status, gpointer user)
{
    About *a = user;
    a->self_updated |= status == 0;
    check_now(a);
}

static void on_install(About *a)
{
    char *argv[] = {"pkexec", KC_KILN_UPDATE, "--apply", NULL};
    kc_run_with_log(a->page, "Installing Kiln updates", argv, installed, a);
}

GtkWidget *kc_page_about_new(void)
{
    About *a = g_new0(About, 1);
    GtkWidget *content, *body;
    a->page = kc_page_new("About", NULL, &content);
    g_object_set_data_full(G_OBJECT(a->page), "kc-about", a, g_free);

    GtkWidget *hero = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    gtk_style_context_add_class(gtk_widget_get_style_context(hero), "kc-hero");
    GtkWidget *icon = gtk_image_new_from_icon_name("preferences-system", GTK_ICON_SIZE_DIALOG);
    gtk_image_set_pixel_size(GTK_IMAGE(icon), 64);
    gtk_container_add(GTK_CONTAINER(hero), icon);
    GtkWidget *names = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_valign(names, GTK_ALIGN_CENTER);
    GtkWidget *title = gtk_label_new("Control Center");
    gtk_label_set_xalign(GTK_LABEL(title), 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(title), "kc-distro");
    gtk_container_add(GTK_CONTAINER(names), title);
    gtk_container_add(GTK_CONTAINER(names), kc_hint_new("Version " KC_VERSION));
    gtk_container_add(GTK_CONTAINER(hero), names);
    gtk_container_add(GTK_CONTAINER(content), hero);

    gtk_container_add(GTK_CONTAINER(content), kc_card_new("Updates", &body));
    a->status = kc_value_new("");
    gtk_label_set_xalign(GTK_LABEL(a->status), 0);
    gtk_label_set_line_wrap(GTK_LABEL(a->status), TRUE);
    gtk_container_add(GTK_CONTAINER(body), a->status);
    a->list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_container_add(GTK_CONTAINER(body), a->list);
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    a->check = gtk_button_new_with_mnemonic("_Check for updates");
    a->install = gtk_button_new_with_mnemonic("_Install now");
    gtk_style_context_add_class(gtk_widget_get_style_context(a->install), "suggested-action");
    g_signal_connect_swapped(a->check, "clicked", G_CALLBACK(check_now), a);
    g_signal_connect_swapped(a->install, "clicked", G_CALLBACK(on_install), a);
    gtk_container_add(GTK_CONTAINER(row), a->check);
    gtk_container_add(GTK_CONTAINER(row), a->install);
    gtk_container_add(GTK_CONTAINER(body), row);
    gtk_container_add(GTK_CONTAINER(body), kc_hint_new(
        "Kiln's own packages, this app included, also update by themselves once a day. "
        "Everything else comes from Arch: update it on the Maintenance page."));
    gtk_widget_set_no_show_all(a->install, TRUE);

    KcOsRelease os;
    kc_os_release_load(&os);
    gtk_container_add(GTK_CONTAINER(content), kc_card_new("This system", &body));
    gtk_container_add(GTK_CONTAINER(body), kc_row_new("Distribution",
        kc_value_new(os.pretty_name ? os.pretty_name : os.name ? os.name : "Linux")));
    if (os.version)
        gtk_container_add(GTK_CONTAINER(body), kc_row_new("Version", kc_value_new(os.version)));
    if (os.home_url) {
        GtkWidget *home = gtk_link_button_new(os.home_url);
        gtk_widget_set_halign(home, GTK_ALIGN_END);
        gtk_container_add(GTK_CONTAINER(body), kc_row_new("Website", home));
    }
    kc_os_release_clear(&os);
    GtkWidget *src = gtk_link_button_new_with_label(SOURCE_URL, "kilnlinux/control-center");
    gtk_widget_set_halign(src, GTK_ALIGN_END);
    gtk_container_add(GTK_CONTAINER(body), kc_row_new("Source code", src));
    gtk_container_add(GTK_CONTAINER(body), kc_row_new("License", kc_value_new("MIT")));
    check_now(a);  /* the page is built when first opened: that's when the answer is wanted */
    return a->page;
}
