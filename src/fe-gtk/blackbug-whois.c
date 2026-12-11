/* CloudIRC WHOIS profile card (Blackbug fork of HexChat).
 *
 * proto-irc.c collects a user-initiated WHOIS and calls fe_whois_card() at
 * end-of-whois; we pop a compact, readable profile dialog instead of making the
 * user scan scattered text lines — the colourful WHOIS card from Blackbug.IRC
 * Neo, brought to the desktop client. */

#include <string.h>
#include <time.h>

#include <gtk/gtk.h>

#include "../common/hexchat.h"
#include "../common/fe.h"
#include "fe-gtk.h"
#include "blackbug-frame.h"
#include "maingui.h"
#include "gtkutil.h"
#include "palette.h"
#include "blackbug-avatar.h"
#include "blackbug-themes.h"

#define WHOIS_AVATAR_PX 72

#define WHOIS_AVATAR_ZOOM 240

/* the currently-open card, so an instant (userlist) card can be replaced in
 * place by the full WHOIS result for the same nick (no second window, no lag). */
static GtkWidget *g_card = NULL;
static char g_card_nick[64];

static void
card_gone (GtkWidget *w, gpointer d)
{
	if (w == g_card)
	{
		g_card = NULL;
		g_card_nick[0] = 0;
	}
}

/* flatten every button in a dialog's action area (no 3D/emboss) */
static void
flatten_dialog_buttons (GtkWidget *dlg)
{
	GtkWidget *aa = gtk_dialog_get_action_area (GTK_DIALOG (dlg));
	GList *kids, *l;

	if (!aa)
		return;
	kids = gtk_container_get_children (GTK_CONTAINER (aa));
	for (l = kids; l; l = l->next)
		if (GTK_IS_BUTTON (l->data))
		{
			gtk_button_set_relief (GTK_BUTTON (l->data), GTK_RELIEF_NONE);
			gtk_widget_set_can_focus (GTK_WIDGET (l->data), FALSE);
		}
	g_list_free (kids);
}

/* click the card avatar -> a larger popup of the same image (IRCCloud photo if
 * we have one, otherwise an enlarged letter avatar) */
static void
whois_avatar_zoom (GtkButton *btn, gpointer data)
{
	const char *uid = g_object_get_data (G_OBJECT (btn), "blackbug_uid");
	const char *nick = g_object_get_data (G_OBJECT (btn), "blackbug_nick");
	GdkPixbuf *full, *big = NULL;
	GtkWidget *dlg, *content, *img;

	(void) data;
	if (uid)
	{
		full = blackbug_avatar_get (uid, NULL, NULL);	/* cached photo? */
		if (full)
			big = blackbug_avatar_circular (full, WHOIS_AVATAR_ZOOM);
	}
	if (!big && nick)
		big = blackbug_letter_avatar (nick, WHOIS_AVATAR_ZOOM);	/* letter fallback */
	if (!big)
		return;

	dlg = gtk_dialog_new_with_buttons (_("Avatar"), GTK_WINDOW (parent_window),
									   GTK_DIALOG_DESTROY_WITH_PARENT,
									   GTK_STOCK_CLOSE, GTK_RESPONSE_CLOSE, NULL);
	gtk_container_set_border_width (GTK_CONTAINER (dlg), 12);
	content = gtk_dialog_get_content_area (GTK_DIALOG (dlg));
	img = gtk_image_new_from_pixbuf (big);
	g_object_unref (big);
	gtk_container_add (GTK_CONTAINER (content), img);
	flatten_dialog_buttons (dlg);
	g_signal_connect (G_OBJECT (dlg), "response",
					  G_CALLBACK (gtk_widget_destroy), NULL);
	blackbug_frame_dialog (dlg, "Avatar");
	gtk_widget_show_all (dlg);
}

/* set a square, scaled avatar on the card's image (called sync if cached, or
 * async when the download lands) */
static void
whois_avatar_ready (const char *uid, GdkPixbuf *pix, gpointer user)
{
	GtkWidget *img = user;	/* ref was taken by the requester */

	(void) uid;
	if (pix && GTK_IS_IMAGE (img))
	{
		GdkPixbuf *s = blackbug_avatar_circular (pix, WHOIS_AVATAR_PX);
		if (s)
		{
			gtk_image_set_from_pixbuf (GTK_IMAGE (img), s);
			g_object_unref (s);
			gtk_widget_show (img);
		}
	}
	g_object_unref (img);
}

/* (re)draw a connector label with the given monospace glyph in accent colour */
static void
set_conn_glyph (GtkWidget *conn, const char *glyph)
{
	unsigned int accent;
	char acc[8];
	char *m;

	blackbug_theme_current (NULL, NULL, &accent, NULL);
	g_snprintf (acc, sizeof acc, "#%06x", accent);
	m = g_markup_printf_escaped ("<span font_family='monospace' foreground='%s'>%s</span>",
										acc, glyph);
	gtk_label_set_markup (GTK_LABEL (conn), m);
	g_free (m);
}

/* add one tree row "glyph  <name>  <value>" to the 3-column table; value may
 * be NULL for label-only rows (e.g. a subtree parent). Returns the connector
 * label so the caller can re-draw it (closer glyph, subtree rails). */
static GtkWidget *
add_tree_row (GtkWidget *grid, int *row, const char *glyph,
			  const char *name, const char *value)
{
	GtkWidget *conn, *l, *v = NULL;
	unsigned int accent, dim;
	char acc[8], dm[8];
	char *m;

	blackbug_theme_current (NULL, NULL, &accent, &dim);
	g_snprintf (acc, sizeof acc, "#%06x", accent);
	g_snprintf (dm, sizeof dm, "#%06x", dim);

	conn = gtk_label_new (NULL);
	m = g_markup_printf_escaped ("<span font_family='monospace' foreground='%s'>%s</span>",
										acc, glyph);
	gtk_label_set_markup (GTK_LABEL (conn), m);
	g_free (m);
	gtk_misc_set_alignment (GTK_MISC (conn), 1.0, 0.0);
	gtk_table_attach (GTK_TABLE (grid), conn, 0, 1, *row, *row + 1,
					  GTK_FILL, GTK_FILL, 0, 0);

	l = gtk_label_new (NULL);
	m = g_markup_printf_escaped ("<span foreground='%s' size='small'>%s</span>", dm, name);
	gtk_label_set_markup (GTK_LABEL (l), m);
	g_free (m);
	gtk_misc_set_alignment (GTK_MISC (l), 0.0, 0.0);
	gtk_table_attach (GTK_TABLE (grid), l, 1, 2, *row, *row + 1,
					  GTK_FILL, GTK_FILL, 0, 0);

	if (value && value[0])
	{
		v = gtk_label_new (value);
		gtk_label_set_selectable (GTK_LABEL (v), TRUE);
		gtk_misc_set_alignment (GTK_MISC (v), 0.0, 0.0);
		gtk_label_set_line_wrap (GTK_LABEL (v), TRUE);
		gtk_label_set_max_width_chars (GTK_LABEL (v), 42);
		gtk_table_attach (GTK_TABLE (grid), v, 2, 3, *row, *row + 1,
						  GTK_FILL | GTK_EXPAND, GTK_FILL, 0, 0);
	}

	(*row)++;
	return conn;
}

/* a subtree leaf: "rail glyph  <text>" with plain selectable text after it.
 * Returns the leaf's connector label (for rail re-drawing). */
static GtkWidget *
add_tree_leaf (GtkWidget *grid, int *row, const char *glyph, const char *text)
{
	GtkWidget *conn, *l;
	unsigned int accent;
	char acc[8];
	char *m;

	blackbug_theme_current (NULL, NULL, &accent, NULL);
	g_snprintf (acc, sizeof acc, "#%06x", accent);

	conn = gtk_label_new (NULL);
	m = g_markup_printf_escaped ("<span font_family='monospace' foreground='%s'>%s</span>",
										acc, glyph);
	gtk_label_set_markup (GTK_LABEL (conn), m);
	g_free (m);
	gtk_misc_set_alignment (GTK_MISC (conn), 1.0, 0.0);
	gtk_table_attach (GTK_TABLE (grid), conn, 0, 1, *row, *row + 1,
					  GTK_FILL, GTK_FILL, 0, 0);

	l = gtk_label_new (text);
	gtk_label_set_selectable (GTK_LABEL (l), TRUE);
	gtk_misc_set_alignment (GTK_MISC (l), 0.0, 0.0);
	gtk_table_attach (GTK_TABLE (grid), l, 1, 3, *row, *row + 1,
					  GTK_FILL | GTK_EXPAND, GTK_FILL, 0, 0);
	(*row)++;

	return conn;
}

/* add one tree branch "├─  <name>  <value>"; empty values are skipped
 * entirely. Returns the connector label (NULL when the row was skipped). */
static GtkWidget *
add_branch (GtkWidget *grid, int *row, const char *name, const char *value)
{
	if (!value || !value[0])
		return NULL;

	return add_tree_row (grid, row, "├─", name, value);
}

/* redraw the final branch's connector as the tree closer */
static void
close_tree (GtkWidget *last_conn)
{
	if (last_conn)
		set_conn_glyph (last_conn, "└─");
}

void
fe_whois_card (server *serv, struct whois_card_info *info)
{
	GtkWidget *dialog, *content, *vbox, *title, *grid, *root, *last_conn = NULL;
	GtkWidget *c, *chan_conn = NULL;
	GSList *chan_leaves = NULL, *ll;
	char buf[320];
	int row = 0;

	(void) serv;
	if (!info || !info->nick[0])
		return;

	/* replace an open card for the SAME nick (the instant card → full upgrade) */
	if (g_card && !g_ascii_strcasecmp (g_card_nick, info->nick))
		gtk_widget_destroy (g_card);

	dialog = gtk_dialog_new_with_buttons (
		_("Profile"), GTK_WINDOW (parent_window),
		GTK_DIALOG_DESTROY_WITH_PARENT,
		GTK_STOCK_CLOSE, GTK_RESPONSE_CLOSE, NULL);
	gtk_window_set_role (GTK_WINDOW (dialog), "whois_card");
	gtk_container_set_border_width (GTK_CONTAINER (dialog), 10);
	g_card = dialog;
	g_strlcpy (g_card_nick, info->nick, sizeof g_card_nick);
	g_signal_connect (G_OBJECT (dialog), "destroy", G_CALLBACK (card_gone), NULL);

	content = gtk_dialog_get_content_area (GTK_DIALOG (dialog));
	vbox = gtk_vbox_new (FALSE, 8);
	gtk_container_add (GTK_CONTAINER (content), vbox);

	/* the tree root: avatar + nick side by side, branches hang below it */
	root = gtk_hbox_new (FALSE, 10);
	gtk_box_pack_start (GTK_BOX (vbox), root, FALSE, FALSE, 0);

	/* Avatar — every profile card gets one: a generated hash-coloured letter
	 * avatar by default, upgraded to the IRCCloud photo when available. Click
	 * to enlarge. */
	{
		char *uid = blackbug_irccloud_uid (info->user);
		GtkWidget *img = gtk_image_new ();
		GtkWidget *btn = gtk_button_new ();	/* clickable -> zoom */
		GdkPixbuf *initial;

		gtk_button_set_relief (GTK_BUTTON (btn), GTK_RELIEF_NONE);
		gtk_widget_set_tooltip_text (btn, _("Click to enlarge"));
		gtk_container_add (GTK_CONTAINER (btn), img);
		gtk_box_pack_start (GTK_BOX (root), btn, FALSE, FALSE, 0);

		g_object_set_data_full (G_OBJECT (btn), "blackbug_nick",
								g_strdup (info->nick), g_free);
		if (uid)
			g_object_set_data_full (G_OBJECT (btn), "blackbug_uid",
									g_strdup (uid), g_free);
		g_signal_connect (G_OBJECT (btn), "clicked",
						  G_CALLBACK (whois_avatar_zoom), NULL);

		/* show something immediately: photo if cached, else letter avatar */
		initial = blackbug_avatar_for_nick (info->nick, WHOIS_AVATAR_PX);
		if (initial)
		{
			gtk_image_set_from_pixbuf (GTK_IMAGE (img), initial);
			g_object_unref (initial);
			gtk_widget_show (img);
		}

		/* IRCCloud: kick an async fetch to upgrade the letter -> real photo */
		if (uid)
		{
			GdkPixbuf *pix = blackbug_avatar_get (uid, whois_avatar_ready,
												  g_object_ref (img));
			if (pix)
				whois_avatar_ready (uid, pix, img);	/* cache hit; drops our ref */
		}
		g_free (uid);
	}

	/* big nick heading, tinted with its own hash colour-ish accent */
	title = gtk_label_new (NULL);
	{
		char *m = g_markup_printf_escaped (
			"<span size='xx-large' weight='bold'>%s</span>", info->nick);
		gtk_label_set_markup (GTK_LABEL (title), m);
		g_free (m);
	}
	gtk_misc_set_alignment (GTK_MISC (title), 0.0, 0.5);
	gtk_box_pack_start (GTK_BOX (root), title, FALSE, FALSE, 0);

	grid = gtk_table_new (1, 3, FALSE);
	gtk_table_set_row_spacings (GTK_TABLE (grid), 5);
	gtk_table_set_col_spacings (GTK_TABLE (grid), 12);
	gtk_box_pack_start (GTK_BOX (vbox), grid, TRUE, TRUE, 0);

	if (info->user[0] || info->host[0])
	{
		g_snprintf (buf, sizeof buf, "%s@%s", info->user, info->host);
		c = add_branch (grid, &row, _("host"), buf);
		if (c)
			last_conn = c;
	}

	c = add_branch (grid, &row, _("real name"), info->realname);
	if (c)
		last_conn = c;

	c = add_branch (grid, &row, _("account"), info->account);
	if (c)
		last_conn = c;

	c = add_branch (grid, &row, _("server"), info->server);
	if (c)
		last_conn = c;

	if (info->channels[0])
	{
		gchar **chans = g_strsplit (info->channels, " ", 0);
		GSList *ll;
		GtkWidget *conn, *leaf;
		int remaining = 0, i;

		for (i = 0; chans[i]; i++)
			if (chans[i][0])
				remaining++;

		conn = add_tree_row (grid, &row, "├─", _("channels"), NULL);
		last_conn = conn;
		chan_conn = conn;

		for (i = 0; chans[i]; i++)
		{
			char glyph[16];

			if (!chans[i][0])
				continue;
			g_snprintf (glyph, sizeof glyph, "│  %s",
						(remaining > 1) ? "├─" : "└─");
			leaf = add_tree_leaf (grid, &row, glyph, chans[i]);
			chan_leaves = g_slist_append (chan_leaves, leaf);
			remaining--;
		}

		g_strfreev (chans);
	}

	c = add_branch (grid, &row, _("real ip"), info->actual);
	if (c)
		last_conn = c;

	c = add_branch (grid, &row, _("away"), info->away);
	if (c)
		last_conn = c;

	if (info->idle >= 0)
	{
		long s = info->idle;
		if (s >= 3600)
			g_snprintf (buf, sizeof buf, "%ldh %ldm %lds",
						s / 3600, (s / 60) % 60, s % 60);
		else if (s >= 60)
			g_snprintf (buf, sizeof buf, "%ldm %lds", s / 60, s % 60);
		else
			g_snprintf (buf, sizeof buf, "%lds", s);
		c = add_branch (grid, &row, _("idle"), buf);
		if (c)
			last_conn = c;
	}

	if (info->signon > 0)
	{
		time_t t = (time_t) info->signon;
		char *tim = ctime (&t);
		if (tim)
		{
			char tbuf[64];
			g_strlcpy (tbuf, tim, sizeof tbuf);
			g_strchomp (tbuf);	/* drop trailing newline */
			c = add_branch (grid, &row, _("signed on"), tbuf);
			if (c)
				last_conn = c;
		}
	}

	close_tree (last_conn);	/* final branch becomes └─ */

	/* the channels subtree turned out to be the last branch? its leaves keep
	 * hanging, so drop their continuing rail and close the parent too */
	if (chan_conn && last_conn == chan_conn)
	{
		set_conn_glyph (chan_conn, "└─");
		for (ll = chan_leaves; ll; ll = ll->next)
			if (ll->next)
				set_conn_glyph (GTK_WIDGET (ll->data), "   ├─");
		if (chan_leaves)
			set_conn_glyph (GTK_WIDGET (g_slist_last (chan_leaves)->data),
							"   └─");
	}
	g_slist_free (chan_leaves);

	flatten_dialog_buttons (dialog);
	g_signal_connect (G_OBJECT (dialog), "response",
					  G_CALLBACK (gtk_widget_destroy), NULL);
	blackbug_frame_dialog (dialog, "WHOIS");
	gtk_widget_show_all (dialog);
}
