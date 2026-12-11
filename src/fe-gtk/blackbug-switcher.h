/* Blackbug.IRC — quick channel switcher (Ctrl+P). See blackbug-switcher.c */
#ifndef BLACKBUG_SWITCHER_H
#define BLACKBUG_SWITCHER_H

#include <gtk/gtk.h>

void blackbug_switcher_show (void);
gboolean blackbug_switcher_accel (GtkAccelGroup *g, GObject *o, guint key, GdkModifierType mod);

#endif
