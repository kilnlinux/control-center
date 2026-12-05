#include "pages/pages.h"
#include "system/autostart.h"
#include "system/procmem.h"
#include "system/sysinfo.h"
#include "ui/widgets.h"

#define TOP_APPS 12

typedef struct {
    GtkWidget *page;
    GtkWidget *ram, *ram_bar, *zram;
    GtkWidget *apps, *apps_total, *refresh;
    GtkWidget *startup;
    GPtrArray *autostart;   /* KcAutostart, shown in `startup` */
    GPtrArray *mem;         /* KcAppMem from the last scan, or NULL */
} Light;

static void light_free(gpointer p)
{
    Light *l = p;
    g_clear_pointer(&l->autostart, g_ptr_array_unref);
    g_clear_pointer(&l->mem, g_ptr_array_unref);
    g_free(l);
}

static void clear(GtkWidget *box)
{
    gtk_container_foreach(GTK_CONTAINER(box), kc_destroy_child, NULL);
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

static void show_startup(Light *l)
{
    clear(l->startup);
    if (l->autostart->len == 0)
        gtk_container_add(GTK_CONTAINER(l->startup), kc_hint_new("Nothing starts with this desktop."));
    for (guint i = 0; i < l->autostart->len; i++) {
        KcAutostart *a = l->autostart->pdata[i];
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        gtk_style_context_add_class(gtk_widget_get_style_context(row), "kc-list-row");
        GtkWidget *icon = gtk_image_new_from_icon_name(a->icon ? a->icon : "application-x-executable",
                                                       GTK_ICON_SIZE_LARGE_TOOLBAR);
        gtk_container_add(GTK_CONTAINER(row), icon);
        GtkWidget *text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        GtkWidget *name = gtk_label_new(a->name);
        gtk_label_set_xalign(GTK_LABEL(name), 0);
        gtk_container_add(GTK_CONTAINER(text), name);
        const KcAppMem *m = find_mem(l, a->program);
        g_autofree char *size = m ? kc_size(m->pss) : NULL;
        g_autofree char *sub = m ? g_strdup_printf("running, uses %s", size)
                                 : g_strdup(l->mem ? "not running now" : "");
        if (*sub)
            gtk_container_add(GTK_CONTAINER(text), kc_hint_new(sub));
        gtk_box_pack_start(GTK_BOX(row), text, TRUE, TRUE, 0);
        GtkWidget *sw = gtk_switch_new();
        gtk_switch_set_active(GTK_SWITCH(sw), a->enabled);
        gtk_widget_set_valign(sw, GTK_ALIGN_CENTER);
        g_object_set_data(G_OBJECT(sw), "kc-autostart", a);
        g_signal_connect(sw, "notify::active", G_CALLBACK(on_switch), l);
        gtk_box_pack_end(GTK_BOX(row), sw, FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(l->startup), row);
    }
    gtk_widget_show_all(l->startup);
}

static void show_apps(Light *l)
{
    clear(l->apps);
    guint64 total = 0;
    for (guint i = 0; i < l->mem->len; i++)
        total += ((KcAppMem *)l->mem->pdata[i])->pss;
    for (guint i = 0; i < l->mem->len && i < TOP_APPS; i++) {
        KcAppMem *m = l->mem->pdata[i];
        g_autofree char *size = kc_size(m->pss);
        g_autofree char *val = m->processes > 1
            ? g_strdup_printf("%s  (%u processes)", size, m->processes) : g_strdup(size);
        GtkWidget *row = kc_row_new(m->name, kc_value_new(val));
        gtk_container_add(GTK_CONTAINER(l->apps), row);
    }
    g_autofree char *t = kc_size(total);
    g_autofree char *s = g_strdup_printf("All your programs together: %s.", t);
    gtk_label_set_text(GTK_LABEL(l->apps_total), s);
    gtk_widget_show_all(l->apps);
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
    g_clear_pointer(&l->mem, g_ptr_array_unref);
    l->mem = mem;
    gtk_widget_set_sensitive(l->refresh, TRUE);
    show_apps(l);
    show_startup(l);
}

static void refresh(Light *l)
{
    show_memory(l);
    gtk_widget_set_sensitive(l->refresh, FALSE);
    GTask *task = g_task_new(l->page, kc_widget_cancellable(l->page), scan_done, l);
    g_task_run_in_thread(task, scan_thread);
    g_object_unref(task);
}

GtkWidget *kc_page_lightness_new(void)
{
    Light *l = g_new0(Light, 1);
    GtkWidget *content;
    l->page = kc_page_new("Lightness",
        "Where your memory goes, measured, not guessed. Every number here is read from the kernel.", &content);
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
    l->apps = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_add(GTK_CONTAINER(l->apps), kc_hint_new("Measuring…"));
    gtk_container_add(GTK_CONTAINER(body), l->apps);
    l->apps_total = kc_hint_new("");
    gtk_container_add(GTK_CONTAINER(body), l->apps_total);
    gtk_container_add(GTK_CONTAINER(body), kc_hint_new(
        "Proportional set size (PSS): memory shared by several processes is split between them, so the "
        "numbers add up. Only your own programs are listed; system services run as other users."));
    l->refresh = gtk_button_new_with_mnemonic("_Measure again");
    gtk_widget_set_halign(l->refresh, GTK_ALIGN_START);
    g_signal_connect_swapped(l->refresh, "clicked", G_CALLBACK(refresh), l);
    gtk_container_add(GTK_CONTAINER(body), l->refresh);

    gtk_container_add(GTK_CONTAINER(content), kc_card_new("Start with the desktop", &body));
    l->startup = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(body), l->startup);
    gtk_container_add(GTK_CONTAINER(body), kc_hint_new(
        "Turning one off takes effect at your next login and only for you. Turning it back on undoes it."));
    l->autostart = kc_autostart_list();
    show_startup(l);

    refresh(l);
    return l->page;
}
