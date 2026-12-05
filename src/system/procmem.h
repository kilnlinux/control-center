#pragma once
#include <glib.h>

/* Memory one program uses, all its processes together. PSS splits shared
 * pages between the processes sharing them, so the numbers add up. */
typedef struct {
    char *name;      /* executable's file name; comm for interpreters */
    guint64 pss;     /* bytes */
    guint processes;
} KcAppMem;

void kc_app_mem_free(KcAppMem *m);

/* The name to group a process under: the executable's file name (Firefox
 * renames its processes "Web Content" and the like), but the process name
 * when the executable is an interpreter running someone's script.
 * exe may be NULL or end in " (deleted)". */
char *kc_process_name(const char *exe, const char *comm);

/* Pss from /proc/PID/smaps_rollup text, in bytes; 0 if absent. */
guint64 kc_smaps_pss(const char *text);

/* Every process this user can read, grouped by name, largest first.
 * Blocks for tens of milliseconds: call it from a worker thread. */
GPtrArray *kc_app_memory_scan(void);
