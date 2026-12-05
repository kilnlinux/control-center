#include "pages/pages.h"
#include "system/sysinfo.h"
#include "ui/widgets.h"

#define REFRESH_SECONDS 2

typedef struct {
    GtkWidget *uptime, *ram, *ram_bar, *swap, *swap_bar, *disk, *disk_bar;
    guint timer;
} Dash;

static void set_bar(GtkWidget *label, GtkWidget *bar, guint64 used, guint64 total)
{
    g_autofree char *u = kc_size(used), *t = kc_size(total);
    g_autofree char *text = g_strdup_printf("%s of %s", u, t);
    gtk_label_set_text(GTK_LABEL(label), text);
    gtk_level_bar_set_value(GTK_LEVEL_BAR(bar), total ? (double)used / (double)total : 0);
}

/* Reads only /proc, /sys and statvfs: microseconds, fine on the main thread. */
static gboolean refresh(gpointer user)
{
    Dash *d = user;
    KcMemInfo m;
    if (kc_meminfo_load(&m)) {
        set_bar(d->ram, d->ram_bar, m.total - m.available, m.total);
        if (m.swap_total) {
            set_bar(d->swap, d->swap_bar, m.swap_total - m.swap_free, m.swap_total);
        } else {
            gtk_label_set_text(GTK_LABEL(d->swap), "none");
            gtk_level_bar_set_value(GTK_LEVEL_BAR(d->swap_bar), 0);
        }
    }
    guint64 total, avail, up;
    if (kc_disk_usage("/", &total, &avail))
        set_bar(d->disk, d->disk_bar, total - avail, total);
    if (kc_uptime_load(&up)) {
        g_autofree char *s = kc_format_duration(up);
        gtk_label_set_text(GTK_LABEL(d->uptime), s);
    }
    return G_SOURCE_CONTINUE;
}

/* Refresh only while the page is on screen. */
static void on_map(GtkWidget *w, Dash *d)
{
    refresh(d);
    if (!d->timer)
        d->timer = g_timeout_add_seconds(REFRESH_SECONDS, refresh, d);
}

static void on_unmap(GtkWidget *w, Dash *d)
{
    g_clear_handle_id(&d->timer, g_source_remove);
}

static void dash_free(gpointer p)
{
    Dash *d = p;
    g_clear_handle_id(&d->timer, g_source_remove);
    g_free(d);
}

static GtkWidget *bar_row(GtkWidget *body, const char *key, GtkWidget **label, GtkWidget **bar)
{
    *label = kc_value_new("");
    gtk_container_add(GTK_CONTAINER(body), kc_row_new(key, *label));
    *bar = gtk_level_bar_new();
    /* No colour thresholds: a full disk cache is not an alarm. */
    gtk_level_bar_remove_offset_value(GTK_LEVEL_BAR(*bar), GTK_LEVEL_BAR_OFFSET_LOW);
    gtk_level_bar_remove_offset_value(GTK_LEVEL_BAR(*bar), GTK_LEVEL_BAR_OFFSET_HIGH);
    gtk_level_bar_remove_offset_value(GTK_LEVEL_BAR(*bar), GTK_LEVEL_BAR_OFFSET_FULL);
    gtk_container_add(GTK_CONTAINER(body), *bar);
    return *bar;
}

GtkWidget *kc_page_dashboard_new(void)
{
    Dash *d = g_new0(Dash, 1);
    KcOsRelease os;
    kc_os_release_load(&os);

    GtkWidget *content;
    GtkWidget *page = kc_page_new("Overview", NULL, &content);

    /* Branding comes from os-release (NAME, PRETTY_NAME, VERSION, LOGO). */
    GtkWidget *hero = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    gtk_style_context_add_class(gtk_widget_get_style_context(hero), "kc-hero");
    GtkWidget *logo = gtk_image_new_from_icon_name(os.logo ? os.logo : "computer", GTK_ICON_SIZE_DIALOG);
    gtk_image_set_pixel_size(GTK_IMAGE(logo), 64);
    gtk_container_add(GTK_CONTAINER(hero), logo);
    GtkWidget *names = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_valign(names, GTK_ALIGN_CENTER);
    GtkWidget *distro = gtk_label_new(os.pretty_name ? os.pretty_name : os.name ? os.name : "Linux");
    gtk_label_set_xalign(GTK_LABEL(distro), 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(distro), "kc-distro");
    gtk_container_add(GTK_CONTAINER(names), distro);
    g_autofree char *host = g_strdup_printf("%s%s%s", g_get_host_name(),
                                            os.version ? "  ·  " : "", os.version ? os.version : "");
    gtk_container_add(GTK_CONTAINER(names), kc_hint_new(host));
    gtk_container_add(GTK_CONTAINER(hero), names);
    gtk_container_add(GTK_CONTAINER(content), hero);

    GtkWidget *body;
    gtk_container_add(GTK_CONTAINER(content), kc_card_new("System", &body));
    g_autofree char *kernel = kc_kernel_release();
    gtk_container_add(GTK_CONTAINER(body), kc_row_new("Kernel", kc_value_new(kernel ? kernel : "unknown")));
    const char *de = g_getenv("XDG_CURRENT_DESKTOP"), *session = g_getenv("XDG_SESSION_TYPE");
    g_autofree char *desktop = g_strdup_printf("%s%s%s%s", de ? de : "unknown",
                                               session ? " (" : "", session ? session : "", session ? ")" : "");
    gtk_container_add(GTK_CONTAINER(body), kc_row_new("Desktop", kc_value_new(desktop)));
    d->uptime = kc_value_new("");
    gtk_container_add(GTK_CONTAINER(body), kc_row_new("Running for", d->uptime));
    g_autofree char *model = kc_cpu_model_load();
    g_autofree char *cpu = g_strdup_printf("%s × %d", model ? model : "unknown", g_get_num_processors());
    gtk_container_add(GTK_CONTAINER(body), kc_row_new("Processor", kc_value_new(cpu)));
    g_autoptr(GPtrArray) gpus = kc_gpus_load();
    if (gpus->len == 0)
        gtk_container_add(GTK_CONTAINER(body), kc_row_new("Graphics", kc_value_new("none found")));
    for (guint i = 0; i < gpus->len; i++)
        gtk_container_add(GTK_CONTAINER(body), kc_row_new("Graphics", kc_value_new(gpus->pdata[i])));

    gtk_container_add(GTK_CONTAINER(content), kc_card_new("Usage", &body));
    bar_row(body, "Memory", &d->ram, &d->ram_bar);
    bar_row(body, "Swap", &d->swap, &d->swap_bar);
    bar_row(body, "Disk (/)", &d->disk, &d->disk_bar);
    gtk_container_add(GTK_CONTAINER(body), kc_hint_new(
        "Memory counts what programs hold and can't give back; the kernel's file cache is free to reuse, so it isn't counted."));

    kc_os_release_clear(&os);
    g_object_set_data_full(G_OBJECT(page), "kc-dash", d, dash_free);
    g_signal_connect(page, "map", G_CALLBACK(on_map), d);
    g_signal_connect(page, "unmap", G_CALLBACK(on_unmap), d);
    return page;
}
