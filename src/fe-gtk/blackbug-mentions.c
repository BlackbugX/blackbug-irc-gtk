/* Blackbug.IRC — mentions feed ("notification bell").
 *
 * Every time your nick is highlighted in a channel, inbound_chanmsg() calls
 * fe_mention_add(). We keep a capped, in-memory log and show it in a small
 * window (Window ▸ Mentions, or the 🔔 button): time, network, channel, who,
 * and the message — double-click a row to jump straight back to that buffer. */

#include <string.h>
#include <time.h>

#include <gtk/gtk.h>

#include "../common/hexchat.h"
#include "../common/hexchatc.h"
#include "../common/fe.h"
#include "../common/server.h"
#include "../common/util.h"
#include "fe-gtk.h"
#include "maingui.h"
#include "gtkutil.h"
#include "pixmaps.h"
#include "blackbug-icons.h"
#include "blackbug-frame.h"
#include "blackbug-mentions.h"

#define MENTION_MAX 250

typedef struct
{
	char when[8];		/* HH:MM */
	char *net;
	char *chan;
	char *from;
	char *text;
	session *sess;		/* for jump; validated with is_session() */
} Mention;

enum { C_WHEN, C_NET, C_CHAN, C_FROM, C_TEXT, C_SESS, N_COLS };

static GSList *mentions = NULL;		/* newest first */
static int mention_count = 0;
static GtkWidget *mention_win = NULL;
static GtkListStore *mention_store = NULL;

static int unread = 0;				/* unread mentions since the feed was opened */
static GSList *bells = NULL;			/* menubar 🔔 items to badge */

#define BELL_GLYPH "\360\237\224\224"	/* 🔔 */

/* update every registered menubar bell with the current unread count */
static void
bell_update (void)
{
	char buf[32];
	GSList *l;

	if (unread > 0)
		g_snprintf (buf, sizeof buf, BELL_GLYPH " %d", unread);
	else
		g_strlcpy (buf, BELL_GLYPH, sizeof buf);

	for (l = bells; l; l = l->next)
	{
		GtkWidget *child = gtk_bin_get_child (GTK_BIN (l->data));
		if (GTK_IS_LABEL (child))
			gtk_label_set_text (GTK_LABEL (child), buf);
	}
}

static void
bell_gone (gpointer data, GObject *gone)
{
	bells = g_slist_remove (bells, gone);
}

void
blackbug_mentions_register_bell (GtkWidget *item)
{
	bells = g_slist_prepend (bells, item);
	g_object_weak_ref (G_OBJECT (item), bell_gone, NULL);
	bell_update ();	/* set its initial label */
}

static void
mention_free (Mention *m)
{
	g_free (m->net);
	g_free (m->chan);
	g_free (m->from);
	g_free (m->text);
	g_free (m);
}

static void
store_prepend (Mention *m)
{
	GtkTreeIter it;
	if (!mention_store)
		return;
	gtk_list_store_insert_with_values (mention_store, &it, 0,
		C_WHEN, m->when, C_NET, m->net, C_CHAN, m->chan,
		C_FROM, m->from, C_TEXT, m->text, C_SESS, m->sess, -1);
}

void
fe_mention_add (session *sess, const char *from, const char *text)
{
	Mention *m;
	char *stripped;
	time_t t = time (0);
	struct tm *lt = localtime (&t);

	if (!sess || !from || !text)
		return;

	m = g_new0 (Mention, 1);
	if (lt)
		strftime (m->when, sizeof m->when, "%H:%M", lt);
	m->net = g_strdup (sess->server && sess->server->network
					   ? server_get_network (sess->server, TRUE) : "");
	m->chan = g_strdup (sess->channel[0] ? sess->channel : "");
	m->from = g_strdup (from);
	stripped = strip_color (text, -1, STRIP_ALL);
	m->text = g_strdup (stripped ? stripped : text);
	if (stripped)
		g_free (stripped);
	m->sess = sess;

	mentions = g_slist_prepend (mentions, m);
	mention_count++;

	/* cap the log */
	if (mention_count > MENTION_MAX)
	{
		GSList *last = g_slist_last (mentions);
		if (last)
		{
			mention_free (last->data);
			mentions = g_slist_delete_link (mentions, last);
			mention_count--;
		}
	}

	store_prepend (m);

	/* badge the menubar bell — unless the feed is already open */
	if (!mention_win)
	{
		unread++;
		bell_update ();
	}
}

static void
mention_row_activated (GtkTreeView *tv, GtkTreePath *path,
					   GtkTreeViewColumn *col, gpointer data)
{
	GtkTreeModel *model = gtk_tree_view_get_model (tv);
	GtkTreeIter it;
	session *sess = NULL;

	if (!gtk_tree_model_get_iter (model, &it, path))
		return;
	gtk_tree_model_get (model, &it, C_SESS, &sess, -1);
	if (sess && is_session (sess))
		mg_bring_tofront_sess (sess);
}

static void
mention_clear_cb (GtkWidget *w, gpointer data)
{
	g_slist_free_full (mentions, (GDestroyNotify) mention_free);
	mentions = NULL;
	mention_count = 0;
	if (mention_store)
		gtk_list_store_clear (mention_store);
}

static void
mention_win_destroy (GtkWidget *w, gpointer data)
{
	mention_win = NULL;
	mention_store = NULL;
}

static void
add_col (GtkWidget *tv, const char *title, int col, int width)
{
	GtkCellRenderer *r = gtk_cell_renderer_text_new ();
	GtkTreeViewColumn *c = gtk_tree_view_column_new_with_attributes (
		title, r, "text", col, NULL);
	if (width > 0)
	{
		gtk_tree_view_column_set_sizing (c, GTK_TREE_VIEW_COLUMN_FIXED);
		gtk_tree_view_column_set_fixed_width (c, width);
	}
	gtk_tree_view_column_set_resizable (c, TRUE);
	gtk_tree_view_append_column (GTK_TREE_VIEW (tv), c);
}

void
blackbug_mentions_show (void)
{
	GtkWidget *vbox, *sw, *tv, *bbox, *clear, *close;
	GSList *l;

	unread = 0;		/* opening the feed clears the badge */
	bell_update ();

	if (mention_win)
	{
		gtk_window_present (GTK_WINDOW (mention_win));
		return;
	}

	mention_win = gtk_window_new (GTK_WINDOW_TOPLEVEL);
	gtk_window_set_type_hint (GTK_WINDOW (mention_win), GDK_WINDOW_TYPE_HINT_DIALOG);
	gtk_window_set_skip_taskbar_hint (GTK_WINDOW (mention_win), TRUE);
	if (parent_window) gtk_window_set_transient_for (GTK_WINDOW (mention_win), GTK_WINDOW (parent_window));
	gtk_window_set_title (GTK_WINDOW (mention_win),
		"\360\237\224\224 Mentions \342\200\224 Blackbug.IRC");	/* 🔔 */
	gtk_window_set_default_size (GTK_WINDOW (mention_win), 620, 380);
	gtk_window_set_position (GTK_WINDOW (mention_win), GTK_WIN_POS_CENTER);
	if (pix_hexchat)
		gtk_window_set_icon (GTK_WINDOW (mention_win), pix_hexchat);
	g_signal_connect (mention_win, "destroy",
					  G_CALLBACK (mention_win_destroy), NULL);

	vbox = gtk_vbox_new (FALSE, 6);
	gtk_container_set_border_width (GTK_CONTAINER (vbox), 8);
	gtk_container_add (GTK_CONTAINER (mention_win), vbox);

	sw = gtk_scrolled_window_new (NULL, NULL);
	gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (sw),
		GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_shadow_type (GTK_SCROLLED_WINDOW (sw), GTK_SHADOW_NONE);
	gtk_box_pack_start (GTK_BOX (vbox), sw, TRUE, TRUE, 0);

	mention_store = gtk_list_store_new (N_COLS, G_TYPE_STRING, G_TYPE_STRING,
		G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_POINTER);
	tv = gtk_tree_view_new_with_model (GTK_TREE_MODEL (mention_store));
	g_object_unref (mention_store);
	gtk_tree_view_set_rules_hint (GTK_TREE_VIEW (tv), TRUE);
	add_col (tv, _("Time"), C_WHEN, 56);
	add_col (tv, _("Network"), C_NET, 110);
	add_col (tv, _("Channel"), C_CHAN, 120);
	add_col (tv, _("From"), C_FROM, 110);
	add_col (tv, _("Message"), C_TEXT, 0);
	g_signal_connect (tv, "row-activated",
					  G_CALLBACK (mention_row_activated), NULL);
	gtk_container_add (GTK_CONTAINER (sw), tv);

	/* fill from the log (newest first) */
	for (l = g_slist_reverse (g_slist_copy (mentions)); l; l = l->next)
	{
		Mention *m = l->data;
		GtkTreeIter it;
		gtk_list_store_insert_with_values (mention_store, &it, 0,
			C_WHEN, m->when, C_NET, m->net, C_CHAN, m->chan,
			C_FROM, m->from, C_TEXT, m->text, C_SESS, m->sess, -1);
	}

	bbox = gtk_hbox_new (FALSE, 6);
	gtk_box_pack_start (GTK_BOX (vbox), bbox, FALSE, FALSE, 0);
	{
		GtkWidget *hint = gtk_label_new (NULL);
		gtk_label_set_markup (GTK_LABEL (hint),
			"<span size='small'>Double-click a mention to jump back.</span>");
		gtk_misc_set_alignment (GTK_MISC (hint), 0.0, 0.5);
		gtk_box_pack_start (GTK_BOX (bbox), hint, TRUE, TRUE, 4);
	}

	clear = gtk_button_new_with_label (_("Clear"));
	gtk_button_set_relief (GTK_BUTTON (clear), GTK_RELIEF_NONE);	/* flat */
	g_signal_connect (clear, "clicked", G_CALLBACK (mention_clear_cb), NULL);
	gtk_box_pack_start (GTK_BOX (bbox), clear, FALSE, FALSE, 0);

	close = gtk_button_new_with_label (_("Close"));
	gtk_button_set_relief (GTK_BUTTON (close), GTK_RELIEF_NONE);	/* flat */
	g_signal_connect_swapped (close, "clicked",
		G_CALLBACK (gtk_widget_destroy), mention_win);
	gtk_box_pack_start (GTK_BOX (bbox), close, FALSE, FALSE, 0);

	blackbug_frame_dialog (mention_win, "Mentions");
	gtk_widget_show_all (mention_win);
}
