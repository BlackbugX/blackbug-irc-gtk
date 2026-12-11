/* Blackbug.IRC — frameless main window.
 *
 * Drops the window-manager title bar (no "_ □ x") and gives the main window
 * its own flat title strip: 🐞 brand on the left, line-icon minimise /
 * maximise / close buttons on the right, drag-to-move, double-click to
 * maximise. The window gets softly rounded corners (squared when maximised),
 * matching the login/splash card.
 *
 * Resize: with no WM border, use xfwm's Alt+right-drag, or the maximise
 * button. (A corner grip can come later.)
 */

#include <string.h>

#include <gtk/gtk.h>

#include "../common/hexchat.h"
#include "fe-gtk.h"
#include "blackbug-icons.h"
#include "blackbug-frame.h"

#define TB_ICON 15		/* titlebar icon size */
#define TB_RADIUS 12		/* rounded-corner radius */

static void
rounded_rect (cairo_t *cr, double x, double y, double w, double h, double r)
{
	cairo_new_sub_path (cr);
	cairo_arc (cr, x + w - r, y + r,     r, -G_PI / 2, 0);
	cairo_arc (cr, x + w - r, y + h - r, r, 0,          G_PI / 2);
	cairo_arc (cr, x + r,     y + h - r, r, G_PI / 2,   G_PI);
	cairo_arc (cr, x + r,     y + r,     r, G_PI,       1.5 * G_PI);
	cairo_close_path (cr);
}

static gboolean
win_is_max (GtkWidget *win)
{
	GdkWindow *gw = gtk_widget_get_window (win);
	GdkWindowState st = gw ? gdk_window_get_state (gw) : 0;
	return (st & (GDK_WINDOW_STATE_MAXIMIZED | GDK_WINDOW_STATE_FULLSCREEN)) != 0;
}

/* keep the rounded-corner shape in sync with the window size */
static void
frame_shape (GtkWidget *win, GtkAllocation *alloc, gpointer unused)
{
	GdkPixmap *mask;
	cairo_t *cr;
	int w = alloc->width, h = alloc->height;

	if (w <= 1 || h <= 1)
		return;

	if (win_is_max (win))	/* maximised windows are square, edge-to-edge */
	{
		gtk_widget_shape_combine_mask (win, NULL, 0, 0);
		return;
	}

	mask = gdk_pixmap_new (NULL, w, h, 1);	/* 1-bit shape bitmap */
	cr = gdk_cairo_create (mask);
	cairo_set_operator (cr, CAIRO_OPERATOR_CLEAR);
	cairo_paint (cr);
	cairo_set_operator (cr, CAIRO_OPERATOR_SOURCE);
	cairo_set_source_rgb (cr, 1, 1, 1);
	rounded_rect (cr, 0, 0, w, h, TB_RADIUS);
	cairo_fill (cr);
	cairo_destroy (cr);

	gtk_widget_shape_combine_mask (win, mask, 0, 0);
	g_object_unref (mask);
}

static void
toggle_max (GtkWidget *win)
{
	if (win_is_max (win))
		gtk_window_unmaximize (GTK_WINDOW (win));
	else
		gtk_window_maximize (GTK_WINDOW (win));
}

static gboolean
titlebar_press (GtkWidget *w, GdkEventButton *ev, gpointer winp)
{
	GtkWidget *win = winp;

	if (ev->button == 1 && ev->type == GDK_2BUTTON_PRESS)
	{
		toggle_max (win);
		return TRUE;
	}
	if (ev->button == 1)	/* drag the window */
	{
		gtk_window_begin_move_drag (GTK_WINDOW (win), ev->button,
									ev->x_root, ev->y_root, ev->time);
		return TRUE;
	}
	return FALSE;
}

static void min_cb   (GtkWidget *b, gpointer winp) { gtk_window_iconify (GTK_WINDOW (winp)); }
static void max_cb   (GtkWidget *b, gpointer winp) { toggle_max (winp); }

static void
close_cb (GtkWidget *b, gpointer winp)
{
	GtkWidget *win = winp;
	GdkEvent ev;

	/* route through the window's delete_event so HexChat's close/tray/quit
	 * logic runs exactly as if you'd clicked the WM's X */
	memset (&ev, 0, sizeof ev);
	ev.any.type = GDK_DELETE;
	ev.any.window = gtk_widget_get_window (win);
	if (ev.any.window)
		g_object_ref (ev.any.window);
	if (!gtk_widget_event (win, &ev))
		gtk_widget_destroy (win);
	if (ev.any.window)
		g_object_unref (ev.any.window);
}

static GtkWidget *
frame_btn (const char *icon, const char *tip, GCallback cb, gpointer win)
{
	GtkWidget *b = gtk_button_new ();
	GdkPixbuf *pb = blackbug_ui_icon (icon, TB_ICON);
	GtkWidget *img = gtk_image_new_from_pixbuf (pb);

	if (pb)
		g_object_unref (pb);
	gtk_button_set_image (GTK_BUTTON (b), img);
	gtk_button_set_relief (GTK_BUTTON (b), GTK_RELIEF_NONE);
	gtk_widget_set_can_focus (b, FALSE);
	gtk_widget_set_tooltip_text (b, tip);
	g_signal_connect (b, "clicked", cb, win);
	return b;
}

/* build the custom title strip at the top of `box`, and strip WM decoration */
void
blackbug_frame_init (GtkWidget *win, GtkWidget *box)
{
	GtkWidget *ebox, *bar, *brand, *spacer;
	char *mk;

	gtk_window_set_decorated (GTK_WINDOW (win), FALSE);

	ebox = gtk_event_box_new ();
	gtk_widget_add_events (ebox, GDK_BUTTON_PRESS_MASK);
	g_signal_connect (ebox, "button-press-event", G_CALLBACK (titlebar_press), win);

	bar = gtk_hbox_new (FALSE, 1);
	gtk_container_set_border_width (GTK_CONTAINER (bar), 2);
	gtk_container_add (GTK_CONTAINER (ebox), bar);

	brand = gtk_label_new (NULL);
	mk = g_strdup_printf ("<span weight='bold'>\360\237\220\236  Blackbug.IRC</span>");
	gtk_label_set_markup (GTK_LABEL (brand), mk);
	g_free (mk);
	gtk_misc_set_padding (GTK_MISC (brand), 6, 0);
	gtk_box_pack_start (GTK_BOX (bar), brand, FALSE, FALSE, 0);

	/* the stretchy middle is also a drag handle */
	spacer = gtk_label_new (NULL);
	gtk_box_pack_start (GTK_BOX (bar), spacer, TRUE, TRUE, 0);

	gtk_box_pack_start (GTK_BOX (bar),
		frame_btn ("minimize", _("Minimise"), G_CALLBACK (min_cb), win), FALSE, FALSE, 0);
	gtk_box_pack_start (GTK_BOX (bar),
		frame_btn ("maximize", _("Maximise / restore"), G_CALLBACK (max_cb), win), FALSE, FALSE, 0);
	gtk_box_pack_start (GTK_BOX (bar),
		frame_btn ("close", _("Close"), G_CALLBACK (close_cb), win), FALSE, FALSE, 0);

	gtk_box_pack_start (GTK_BOX (box), ebox, FALSE, FALSE, 0);
	gtk_widget_show_all (ebox);

	/* rounded corners, kept in sync with size / maximise state */
	g_signal_connect (win, "size-allocate", G_CALLBACK (frame_shape), NULL);
}

/* --- dialogs: same flat/rounded treatment with just a title + ✕ close --- */

static gboolean
dlg_titlebar_press (GtkWidget *w, GdkEventButton *ev, gpointer winp)
{
	if (ev->button == 1)
	{
		gtk_window_begin_move_drag (GTK_WINDOW (winp), ev->button,
									ev->x_root, ev->y_root, ev->time);
		return TRUE;
	}
	return FALSE;
}

/* Strip a dialog/secondary window's WM decoration and give it a flat 🐞 title
 * strip (title + ✕) and rounded corners. Reparents the window's single child
 * under the strip, so call it after the content is built. */
void
blackbug_frame_dialog (GtkWidget *win, const char *title)
{
	GtkWidget *child, *vbox, *ebox, *bar, *lbl, *spacer;
	char *mk;

	if (!win || !GTK_IS_WINDOW (win))
		return;

	gtk_window_set_decorated (GTK_WINDOW (win), FALSE);

	child = gtk_bin_get_child (GTK_BIN (win));
	if (child)
	{
		g_object_ref (child);
		gtk_container_remove (GTK_CONTAINER (win), child);
	}

	vbox = gtk_vbox_new (FALSE, 0);
	gtk_container_add (GTK_CONTAINER (win), vbox);

	ebox = gtk_event_box_new ();
	gtk_widget_add_events (ebox, GDK_BUTTON_PRESS_MASK);
	g_signal_connect (ebox, "button-press-event", G_CALLBACK (dlg_titlebar_press), win);

	bar = gtk_hbox_new (FALSE, 1);
	gtk_container_set_border_width (GTK_CONTAINER (bar), 2);
	gtk_container_add (GTK_CONTAINER (ebox), bar);

	lbl = gtk_label_new (NULL);
	mk = g_markup_printf_escaped ("<span weight='bold'>\360\237\220\236  %s</span>",
								  title ? title : "");
	gtk_label_set_markup (GTK_LABEL (lbl), mk);
	g_free (mk);
	gtk_misc_set_padding (GTK_MISC (lbl), 6, 0);
	gtk_box_pack_start (GTK_BOX (bar), lbl, FALSE, FALSE, 0);

	spacer = gtk_label_new (NULL);
	gtk_box_pack_start (GTK_BOX (bar), spacer, TRUE, TRUE, 0);

	gtk_box_pack_start (GTK_BOX (bar),
		frame_btn ("close", _("Close"), G_CALLBACK (close_cb), win), FALSE, FALSE, 0);

	gtk_box_pack_start (GTK_BOX (vbox), ebox, FALSE, FALSE, 0);
	if (child)
	{
		gtk_box_pack_start (GTK_BOX (vbox), child, TRUE, TRUE, 0);
		g_object_unref (child);
	}
	gtk_widget_show_all (vbox);

	g_signal_connect (win, "size-allocate", G_CALLBACK (frame_shape), NULL);
}
