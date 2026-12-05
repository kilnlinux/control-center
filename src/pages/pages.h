#pragma once
#include <gtk/gtk.h>

/* Each page is built the first time it is shown. */
GtkWidget *kc_page_dashboard_new(void);
GtkWidget *kc_page_software_new(void);
GtkWidget *kc_page_lightness_new(void);
GtkWidget *kc_page_maintenance_new(void);
GtkWidget *kc_page_appearance_new(void);
GtkWidget *kc_page_about_new(void);
