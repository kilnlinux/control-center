#pragma once
#include <glib.h>

/* /etc/os-release fields used for branding. Any may be NULL. */
typedef struct {
    char *name;
    char *pretty_name;
    char *version;   /* VERSION, else VERSION_ID, else BUILD_ID */
    char *logo;      /* icon name */
    char *home_url;
} KcOsRelease;

void kc_os_release_parse(const char *text, KcOsRelease *out);
void kc_os_release_load(KcOsRelease *out);  /* /etc/os-release, then /usr/lib/os-release */
void kc_os_release_clear(KcOsRelease *os);

/* Bytes, from /proc/meminfo. */
typedef struct {
    guint64 total, available, swap_total, swap_free;
} KcMemInfo;

gboolean kc_meminfo_parse(const char *text, KcMemInfo *out);
gboolean kc_meminfo_load(KcMemInfo *out);

/* zram0, from /sys/block/zram0. Bytes. */
typedef struct {
    gboolean present;
    guint64 disksize;   /* the most it can hold */
    guint64 orig;       /* data stored, uncompressed */
    guint64 compr;      /* the same data, compressed */
    guint64 used;       /* RAM it takes, including overhead */
    char *algorithm;
} KcZram;

gboolean kc_zram_parse_mm_stat(const char *text, KcZram *out);
void kc_zram_load(KcZram *out);
void kc_zram_clear(KcZram *z);

/* "zstd" from "lzo [zstd] lz4". Newly allocated, NULL if none is selected. */
char *kc_bracketed(const char *text);

char *kc_cpu_model(const char *cpuinfo);   /* NULL if not found */
char *kc_cpu_model_load(void);

/* "Vendor Device" from pci.ids text; NULL if the vendor is unknown. */
char *kc_pci_name(const char *pci_ids, guint vendor, guint device);

/* Display adapters (DRM cards), one string each. */
GPtrArray *kc_gpus_load(void);

char *kc_kernel_release(void);
gboolean kc_disk_usage(const char *path, guint64 *total, guint64 *avail);
gboolean kc_uptime_load(guint64 *seconds);
char *kc_format_duration(guint64 seconds);   /* "3 days, 4 h", "12 min" */
