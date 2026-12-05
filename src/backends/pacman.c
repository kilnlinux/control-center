#include "backends/pacman.h"
#include "utils/util.h"
#include <string.h>
#include <sys/stat.h>

GPtrArray *kc_parse_update_lines(const char *text)
{
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);
    g_auto(GStrv) lines = g_strsplit(text ? text : "", "\n", -1);
    for (char **l = lines; *l; l++) {
        if (!strstr(*l, " -> "))
            continue;
        g_autofree char *name = g_strndup(*l, strcspn(*l, " "));
        if (kc_valid_package_name(name))
            g_ptr_array_add(out, g_steal_pointer(&name));
    }
    return out;
}

GPtrArray *kc_parse_package_list(const char *text)
{
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);
    g_auto(GStrv) lines = g_strsplit(text ? text : "", "\n", -1);
    for (char **l = lines; *l; l++) {
        g_strstrip(*l);
        if (kc_valid_package_name(*l))
            g_ptr_array_add(out, g_strdup(*l));
    }
    return out;
}

guint64 kc_pacman_cache_size(void)
{
    const char *dir_path = "/var/cache/pacman/pkg";
    g_autoptr(GDir) dir = g_dir_open(dir_path, 0, NULL);
    guint64 total = 0;
    const char *e;
    while (dir && (e = g_dir_read_name(dir))) {
        g_autofree char *path = g_build_filename(dir_path, e, NULL);
        struct stat st;
        if (lstat(path, &st) == 0 && S_ISREG(st.st_mode))
            total += (guint64)st.st_size;
    }
    return total;
}

char **kc_pacman_remove_argv(GPtrArray *packages)
{
    if (!packages || packages->len == 0)
        return NULL;
    GPtrArray *argv = g_ptr_array_new();
    const char *head[] = {"pkexec", "/usr/bin/pacman", "-Rns", "--noconfirm", "--"};
    for (size_t i = 0; i < G_N_ELEMENTS(head); i++)
        g_ptr_array_add(argv, g_strdup(head[i]));
    for (guint i = 0; i < packages->len; i++) {
        if (!kc_valid_package_name(packages->pdata[i])) {
            g_ptr_array_set_free_func(argv, g_free);
            g_ptr_array_free(argv, TRUE);
            return NULL;
        }
        g_ptr_array_add(argv, g_strdup(packages->pdata[i]));
    }
    g_ptr_array_add(argv, NULL);
    return (char **)g_ptr_array_free(argv, FALSE);
}
