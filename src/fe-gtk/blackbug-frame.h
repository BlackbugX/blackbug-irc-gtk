/* Blackbug.IRC — frameless main window. See blackbug-frame.c */
#ifndef BLACKBUG_FRAME_H
#define BLACKBUG_FRAME_H

#include <gtk/gtk.h>

/* strip the WM decoration off `win` and put a custom 🐞 title strip at the
 * top of `box` (min/max/close line-icon buttons, drag-to-move, rounded). */
void blackbug_frame_init (GtkWidget *win, GtkWidget *box);

/* strip a dialog's WM decoration and give it a flat rounded 🐞 title strip */
void blackbug_frame_dialog (GtkWidget *win, const char *title);

#endif
