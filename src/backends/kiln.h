#pragma once
#include <glib.h>

/* A kiln profile file. The file name (without .toml) is the profile name;
 * kiln refuses files whose [profile] name differs. */
typedef struct {
    char *name;
    char *description;
    char *path;
    gboolean active;
} KcProfile;

void kc_profile_free(KcProfile *p);

/* kiln's rule: a-z, 0-9, '-' and '_', at most 64 characters. */
gboolean kc_profile_name_valid(const char *name);

/* description = "..." from the [profile] table; NULL if missing. */
char *kc_toml_profile_description(const char *text);

/* Names of [profiles.NAME] tables in kiln's state.toml. */
GPtrArray *kc_state_active_names(const char *text);

/* Profiles kiln finds, in its search order (the first file with a name
 * wins), sorted by name. dirs NULL: kiln's own directories. */
GPtrArray *kc_kiln_profiles_in(const char *const *dirs, const char *state_text);
GPtrArray *kc_kiln_profiles(void);

/* pkexec argv. NULL if the profile fails validation. Free with g_strfreev.
 * apply takes the file path: under pkexec, kiln can't see the user's
 * ~/.config/kiln/profiles by name. */
char **kc_kiln_apply_argv(const KcProfile *p);
char **kc_kiln_remove_argv(const KcProfile *p);
