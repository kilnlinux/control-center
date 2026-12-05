#include "system/sysinfo.h"
#include "utils/util.h"
#include <gio/gio.h>
#include <string.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>

void kc_os_release_parse(const char *text, KcOsRelease *out)
{
    memset(out, 0, sizeof *out);
    g_autofree char *version_id = NULL, *build_id = NULL;
    g_auto(GStrv) lines = g_strsplit(text ? text : "", "\n", -1);

    for (char **l = lines; *l; l++) {
        char *eq = strchr(*l, '=');
        if (!eq || **l == '#')
            continue;
        g_autofree char *key = g_strndup(*l, eq - *l);
        /* Values are shell-quoted per os-release(5). */
        char *value = g_shell_unquote(eq + 1, NULL);
        if (!value)
            continue;
        char **slot = g_str_equal(key, "NAME") ? &out->name
                    : g_str_equal(key, "PRETTY_NAME") ? &out->pretty_name
                    : g_str_equal(key, "VERSION") ? &out->version
                    : g_str_equal(key, "VERSION_ID") ? &version_id
                    : g_str_equal(key, "BUILD_ID") ? &build_id
                    : g_str_equal(key, "LOGO") ? &out->logo
                    : g_str_equal(key, "HOME_URL") ? &out->home_url
                    : NULL;
        if (slot) {
            g_free(*slot);
            *slot = value;
        } else {
            g_free(value);
        }
    }
    if (!out->version)
        out->version = version_id ? g_steal_pointer(&version_id) : g_steal_pointer(&build_id);
}

void kc_os_release_load(KcOsRelease *out)
{
    g_autofree char *text = kc_read_file("/etc/os-release");
    if (!text)
        text = kc_read_file("/usr/lib/os-release");
    kc_os_release_parse(text, out);
}

void kc_os_release_clear(KcOsRelease *os)
{
    g_free(os->name);
    g_free(os->pretty_name);
    g_free(os->version);
    g_free(os->logo);
    g_free(os->home_url);
    memset(os, 0, sizeof *os);
}

gboolean kc_meminfo_parse(const char *text, KcMemInfo *out)
{
    memset(out, 0, sizeof *out);
    if (!text)
        return FALSE;
    struct { const char *key; guint64 *slot; } keys[] = {
        {"MemTotal:", &out->total}, {"MemAvailable:", &out->available},
        {"SwapTotal:", &out->swap_total}, {"SwapFree:", &out->swap_free},
    };
    int found = 0;
    for (const char *line = text; line && *line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) {
        for (size_t i = 0; i < G_N_ELEMENTS(keys); i++) {
            size_t n = strlen(keys[i].key);
            if (strncmp(line, keys[i].key, n) == 0) {
                *keys[i].slot = g_ascii_strtoull(line + n, NULL, 10) * 1024;  /* kB */
                found++;
            }
        }
    }
    return found == G_N_ELEMENTS(keys);
}

gboolean kc_meminfo_load(KcMemInfo *out)
{
    g_autofree char *text = kc_read_file("/proc/meminfo");
    return kc_meminfo_parse(text, out);
}

gboolean kc_zram_parse_mm_stat(const char *text, KcZram *out)
{
    /* orig_data_size compr_data_size mem_used_total ... (Documentation/admin-guide/blockdev/zram.rst) */
    guint64 v[3];
    const char *p = text;
    for (int i = 0; i < 3; i++) {
        char *end;
        if (!p)
            return FALSE;
        v[i] = g_ascii_strtoull(p, &end, 10);
        if (end == p)
            return FALSE;
        p = end;
    }
    out->orig = v[0];
    out->compr = v[1];
    out->used = v[2];
    return TRUE;
}

char *kc_bracketed(const char *text)
{
    const char *a = text ? strchr(text, '[') : NULL;
    const char *b = a ? strchr(a, ']') : NULL;
    return b ? g_strndup(a + 1, b - a - 1) : NULL;
}

void kc_zram_load(KcZram *out)
{
    memset(out, 0, sizeof *out);
    g_autofree char *mm = kc_read_line("/sys/block/zram0/mm_stat");
    g_autofree char *size = kc_read_line("/sys/block/zram0/disksize");
    g_autofree char *algo = kc_read_line("/sys/block/zram0/comp_algorithm");
    out->present = mm && kc_zram_parse_mm_stat(mm, out);
    out->disksize = size ? g_ascii_strtoull(size, NULL, 10) : 0;
    out->algorithm = kc_bracketed(algo);
    if (out->disksize == 0)
        out->present = FALSE;  /* device exists but isn't set up */
}

void kc_zram_clear(KcZram *z)
{
    g_clear_pointer(&z->algorithm, g_free);
}

char *kc_cpu_model(const char *cpuinfo)
{
    const char *line = cpuinfo ? strstr(cpuinfo, "model name") : NULL;
    const char *colon = line ? strchr(line, ':') : NULL;
    if (!colon)
        return NULL;
    char *model = g_strndup(colon + 1, strcspn(colon + 1, "\n"));
    return g_strstrip(model);
}

char *kc_cpu_model_load(void)
{
    g_autofree char *text = kc_read_file("/proc/cpuinfo");
    return kc_cpu_model(text);
}

char *kc_pci_name(const char *ids, guint vendor, guint device)
{
    if (!ids)
        return NULL;
    char vkey[8], dkey[9];
    g_snprintf(vkey, sizeof vkey, "%04x  ", vendor);
    g_snprintf(dkey, sizeof dkey, "\t%04x  ", device);

    /* Vendor lines start in column 0; their devices follow, one tab in. */
    const char *v = NULL;
    for (const char *l = ids; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
        if (strncmp(l, vkey, 6) == 0) {
            v = l;
            break;
        }
    }
    if (!v)
        return NULL;
    g_autofree char *vname = g_strndup(v + 6, strcspn(v + 6, "\n"));
    /* Comment lines (#, column 0) can sit inside a vendor's block. */
    for (const char *l = strchr(v, '\n'); l && (l[1] == '\t' || l[1] == '#'); l = strchr(l + 1, '\n')) {
        if (strncmp(l + 1, dkey, 7) == 0) {
            g_autofree char *dname = g_strndup(l + 8, strcspn(l + 8, "\n"));
            return g_strdup_printf("%s %s", vname, dname);
        }
    }
    return g_strdup_printf("%s device %04x", vname, device);
}

static guint read_hex(const char *path)
{
    g_autofree char *s = kc_read_line(path);
    return s ? (guint)g_ascii_strtoull(s, NULL, 16) : 0;
}

GPtrArray *kc_gpus_load(void)
{
    GPtrArray *gpus = g_ptr_array_new_with_free_func(g_free);
    g_autoptr(GDir) dir = g_dir_open("/sys/class/drm", 0, NULL);
    if (!dir)
        return gpus;
    g_autofree char *ids = kc_read_file("/usr/share/hwdata/pci.ids");
    const char *e;
    while ((e = g_dir_read_name(dir))) {
        /* card0, not card0-HDMI-A-1 (a connector). */
        if (!g_str_has_prefix(e, "card") || strchr(e, '-'))
            continue;
        g_autofree char *base = g_build_filename("/sys/class/drm", e, "device", NULL);
        g_autofree char *vp = g_build_filename(base, "vendor", NULL);
        g_autofree char *dp = g_build_filename(base, "device", NULL);
        guint vendor = read_hex(vp), device = read_hex(dp);
        char *name = kc_pci_name(ids, vendor, device);
        if (!name) {
            g_autofree char *up = g_build_filename(base, "uevent", NULL);
            g_autofree char *uevent = kc_read_file(up);
            const char *drv = uevent ? strstr(uevent, "DRIVER=") : NULL;
            name = drv ? g_strndup(drv + 7, strcspn(drv + 7, "\n"))
                       : g_strdup_printf("PCI %04x:%04x", vendor, device);
        }
        gboolean dup = FALSE;
        for (guint i = 0; i < gpus->len; i++)
            dup |= g_str_equal(gpus->pdata[i], name);
        if (dup)
            g_free(name);
        else
            g_ptr_array_add(gpus, name);
    }
    return gpus;
}

char *kc_kernel_release(void)
{
    struct utsname u;
    return uname(&u) == 0 ? g_strdup(u.release) : NULL;
}

gboolean kc_disk_usage(const char *path, guint64 *total, guint64 *avail)
{
    struct statvfs s;
    if (statvfs(path, &s) != 0)
        return FALSE;
    *total = (guint64)s.f_blocks * s.f_frsize;
    *avail = (guint64)s.f_bavail * s.f_frsize;
    return TRUE;
}

gboolean kc_uptime_load(guint64 *seconds)
{
    g_autofree char *s = kc_read_line("/proc/uptime");
    if (!s)
        return FALSE;
    *seconds = (guint64)g_ascii_strtod(s, NULL);
    return TRUE;
}

char *kc_format_duration(guint64 s)
{
    guint64 d = s / 86400, h = s % 86400 / 3600, m = s % 3600 / 60;
    if (d)
        return g_strdup_printf("%" G_GUINT64_FORMAT " %s, %" G_GUINT64_FORMAT " h", d, d == 1 ? "day" : "days", h);
    if (h)
        return g_strdup_printf("%" G_GUINT64_FORMAT " h %" G_GUINT64_FORMAT " min", h, m);
    return g_strdup_printf("%" G_GUINT64_FORMAT " min", m);
}
