/* CloudIRC splash screen (Blackbug fork of HexChat).
 *
 * A borderless, centered window shown for ~2s at launch: the app logo, the
 * "CloudIRC" wordmark, and one random quote from a small local pool — the same
 * personality touch Blackbug.IRC Neo has. It schedules its own destruction, so
 * it never blocks the main window or leaks. */

#include <glib.h>
#include <gtk/gtk.h>

#include "fe-gtk.h"
#include "pixmaps.h"
#include "cloudirc-splash.h"

static const char *const splash_quotes[] = {
	"The channel is quiet\342\200\246 suspiciously quiet.",
	"Reticulating splines over SSL\342\200\246",
	"Your seat was kept warm.",
	"Somewhere, a netsplit is healing.",
	"Encrypting your secrets at rest.",
	"Now with faces, not just nicks.",
	"Riding the cloud to the server.",
	"Lurk responsibly.",
};

static gboolean
splash_destroy_cb (gpointer win)
{
	if (GTK_IS_WIDGET (win))
		gtk_widget_destroy (GTK_WIDGET (win));
	return G_SOURCE_REMOVE;
}

void
cloudirc_splash_show (void)
{
	GtkWidget *win, *frame, *box, *img, *title, *quote;
	const char *q;
	char *markup;
	GdkColor bg;

	/* respect the user turning chrome off: if they ever set a pref to skip it,
	 * this is where it'd branch. For now it always shows, briefly. */
	win = gtk_window_new (GTK_WINDOW_POPUP);
	gtk_window_set_position (GTK_WINDOW (win), GTK_WIN_POS_CENTER_ALWAYS);
	gtk_window_set_decorated (GTK_WINDOW (win), FALSE);
	gtk_window_set_resizable (GTK_WINDOW (win), FALSE);
	gtk_window_set_type_hint (GTK_WINDOW (win), GDK_WINDOW_TYPE_HINT_SPLASHSCREEN);
	gtk_window_set_keep_above (GTK_WINDOW (win), TRUE);

	/* a dark card so it reads the same under any system theme */
	frame = gtk_event_box_new ();
	if (gdk_color_parse ("#14161c", &bg))
		gtk_widget_modify_bg (frame, GTK_STATE_NORMAL, &bg);
	gtk_container_add (GTK_CONTAINER (win), frame);

	box = gtk_vbox_new (FALSE, 10);
	gtk_container_set_border_width (GTK_CONTAINER (box), 28);
	gtk_container_add (GTK_CONTAINER (frame), box);

	if (pix_hexchat)
	{
		img = gtk_image_new_from_pixbuf (pix_hexchat);
		gtk_box_pack_start (GTK_BOX (box), img, FALSE, FALSE, 0);
	}

	title = gtk_label_new (NULL);
	gtk_label_set_markup (GTK_LABEL (title),
		"<span foreground='#e6e8ef' size='xx-large' weight='bold'>\360\237\220\236 Blackbug.IRC</span>");
	gtk_box_pack_start (GTK_BOX (box), title, FALSE, FALSE, 0);

	{
		GtkWidget *wm = gtk_label_new (NULL);
		gtk_label_set_markup (GTK_LABEL (wm),
			"<span foreground='#8b93a7' size='small'>"
			"\342\200\224 \320\262\342\204\223\316\261\302\242\320\272\320\262\317\205g.org \360\237\220\236</span>");
		gtk_box_pack_start (GTK_BOX (box), wm, FALSE, FALSE, 0);
	}

	q = splash_quotes[g_random_int_range (0, G_N_ELEMENTS (splash_quotes))];
	markup = g_markup_printf_escaped (
		"<span foreground='#8b93a7' style='italic' size='small'>%s</span>", q);
	quote = gtk_label_new (NULL);
	gtk_label_set_markup (GTK_LABEL (quote), markup);
	g_free (markup);
	gtk_box_pack_start (GTK_BOX (box), quote, FALSE, FALSE, 0);

	{
		GtkWidget *credit = gtk_label_new (NULL);
		gtk_label_set_markup (GTK_LABEL (credit),
			"<span foreground='#5c6273' size='x-small'>a fork of HexChat</span>");
		gtk_box_pack_start (GTK_BOX (box), credit, FALSE, FALSE, 0);
	}

	gtk_widget_show_all (win);

	/* self-destruct after ~1.9s; tie the timeout's life to the window so an
	 * early manual destroy can't fire the callback on freed memory */
	g_timeout_add_full (G_PRIORITY_DEFAULT, 1900, splash_destroy_cb,
						g_object_ref (win), g_object_unref);
}
