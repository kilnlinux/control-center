#pragma once
#include <glib.h>

/* "pkg old -> new" lines from checkupdates: package names, in order. */
GPtrArray *kc_parse_update_lines(const char *text);

/* One package name per line (pacman -Qdtq); invalid names are dropped. */
GPtrArray *kc_parse_package_list(const char *text);

/* Total size of the files in pacman's package cache. Blocks: call it from
 * a worker thread. */
guint64 kc_pacman_cache_size(void);

/* pkexec argv to remove packages and the dependencies only they need.
 * NULL if a name is invalid or the list is empty. */
char **kc_pacman_remove_argv(GPtrArray *packages);

#define KC_PACCACHE_KEEP "1"   /* cached versions kept per package */
