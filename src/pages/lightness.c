#include "pages/pages.h"
#include "system/autostart.h"
#include "system/procmem.h"
#include "system/sysinfo.h"
#include "ui/widgets.h"

#define TOP_APPS 12
#define REFRESH_SECONDS 3

typedef struct {
    GtkWidget *row, *name, *bar, *value;
} AppRow;

typedef struct {
    GtkWidget *page;
    GtkWidget *ram, *ram_bar, *zram;
    AppRow apps[TOP_APPS];
    GtkWidget *apps_total;
    GPtrArray *autostart;     /* KcAutostart */
    GPtrArray *startup_hints; /* GtkLabel per autostart entry, same order */
    GPtrArray *mem;           /* KcAppMem from the last scan, or NULL */
    gboolean scanning;
    guint timer;
} Light;

static void light_free(gpointer p)
{
    Light *l = p;
    g_clear_handle_id(&l->timer, g_source_remove);
    g_clear_pointer(&l->autostart, g_ptr_array_unref);
    g_clear_pointer(&l->startup_hints, g_ptr_array_unref);
    g_clear_pointer(&l->mem, g_ptr_array_unref);
    g_free(l);
}

static void show_memory(Light *l)
{
    KcMemInfo m;
    if (kc_meminfo_load(&m)) {
        g_autofree char *u = kc_size(m.total - m.available), *t = kc_size(m.total);
        g_autofree char *s = g_strdup_printf("%s of %s", u, t);
        gtk_label_set_text(GTK_LABEL(l->ram), s);
        gtk_level_bar_set_value(GTK_LEVEL_BAR(l->ram_bar), m.total ? (double)(m.total - m.available) / (double)m.total : 0);
    }

    KcZram z;
    kc_zram_load(&z);
    g_autofree char *text = NULL;
    if (!z.present) {
        text = g_strdup("Compressed swap (zram) is off.");
    } else if (z.orig == 0) {
        g_autofree char *cap = kc_size(z.disksize);
        text = g_strdup_printf("Compressed swap (zram, %s, up to %s) is ready and holds nothing yet: "
                               "memory hasn't run short.", z.algorithm ? z.algorithm : "on", cap);
    } else {
        g_autofree char *orig = kc_size(z.orig), *used = kc_size(z.used);
        g_autofree char *saved = kc_size(z.orig > z.used ? z.orig - z.used : 0);
        text = g_strdup_printf("Compressed swap (zram, %s) holds %s of memory in %s of RAM: "
                               "%s saved, %.1f× compression.", z.algorithm ? z.algorithm : "on",
                               orig, used, saved, z.compr ? (double)z.orig / (double)z.compr : 0.0);
    }
    gtk_label_set_text(GTK_LABEL(l->zram), text);
    kc_zram_clear(&z);
}

/* Memory a running program uses, found by its process name. */
static const KcAppMem *find_mem(Light *l, const char *program)
{
    for (guint i = 0; l->mem && i < l->mem->len; i++) {
        KcAppMem *m = l->mem->pdata[i];
        if (kc_comm_matches(m->name, program))
            return m;
    }
    return NULL;
}

static void on_switch(GtkSwitch *sw, GParamSpec *ps, Light *l)
{
    KcAutostart *a = g_object_get_data(G_OBJECT(sw), "kc-autostart");
    gboolean on = gtk_switch_get_active(sw);
    if (on == a->enabled)
        return;
    g_autoptr(GError) error = NULL;
    if (!kc_autostart_set(a, on, &error)) {
        kc_show_error(GTK_WIDGET(sw), "Could not change the startup setting", error->message);
        g_signal_handlers_block_by_func(sw, on_switch, l);
        gtk_switch_set_active(sw, a->enabled);
        g_signal_handlers_unblock_by_func(sw, on_switch, l);
    }
}

/* Built once; only the "uses …" hints change on each refresh. */
static void build_startup(Light *l, GtkWidget *box)
{
    l->startup_hints = g_ptr_array_new();
    if (l->autostart->len == 0)
        gtk_container_add(GTK_CONTAINER(box), kc_hint_new("Nothing starts with this desktop."));
    for (guint i = 0; i < l->autostart->len; i++) {
        KcAutostart *a = l->autostart->pdata[i];
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        gtk_style_context_add_class(gtk_widget_get_style_context(row), "kc-list-row");
        gtk_container_add(GTK_CONTAINER(row), gtk_image_new_from_icon_name(
            a->icon ? a->icon : "application-x-executable", GTK_ICON_SIZE_LARGE_TOOLBAR));
        GtkWidget *text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        GtkWidget *name = gtk_label_new(a->name);
        gtk_label_set_xalign(GTK_LABEL(name), 0);
        gtk_container_add(GTK_CONTAINER(text), name);
        GtkWidget *hint = kc_hint_new("");
        gtk_container_add(GTK_CONTAINER(text), hint);
        g_ptr_array_add(l->startup_hints, hint);
        gtk_box_pack_start(GTK_BOX(row), text, TRUE, TRUE, 0);
        GtkWidget *sw = gtk_switch_new();
        gtk_switch_set_active(GTK_SWITCH(sw), a->enabled);
        gtk_widget_set_valign(sw, GTK_ALIGN_CENTER);
        g_object_set_data(G_OBJECT(sw), "kc-autostart", a);
        g_signal_connect(sw, "notify::active", G_CALLBACK(on_switch), l);
        gtk_box_pack_end(GTK_BOX(row), sw, FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(box), row);
    }
}

static void update_startup(Light *l)
{
    for (guint i = 0; i < l->autostart->len; i++) {
        const KcAppMem *m = find_mem(l, ((KcAutostart *)l->autostart->pdata[i])->program);
        g_autofree char *size = m ? kc_size(m->pss) : NULL;
        g_autofree char *s = m ? g_strdup_printf("running, uses %s", size) : g_strdup("not running now");
        gtk_label_set_text(GTK_LABEL(l->startup_hints->pdata[i]), s);
    }
}

static void update_apps(Light *l)
{
    guint64 total = 0;
    for (guint i = 0; i < l->mem->len; i++)
        total += ((KcAppMem *)l->mem->pdata[i])->pss;
    /* Ranked bars against the largest program, so they can be compared. */
    guint64 largest = l->mem->len ? ((KcAppMem *)l->mem->pdata[0])->pss : 0;
    for (guint i = 0; i < TOP_APPS; i++) {
        AppRow *r = &l->apps[i];
        if (i >= l->mem->len) {
            gtk_widget_hide(r->row);
            continue;
        }
        KcAppMem *m = l->mem->pdata[i];
        g_autofree char *size = kc_size(m->pss);
        g_autofree char *val = m->processes > 1
            ? g_strdup_printf("%s  ·  %u processes", size, m->processes) : g_strdup(size);
        gtk_label_set_text(GTK_LABEL(r->name), m->name);
        gtk_label_set_text(GTK_LABEL(r->value), val);
        gtk_level_bar_set_value(GTK_LEVEL_BAR(r->bar), largest ? (double)m->pss / (double)largest : 0);
        gtk_widget_show(r->row);
    }
    g_autofree char *t = kc_size(total);
    g_autofree char *s = g_strdup_printf("All your programs together: %s.", t);
    gtk_label_set_text(GTK_LABEL(l->apps_total), s);
}

static void scan_thread(GTask *task, gpointer src, gpointer data, GCancellable *c)
{
    g_task_return_pointer(task, kc_app_memory_scan(), (GDestroyNotify)g_ptr_array_unref);
}

static void scan_done(GObject *src, GAsyncResult *res, gpointer user)
{
    GPtrArray *mem = g_task_propagate_pointer(G_TASK(res), NULL);
    if (g_cancellable_is_cancelled(g_task_get_cancellable(G_TASK(res)))) {
        g_clear_pointer(&mem, g_ptr_array_unref);
        return;
    }
    Light *l = user;
    l->scanning = FALSE;
    g_clear_pointer(&l->mem, g_ptr_array_unref);
    l->mem = mem;
    update_apps(l);
    update_startup(l);
}

static gboolean refresh(gpointer user)
{
    Light *l = user;
    show_memory(l);
    if (!l->scanning) {  /* a slow scan never piles up behind the timer */
        l->scanning = TRUE;
        GTask *task = g_task_new(l->page, kc_widget_cancellable(l->page), scan_done, l);
        g_task_run_in_thread(task, scan_thread);
        g_object_unref(task);
    }
    return G_SOURCE_CONTINUE;
}

/* Live only while the page is on screen. */
static void on_map(GtkWidget *w, Light *l)
{
    refresh(l);
    if (!l->timer)
        l->timer = g_timeout_add_seconds(REFRESH_SECONDS, refresh, l);
}

static void on_unmap(GtkWidget *w, Light *l)
{
    g_clear_handle_id(&l->timer, g_source_remove);
}

static GtkWidget *app_row_new(AppRow *r, GtkSizeGroup *names, GtkSizeGroup *values)
{
    /* Meter list: name, bar and figure, bars aligned. */
    r->row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    r->name = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(r->name), 0);
    gtk_label_set_ellipsize(GTK_LABEL(r->name), PANGO_ELLIPSIZE_END);
    gtk_size_group_add_widget(names, r->name);
    gtk_box_pack_start(GTK_BOX(r->row), r->name, FALSE, FALSE, 0);
    r->bar = gtk_level_bar_new();
    gtk_level_bar_remove_offset_value(GTK_LEVEL_BAR(r->bar), GTK_LEVEL_BAR_OFFSET_LOW);
    gtk_level_bar_remove_offset_value(GTK_LEVEL_BAR(r->bar), GTK_LEVEL_BAR_OFFSET_HIGH);
    gtk_level_bar_remove_offset_value(GTK_LEVEL_BAR(r->bar), GTK_LEVEL_BAR_OFFSET_FULL);
    gtk_widget_set_valign(r->bar, GTK_ALIGN_CENTER);
    gtk_box_pack_start(GTK_BOX(r->row), r->bar, TRUE, TRUE, 0);
    r->value = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(r->value), 1);
    gtk_size_group_add_widget(values, r->value);  /* bars start and end in line */
    gtk_box_pack_end(GTK_BOX(r->row), r->value, FALSE, FALSE, 0);
    gtk_widget_set_no_show_all(r->row, TRUE);  /* shown once there's data for it */
    gtk_widget_show(r->name);
    gtk_widget_show(r->bar);
    gtk_widget_show(r->value);
    return r->row;
}

GtkWidget *kc_page_lightness_new(void)
{
    Light *l = g_new0(Light, 1);
    GtkWidget *content;
    l->page = kc_page_new("Lightness",
        "Where your memory goes, measured live, not guessed. Every number here is read from the kernel.", &content);
    g_object_set_data_full(G_OBJECT(l->page), "kc-light", l, light_free);

    GtkWidget *body;
    gtk_container_add(GTK_CONTAINER(content), kc_card_new("Memory now", &body));
    l->ram = kc_value_new("");
    gtk_container_add(GTK_CONTAINER(body), kc_row_new("In use", l->ram));
    l->ram_bar = gtk_level_bar_new();
    gtk_container_add(GTK_CONTAINER(body), l->ram_bar);
    l->zram = kc_hint_new("");
    gtk_container_add(GTK_CONTAINER(body), l->zram);

    gtk_container_add(GTK_CONTAINER(content), kc_card_new("Programs using memory", &body));
    GtkWidget *apps = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    g_autoptr(GtkSizeGroup) names = gtk_size_group_new(GTK_SIZE_GROUP_HORIZONTAL);
    g_autoptr(GtkSizeGroup) values = gtk_size_group_new(GTK_SIZE_GROUP_HORIZONTAL);
    for (guint i = 0; i < TOP_APPS; i++)
        gtk_container_add(GTK_CONTAINER(apps), app_row_new(&l->apps[i], names, values));
    gtk_container_add(GTK_CONTAINER(body), apps);
    l->apps_total = kc_hint_new("Measuring…");
    gtk_container_add(GTK_CONTAINER(body), l->apps_total);
    gtk_container_add(GTK_CONTAINER(body), kc_hint_new(
        "Proportional set size (PSS): memory shared by several processes is split between them, so the "
        "numbers add up. Only your own programs are listed; system services run as other users. "
        "Updates every 3 seconds while this page is open."));

    gtk_container_add(GTK_CONTAINER(content), kc_card_new("Start with the desktop", &body));
    GtkWidget *startup = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(body), startup);
    gtk_container_add(GTK_CONTAINER(body), kc_hint_new(
        "Turning one off takes effect at your next login and only for you. Turning it back on undoes it."));
    l->autostart = kc_autostart_list();
    build_startup(l, startup);

    g_signal_connect(l->page, "map", G_CALLBACK(on_map), l);
    g_signal_connect(l->page, "unmap", G_CALLBACK(on_unmap), l);
    return l->page;
}
