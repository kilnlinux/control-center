#pragma once
#include <glib.h>

/* An XDG autostart entry (.desktop file in an autostart directory). */
typedef struct {
    char *id;         /* file name, e.g. "nm-applet.desktop" */
    char *path;       /* the file that wins: the user's copy if there is one */
    char *name;
    char *icon;
    char *program;    /* basename of Exec's program, for matching /proc/PID/comm */
    gboolean enabled;
} KcAutostart;

void kc_autostart_free(KcAutostart *a);

/* Entries that start in `desktop` (an XDG_CURRENT_DESKTOP value such as
 * "XFCE"), sorted by name. The user directory overrides the system ones by
 * file name, as the XDG autostart spec says. */
GPtrArray *kc_autostart_list_in(const char *user_dir, const char *const *system_dirs, const char *desktop);
GPtrArray *kc_autostart_list(void);

/* Turn an entry on or off by writing the user's copy with Hidden set.
 * Reversible: switching back writes Hidden=false. */
gboolean kc_autostart_set_in(const char *user_dir, KcAutostart *a, gboolean enabled, GError **error);
gboolean kc_autostart_set(KcAutostart *a, gboolean enabled, GError **error);

/* Is this process name (an executable's name, or a comm the kernel cut to
 * 15 characters) this program? */
gboolean kc_comm_matches(const char *comm, const char *program);
