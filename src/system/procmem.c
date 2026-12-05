#include "system/procmem.h"
#include "utils/util.h"
#include <string.h>

void kc_app_mem_free(KcAppMem *m)
{
    if (m) {
        g_free(m->name);
        g_free(m);
    }
}

guint64 kc_smaps_pss(const char *text)
{
    for (const char *l = text; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL)
        if (strncmp(l, "Pss:", 4) == 0)
            return g_ascii_strtoull(l + 4, NULL, 10) * 1024;  /* kB */
    return 0;
}

char *kc_process_name(const char *exe, const char *comm)
{
    static const char *const interpreters[] = {"python", "perl", "ruby", "node", "sh", "bash", "java", "lua", "gjs", NULL};
    if (!exe || !*exe)
        return g_strdup(comm);
    g_autofree char *base = g_path_get_basename(exe);
    char *deleted = g_strrstr(base, " (deleted)");  /* binary replaced by an update */
    if (deleted)
        *deleted = '\0';
    if (g_ascii_isdigit(base[0]))  /* versioned binaries, e.g. ~/.local/share/x/versions/2.1.3 */
        return g_strdup(comm);
    for (const char *const *i = interpreters; *i; i++) {
        char next = g_str_has_prefix(base, *i) ? base[strlen(*i)] : 'x';
        if (next == '\0' || g_ascii_isdigit(next) || next == '.')  /* python, python3.13 */
            return g_strdup(comm);
    }
    return g_steal_pointer(&base);
}

static gint by_pss_desc(gconstpointer a, gconstpointer b)
{
    const KcAppMem *x = *(KcAppMem *const *)a, *y = *(KcAppMem *const *)b;
    return x->pss < y->pss ? 1 : x->pss > y->pss ? -1 : 0;
}

GPtrArray *kc_app_memory_scan(void)
{
    g_autoptr(GHashTable) by_name = g_hash_table_new(g_str_hash, g_str_equal);
    GPtrArray *apps = g_ptr_array_new_with_free_func((GDestroyNotify)kc_app_mem_free);
    g_autoptr(GDir) proc = g_dir_open("/proc", 0, NULL);
    if (!proc)
        return apps;

    const char *pid;
    while ((pid = g_dir_read_name(proc))) {
        if (!g_ascii_isdigit(pid[0]))
            continue;
        char path[64];
        /* Other users' processes fail to open: skipped, by design. */
        g_snprintf(path, sizeof path, "/proc/%s/smaps_rollup", pid);
        g_autofree char *rollup = kc_read_file(path);
        guint64 pss = kc_smaps_pss(rollup);
        if (pss == 0)  /* kernel threads, exited or unreadable processes */
            continue;
        g_snprintf(path, sizeof path, "/proc/%s/comm", pid);
        g_autofree char *comm = kc_read_line(path);
        if (!comm)
            continue;
        g_snprintf(path, sizeof path, "/proc/%s/exe", pid);
        g_autofree char *exe = g_file_read_link(path, NULL);
        g_autofree char *name = kc_process_name(exe, comm);
        KcAppMem *m = g_hash_table_lookup(by_name, name);
        if (!m) {
            m = g_new0(KcAppMem, 1);
            m->name = g_steal_pointer(&name);
            g_hash_table_insert(by_name, m->name, m);
            g_ptr_array_add(apps, m);
        }
        m->pss += pss;
        m->processes++;
    }
    g_ptr_array_sort(apps, by_pss_desc);
    return apps;
}
