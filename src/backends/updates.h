#pragma once
#include <glib.h>

/* What `kiln-update --check` reports. */
typedef struct {
    GPtrArray *packages;  /* "kiln-center 0.2.0-1": Kiln packages with a newer release */
    char *release;        /* newer Kiln Linux release tag, or NULL */
} KcUpdates;

/* Parse kiln-update's output. Lines it doesn't know are ignored, including
 * "source changes available", which every development build would show. */
KcUpdates *kc_updates_parse(const char *text);
void kc_updates_free(KcUpdates *u);
gboolean kc_updates_any(const KcUpdates *u);

#ifndef KC_KILN_UPDATE  /* overridable at build time, for testing */
#define KC_KILN_UPDATE "/usr/bin/kiln-update"
#endif
