#include "system/autostart.h"
#include <gio/gio.h>
#include <errno.h>
#include <string.h>

#define GROUP G_KEY_FILE_DESKTOP_GROUP

void kc_autostart_free(KcAutostart *a)
{
    if (!a)
        return;
    g_free(a->id);
    g_free(a->path);
    g_free(a->name);
    g_free(a->icon);
    g_free(a->program);
    g_free(a);
}

gboolean kc_comm_matches(const char *comm, const char *program)
{
    if (!comm || !program || !*program)
        return FALSE;
    /* The kernel cuts comm to 15 characters; a 15-character name may be cut. */
    return g_str_equal(comm, program) || (strlen(comm) == 15 && strncmp(comm, program, 15) == 0);
}

/* Is any of the colon-separated desktops in the ;-list `key`? */
static gboolean listed(GKeyFile *kf, const char *key, const char *desktop)
{
    g_auto(GStrv) list = g_key_file_get_string_list(kf, GROUP, key, NULL, NULL);
    g_auto(GStrv) mine = g_strsplit(desktop ? desktop : "", ":", -1);
    for (char **l = list; l && *l; l++)
        for (char **m = mine; *m; m++)
            if (**m && g_ascii_strcasecmp(*l, *m) == 0)
                return TRUE;
    return FALSE;
}

static char *exec_program(GKeyFile *kf)
{
    g_autofree char *exec = g_key_file_get_string(kf, GROUP, "Exec", NULL);
    g_auto(GStrv) argv = NULL;
    if (!exec || !g_shell_parse_argv(exec, NULL, &argv, NULL))
        return NULL;
    char **a = argv;
    /* "env VAR=x prog" and "sh -c ..." are common; look past env. */
    if (*a && g_str_equal(*a, "env"))
        for (a++; *a && strchr(*a, '='); a++)
            ;
    return *a ? g_path_get_basename(*a) : NULL;
}

static KcAutostart *entry_from_file(const char *id, const char *path, gboolean is_user, const char *desktop)
{
    g_autoptr(GKeyFile) kf = g_key_file_new();
    if (!g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL))
        return NULL;
    gboolean hidden = g_key_file_get_boolean(kf, GROUP, "Hidden", NULL);
    /* A system file with Hidden=true counts as deleted (XDG autostart spec). */
    if (hidden && !is_user)
        return NULL;
    if (g_key_file_has_key(kf, GROUP, "OnlyShowIn", NULL) && !listed(kf, "OnlyShowIn", desktop))
        return NULL;
    if (listed(kf, "NotShowIn", desktop))
        return NULL;

    KcAutostart *a = g_new0(KcAutostart, 1);
    a->id = g_strdup(id);
    a->path = g_strdup(path);
    a->name = g_key_file_get_locale_string(kf, GROUP, "Name", NULL, NULL);
    if (!a->name)
        a->name = g_strdup(id);
    a->icon = g_key_file_get_string(kf, GROUP, "Icon", NULL);
    a->program = exec_program(kf);
    a->enabled = !hidden && !(g_key_file_has_key(kf, GROUP, "X-GNOME-Autostart-enabled", NULL)
                              && !g_key_file_get_boolean(kf, GROUP, "X-GNOME-Autostart-enabled", NULL));
    return a;
}

static gint by_name(gconstpointer x, gconstpointer y)
{
    const KcAutostart *a = *(KcAutostart *const *)x, *b = *(KcAutostart *const *)y;
    return g_utf8_collate(a->name, b->name);
}

GPtrArray *kc_autostart_list_in(const char *user_dir, const char *const *system_dirs, const char *desktop)
{
    GPtrArray *out = g_ptr_array_new_with_free_func((GDestroyNotify)kc_autostart_free);
    g_autoptr(GHashTable) seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);

    /* Highest priority first; the first file with a given id wins. */
    g_autoptr(GPtrArray) dirs = g_ptr_array_new();
    g_ptr_array_add(dirs, (gpointer)user_dir);
    for (const char *const *d = system_dirs; d && *d; d++)
        g_ptr_array_add(dirs, (gpointer)*d);

    for (guint i = 0; i < dirs->len; i++) {
        g_autoptr(GDir) dir = g_dir_open(dirs->pdata[i], 0, NULL);
        const char *id;
        while (dir && (id = g_dir_read_name(dir))) {
            if (!g_str_has_suffix(id, ".desktop") || g_hash_table_contains(seen, id))
                continue;
            g_hash_table_add(seen, g_strdup(id));
            g_autofree char *path = g_build_filename(dirs->pdata[i], id, NULL);
            KcAutostart *a = entry_from_file(id, path, i == 0, desktop);
            if (a)
                g_ptr_array_add(out, a);
        }
    }
    g_ptr_array_sort(out, by_name);
    return out;
}

static char *user_autostart_dir(void)
{
    return g_build_filename(g_get_user_config_dir(), "autostart", NULL);
}

GPtrArray *kc_autostart_list(void)
{
    g_autofree char *user = user_autostart_dir();
    g_autoptr(GPtrArray) sys = g_ptr_array_new_with_free_func(g_free);
    for (const char *const *d = g_get_system_config_dirs(); *d; d++)
        g_ptr_array_add(sys, g_build_filename(*d, "autostart", NULL));
    g_ptr_array_add(sys, NULL);
    return kc_autostart_list_in(user, (const char *const *)sys->pdata, g_getenv("XDG_CURRENT_DESKTOP"));
}

gboolean kc_autostart_set_in(const char *user_dir, KcAutostart *a, gboolean enabled, GError **error)
{
    g_autoptr(GKeyFile) kf = g_key_file_new();
    GKeyFileFlags keep = G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS;
    if (!g_key_file_load_from_file(kf, a->path, keep, error))
        return FALSE;
    g_key_file_set_boolean(kf, GROUP, "Hidden", !enabled);
    if (enabled)
        g_key_file_remove_key(kf, GROUP, "X-GNOME-Autostart-enabled", NULL);
    if (g_mkdir_with_parents(user_dir, 0755) != 0) {
        g_set_error(error, G_IO_ERROR, g_io_error_from_errno(errno), "Cannot create %s", user_dir);
        return FALSE;
    }
    g_autofree char *dest = g_build_filename(user_dir, a->id, NULL);
    if (!g_key_file_save_to_file(kf, dest, error))
        return FALSE;
    g_free(a->path);
    a->path = g_steal_pointer(&dest);
    a->enabled = enabled;
    return TRUE;
}

gboolean kc_autostart_set(KcAutostart *a, gboolean enabled, GError **error)
{
    g_autofree char *user = user_autostart_dir();
    return kc_autostart_set_in(user, a, enabled, error);
}
