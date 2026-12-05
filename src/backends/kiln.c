#include "backends/kiln.h"
#include "utils/util.h"
#include <string.h>

#define KILN "/usr/bin/kiln"

void kc_profile_free(KcProfile *p)
{
    if (!p)
        return;
    g_free(p->name);
    g_free(p->description);
    g_free(p->path);
    g_free(p);
}

gboolean kc_profile_name_valid(const char *name)
{
    size_t n = name ? strlen(name) : 0;
    if (n == 0 || n > 64)
        return FALSE;
    for (const char *c = name; *c; c++)
        if (!g_ascii_islower(*c) && !g_ascii_isdigit(*c) && *c != '-' && *c != '_')
            return FALSE;
    return TRUE;
}

/* The TOML string starting at s (after '='), or NULL. Basic strings get
 * their escapes undone; literal strings are taken as written. Only what
 * kiln's profiles use: no multi-line strings. */
static char *toml_string(const char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    char q = *s;
    if (q != '"' && q != '\'')
        return NULL;
    const char *end = s + 1;
    while (*end && *end != q && *end != '\n') {
        if (q == '"' && *end == '\\' && end[1])
            end++;
        end++;
    }
    if (*end != q)
        return NULL;
    g_autofree char *raw = g_strndup(s + 1, end - s - 1);
    return q == '"' ? g_strcompress(raw) : g_steal_pointer(&raw);
}

char *kc_toml_profile_description(const char *text)
{
    g_auto(GStrv) lines = g_strsplit(text ? text : "", "\n", -1);
    gboolean in_profile = FALSE;
    for (char **l = lines; *l; l++) {
        char *s = g_strstrip(*l);
        if (*s == '[') {
            in_profile = g_str_equal(s, "[profile]");
            continue;
        }
        if (!in_profile || !g_str_has_prefix(s, "description"))
            continue;
        s += strlen("description");
        while (*s == ' ' || *s == '\t')
            s++;
        if (*s == '=')
            return toml_string(s + 1);
    }
    return NULL;
}

GPtrArray *kc_state_active_names(const char *text)
{
    GPtrArray *names = g_ptr_array_new_with_free_func(g_free);
    g_auto(GStrv) lines = g_strsplit(text ? text : "", "\n", -1);
    for (char **l = lines; *l; l++) {
        char *s = g_strstrip(*l);
        if (!g_str_has_prefix(s, "[profiles.") || !g_str_has_suffix(s, "]"))
            continue;
        g_autofree char *name = g_strndup(s + 10, strlen(s) - 11);
        g_strstrip(name);
        size_t n = strlen(name);
        if (n >= 2 && (name[0] == '"' || name[0] == '\'') && name[n - 1] == name[0]) {
            memmove(name, name + 1, n - 2);
            name[n - 2] = '\0';
        }
        if (kc_profile_name_valid(name))
            g_ptr_array_add(names, g_steal_pointer(&name));
    }
    return names;
}

static gint by_name(gconstpointer x, gconstpointer y)
{
    return strcmp((*(KcProfile *const *)x)->name, (*(KcProfile *const *)y)->name);
}

GPtrArray *kc_kiln_profiles_in(const char *const *dirs, const char *state_text)
{
    GPtrArray *out = g_ptr_array_new_with_free_func((GDestroyNotify)kc_profile_free);
    g_autoptr(GPtrArray) active = kc_state_active_names(state_text);
    g_autoptr(GHashTable) seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);

    for (const char *const *d = dirs; *d; d++) {
        g_autoptr(GDir) dir = g_dir_open(*d, 0, NULL);
        const char *file;
        while (dir && (file = g_dir_read_name(dir))) {
            if (!g_str_has_suffix(file, ".toml"))
                continue;
            g_autofree char *name = g_strndup(file, strlen(file) - 5);
            if (!kc_profile_name_valid(name) || g_hash_table_contains(seen, name))
                continue;
            KcProfile *p = g_new0(KcProfile, 1);
            p->path = g_build_filename(*d, file, NULL);
            g_autofree char *text = kc_read_file(p->path);
            p->description = kc_toml_profile_description(text);
            for (guint i = 0; i < active->len; i++)
                p->active |= g_str_equal(active->pdata[i], name);
            p->name = g_strdup(name);
            g_hash_table_add(seen, g_steal_pointer(&name));
            g_ptr_array_add(out, p);
        }
    }
    g_ptr_array_sort(out, by_name);
    return out;
}

GPtrArray *kc_kiln_profiles(void)
{
    g_autofree char *user = g_build_filename(g_get_user_config_dir(), "kiln", "profiles", NULL);
    const char *dirs[] = {user, "/etc/kiln/profiles", "/usr/share/kiln/profiles", NULL};
    const char *state_path = g_getenv("KILN_STATE_FILE");
    g_autofree char *state = kc_read_file(state_path ? state_path : "/var/lib/kiln/state.toml");
    return kc_kiln_profiles_in(dirs, state);
}

char **kc_kiln_apply_argv(const KcProfile *p)
{
    if (!kc_profile_name_valid(p->name) || !p->path || !g_path_is_absolute(p->path)
        || !g_str_has_suffix(p->path, ".toml") || !g_file_test(p->path, G_FILE_TEST_IS_REGULAR))
        return NULL;
    const char *argv[] = {"pkexec", KILN, "apply", p->path, "--yes", NULL};
    return g_strdupv((char **)argv);
}

char **kc_kiln_remove_argv(const KcProfile *p)
{
    /* A name kiln accepts can still start with '-' and read as an option. */
    if (!kc_profile_name_valid(p->name) || p->name[0] == '-')
        return NULL;
    /* --purge: undo what kiln installed for it, keeping what anything else needs. */
    const char *argv[] = {"pkexec", KILN, "remove", p->name, "--purge", "--yes", NULL};
    return g_strdupv((char **)argv);
}
