#include "backends/updates.h"
#include "utils/util.h"
#include <string.h>

KcUpdates *kc_updates_parse(const char *text)
{
    KcUpdates *u = g_new0(KcUpdates, 1);
    u->packages = g_ptr_array_new_with_free_func(g_free);
    g_auto(GStrv) lines = g_strsplit(text ? text : "", "\n", -1);
    for (char **l = lines; *l; l++) {
        /* "NAME VERSION available (installed OLD): URL" */
        g_auto(GStrv) w = g_strsplit(*l, " ", 4);
        if (g_strv_length(w) >= 3 && g_str_equal(w[2], "available") && kc_valid_package_name(w[0])) {
            g_ptr_array_add(u->packages, g_strdup_printf("%s %s", w[0], w[1]));
            continue;
        }
        const char *rel = "Kiln Linux release available: ";
        if (g_str_has_prefix(*l, rel) && !u->release)
            u->release = g_strstrip(g_strdup(*l + strlen(rel)));
    }
    return u;
}

void kc_updates_free(KcUpdates *u)
{
    if (!u)
        return;
    g_ptr_array_unref(u->packages);
    g_free(u->release);
    g_free(u);
}

gboolean kc_updates_any(const KcUpdates *u)
{
    return u && (u->packages->len > 0 || u->release);
}
