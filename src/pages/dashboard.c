#include "pages/pages.h"
#include "system/sysinfo.h"
#include "ui/widgets.h"

#define REFRESH_SECONDS 2

/* A stat tile: label, value, "of total · share", and a meter. */
typedef struct {
    GtkWidget *label, *value, *detail, *bar;
} Tile;

typedef struct {
    GtkWidget *subtitle;
    Tile ram, swap, disk;
    char *host_line;   /* "host · version", uptime appended on refresh */
    guint timer;
} Dash;

static void tile_set(Tile *t, guint64 used, guint64 total)
{
    g_autofree char *u = kc_size(used), *tot = kc_size(total);
    double share = total ? (double)used / (double)total : 0;
    g_autofree char *detail = g_strdup_printf("of %s  ·  %.0f%%", tot, share * 100);
    gtk_label_set_text(GTK_LABEL(t->value), u);
    gtk_label_set_text(GTK_LABEL(t->detail), detail);
    gtk_level_bar_set_value(GTK_LEVEL_BAR(t->bar), share);
}

static void tile_none(Tile *t, const char *value, const char *detail)
{
    gtk_label_set_text(GTK_LABEL(t->value), value);
    gtk_label_set_text(GTK_LABEL(t->detail), detail);
    gtk_level_bar_set_value(GTK_LEVEL_BAR(t->bar), 0);
}

/* Reads only /proc, /sys and statvfs: microseconds, fine on the main thread. */
static gboolean refresh(gpointer user)
{
    Dash *d = user;
    KcMemInfo m;
    if (kc_meminfo_load(&m)) {
        tile_set(&d->ram, m.total - m.available, m.total);
        if (m.swap_total)
            tile_set(&d->swap, m.swap_total - m.swap_free, m.swap_total);
        else
            tile_none(&d->swap, "Off", "no swap configured");
    }
    KcZram z;
    kc_zram_load(&z);
    gtk_label_set_text(GTK_LABEL(d->swap.label), z.present ? "Swap (zram)" : "Swap");
    kc_zram_clear(&z);

    guint64 total, avail, up;
    if (kc_disk_usage("/", &total, &avail))
        tile_set(&d->disk, total - avail, total);
    if (kc_uptime_load(&up)) {
        g_autofree char *dur = kc_format_duration(up);
        g_autofree char *line = g_strdup_printf("%s  ·  up %s", d->host_line, dur);
        gtk_label_set_text(GTK_LABEL(d->subtitle), line);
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
    g_free(d->host_line);
    g_free(d);
}

static GtkWidget *styled_label(const char *text, const char *cls, float xalign)
{
    GtkWidget *l = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(l), xalign);
    gtk_style_context_add_class(gtk_widget_get_style_context(l), cls);
    return l;
}

static GtkWidget *tile_new(Tile *t, const char *label)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_style_context_add_class(gtk_widget_get_style_context(box), "kc-card");
    gtk_style_context_add_class(gtk_widget_get_style_context(box), "kc-tile");
    t->label = styled_label(label, "kc-tile-label", 0);
    t->value = styled_label("", "kc-tile-value", 0);
    t->detail = styled_label("", "kc-hint", 0);
    t->bar = gtk_level_bar_new();
    /* The fill turns to the theme's warning colour only when nearly full;
     * GTK's default "low" offset would paint an emptyish disk as a warning. */
    gtk_level_bar_remove_offset_value(GTK_LEVEL_BAR(t->bar), GTK_LEVEL_BAR_OFFSET_LOW);
    gtk_level_bar_remove_offset_value(GTK_LEVEL_BAR(t->bar), GTK_LEVEL_BAR_OFFSET_HIGH);
    gtk_level_bar_remove_offset_value(GTK_LEVEL_BAR(t->bar), GTK_LEVEL_BAR_OFFSET_FULL);
    gtk_level_bar_add_offset_value(GTK_LEVEL_BAR(t->bar), "kc-ok", 0.9);
    gtk_level_bar_add_offset_value(GTK_LEVEL_BAR(t->bar), "kc-high", 1.0);
    gtk_widget_set_margin_top(t->bar, 6);
    gtk_container_add(GTK_CONTAINER(box), t->label);
    gtk_container_add(GTK_CONTAINER(box), t->value);
    gtk_container_add(GTK_CONTAINER(box), t->detail);
    gtk_container_add(GTK_CONTAINER(box), t->bar);
    return box;
}

static GtkWidget *info_row(const char *icon, const char *key, const char *value)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(row), "kc-list-row");
    GtkWidget *img = gtk_image_new_from_icon_name(icon, GTK_ICON_SIZE_BUTTON);
    gtk_style_context_add_class(gtk_widget_get_style_context(img), "kc-key");
    gtk_container_add(GTK_CONTAINER(row), img);
    GtkWidget *k = styled_label(key, "kc-key", 0);
    gtk_widget_set_size_request(k, 110, -1);
    gtk_container_add(GTK_CONTAINER(row), k);
    GtkWidget *v = kc_value_new(value);
    gtk_widget_set_tooltip_text(v, value);  /* long GPU names get cut */
    gtk_box_pack_end(GTK_BOX(row), v, TRUE, TRUE, 0);
    return row;
}

GtkWidget *kc_page_dashboard_new(void)
{
    Dash *d = g_new0(Dash, 1);
    KcOsRelease os;
    kc_os_release_load(&os);

    GtkWidget *content;
    GtkWidget *page = kc_page_new("Overview", NULL, &content);

    /* Branding comes from os-release (NAME, PRETTY_NAME, VERSION, LOGO). */
    GtkWidget *hero = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 20);
    gtk_style_context_add_class(gtk_widget_get_style_context(hero), "kc-hero");
    GtkWidget *logo = gtk_image_new_from_icon_name(os.logo ? os.logo : "computer", GTK_ICON_SIZE_DIALOG);
    gtk_image_set_pixel_size(GTK_IMAGE(logo), 80);
    gtk_container_add(GTK_CONTAINER(hero), logo);
    GtkWidget *names = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_valign(names, GTK_ALIGN_CENTER);
    gtk_container_add(GTK_CONTAINER(names),
        styled_label(os.pretty_name ? os.pretty_name : os.name ? os.name : "Linux", "kc-distro", 0));
    d->host_line = os.version ? g_strdup_printf("%s  ·  %s", g_get_host_name(), os.version)
                              : g_strdup(g_get_host_name());
    d->subtitle = styled_label(d->host_line, "kc-subtitle", 0);
    gtk_container_add(GTK_CONTAINER(names), d->subtitle);
    gtk_container_add(GTK_CONTAINER(hero), names);
    gtk_container_add(GTK_CONTAINER(content), hero);

    /* KPI row: three equal tiles. */
    GtkWidget *tiles = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_set_homogeneous(GTK_BOX(tiles), TRUE);
    gtk_container_add(GTK_CONTAINER(tiles), tile_new(&d->ram, "Memory"));
    gtk_container_add(GTK_CONTAINER(tiles), tile_new(&d->swap, "Swap"));
    gtk_container_add(GTK_CONTAINER(tiles), tile_new(&d->disk, "Disk"));
    gtk_container_add(GTK_CONTAINER(content), tiles);

    GtkWidget *body;
    gtk_container_add(GTK_CONTAINER(content), kc_card_new("System", &body));
    g_autofree char *model = kc_cpu_model_load();
    g_autofree char *cpu = g_strdup_printf("%s  ·  %d threads", model ? model : "unknown", g_get_num_processors());
    gtk_container_add(GTK_CONTAINER(body), info_row("computer-symbolic", "Processor", cpu));
    g_autoptr(GPtrArray) gpus = kc_gpus_load();
    if (gpus->len == 0)
        gtk_container_add(GTK_CONTAINER(body), info_row("video-display-symbolic", "Graphics", "none found"));
    for (guint i = 0; i < gpus->len; i++)
        gtk_container_add(GTK_CONTAINER(body), info_row("video-display-symbolic", "Graphics", gpus->pdata[i]));
    g_autofree char *kernel = kc_kernel_release();
    gtk_container_add(GTK_CONTAINER(body), info_row("system-run-symbolic", "Kernel", kernel ? kernel : "unknown"));
    const char *de = g_getenv("XDG_CURRENT_DESKTOP"), *session = g_getenv("XDG_SESSION_TYPE");
    g_autofree char *desktop = g_strdup_printf("%s%s%s", de ? de : "unknown",
                                               session ? "  ·  " : "", session ? session : "");
    gtk_container_add(GTK_CONTAINER(body), info_row("preferences-desktop-symbolic", "Desktop", desktop));
    gtk_container_add(GTK_CONTAINER(content), kc_hint_new(
        "Memory counts what programs hold; the kernel's file cache is free to reuse, so it isn't counted. "
        "The Lightness page shows which programs use it."));

    kc_os_release_clear(&os);
    g_object_set_data_full(G_OBJECT(page), "kc-dash", d, dash_free);
    g_signal_connect(page, "map", G_CALLBACK(on_map), d);
    g_signal_connect(page, "unmap", G_CALLBACK(on_unmap), d);
    return page;
}
