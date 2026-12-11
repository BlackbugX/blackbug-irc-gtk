/* Blackbug.IRC — quick channel switcher (Ctrl+P).
 *
 * A fuzzy jump-to-channel palette across every network/query, like Neo's
 * quick switcher. Type a few letters, Up/Down to pick, Enter to jump, Esc to
 * close. Matching is a case-insensitive subsequence over "network channel",
 * ranked substring > prefix > scattered, shorter names first.
 */

#include <string.h>

#include <gtk/gtk.h>
#include <gdk/gdkkeysyms.h>

#include "../common/hexchat.h"
#include "../common/hexchatc.h"	/* sess_list */
#include "../common/server.h"	/* server_get_network */
#include "../common/fe.h"		/* fe_ctrl_gui */
#include "blackbug-frame.h"
#include "blackbug-switcher.h"

enum { COL_LABEL, COL_SESS, N_COLS };

static GtkWidget *sw_win;		/* the one popup, or NULL */
static GtkWidget *sw_entry;
static GtkWidget *sw_tree;
static GtkListStore *sw_store;

/* subsequence score: -1 = no match; lower is better (0 = perfect prefix) */
static int
sw_score (const char *hay, const char *needle)
{
	const char *h, *n;
	char *sub;
	int gaps = 0;

	if (!needle[0])
		return 1000;	/* empty query matches everything, neutral rank */

	sub = (char *) strstr (hay, needle);		/* assumes both lowercased */
	if (sub)
		return (int) (sub - hay);	/* substring: rank by how early it starts */

	/* scattered subsequence */
	h = hay;
	n = needle;
	while (*h && *n)
	{
		if (*h == *n)
			n++;
		else
			gaps++;
		h++;
	}
	if (*n)
		return -1;		/* ran out of haystack: no match */
	return 500 + gaps;	/* worse than any substring hit */
}

typedef struct { session *sess; char *label; char *hay; int score; } Cand;

static gint
sw_cmp (gconstpointer a, gconstpointer b)
{
	const Cand *ca = a, *cb = b;
	if (ca->score != cb->score)
		return ca->score - cb->score;
	return (gint) (strlen (ca->label) - strlen (cb->label));
}

static void
sw_rebuild (void)
{
	char *q = g_ascii_strdown (gtk_entry_get_text (GTK_ENTRY (sw_entry)), -1);
	GSList *l;
	GList *cands = NULL, *c;
	GtkTreeIter iter;
	int first = 1;

	gtk_list_store_clear (sw_store);

	for (l = sess_list; l; l = l->next)
	{
		session *sess = l->data;
		const char *net, *chan;
		char *label, *hay, *hayl;
		int sc;

		if (sess->type != SESS_CHANNEL && sess->type != SESS_DIALOG)
			continue;

		net = server_get_network (sess->server, TRUE);
		chan = sess->channel[0] ? sess->channel : "?";
		label = g_strdup_printf ("%s  \342\200\224  %s", chan, net ? net : "");
		hay = g_strdup_printf ("%s %s", chan, net ? net : "");
		hayl = g_ascii_strdown (hay, -1);
		sc = sw_score (hayl, q);
		g_free (hay);
		g_free (hayl);

		if (sc < 0)
		{
			g_free (label);
			continue;
		}
		{
			Cand *cd = g_new (Cand, 1);
			cd->sess = sess;
			cd->label = label;
			cd->score = sc;
			cands = g_list_prepend (cands, cd);
		}
	}

	cands = g_list_sort (cands, sw_cmp);

	for (c = cands; c; c = c->next)
	{
		Cand *cd = c->data;
		gtk_list_store_append (sw_store, &iter);
		gtk_list_store_set (sw_store, &iter, COL_LABEL, cd->label, COL_SESS, cd->sess, -1);
		if (first)
		{
			GtkTreeSelection *sel = gtk_tree_view_get_selection (GTK_TREE_VIEW (sw_tree));
			gtk_tree_selection_select_iter (sel, &iter);
			first = 0;
		}
		g_free (cd->label);
		g_free (cd);
	}
	g_list_free (cands);
	g_free (q);
}

static void
sw_close (void)
{
	if (sw_win)
	{
		gtk_widget_destroy (sw_win);
		sw_win = NULL;
	}
}

static void
sw_activate (void)
{
	GtkTreeSelection *sel = gtk_tree_view_get_selection (GTK_TREE_VIEW (sw_tree));
	GtkTreeIter iter;
	session *sess = NULL;

	if (gtk_tree_selection_get_selected (sel, NULL, &iter))
		gtk_tree_model_get (GTK_TREE_MODEL (sw_store), &iter, COL_SESS, &sess, -1);

	sw_close ();
	if (sess)
		fe_ctrl_gui (sess, FE_GUI_FOCUS, 0);
}

/* move the tree selection by delta rows (wrapping) */
static void
sw_move (int delta)
{
	GtkTreeSelection *sel = gtk_tree_view_get_selection (GTK_TREE_VIEW (sw_tree));
	GtkTreeModel *model = GTK_TREE_MODEL (sw_store);
	GtkTreeIter iter;
	GtkTreePath *path;
	int n = gtk_tree_model_iter_n_children (model, NULL);
	int idx = 0;

	if (n == 0)
		return;
	if (gtk_tree_selection_get_selected (sel, NULL, &iter))
	{
		path = gtk_tree_model_get_path (model, &iter);
		idx = gtk_tree_path_get_indices (path)[0];
		gtk_tree_path_free (path);
	}
	idx = (idx + delta + n) % n;
	path = gtk_tree_path_new_from_indices (idx, -1);
	gtk_tree_selection_select_path (sel, path);
	gtk_tree_view_scroll_to_cell (GTK_TREE_VIEW (sw_tree), path, NULL, FALSE, 0, 0);
	gtk_tree_path_free (path);
}

static gboolean
sw_key_press (GtkWidget *w, GdkEventKey *ev, gpointer ud)
{
	switch (ev->keyval)
	{
	case GDK_KEY_Escape:
		sw_close ();
		return TRUE;
	case GDK_KEY_Return:
	case GDK_KEY_KP_Enter:
		sw_activate ();
		return TRUE;
	case GDK_KEY_Down:
		sw_move (1);
		return TRUE;
	case GDK_KEY_Up:
		sw_move (-1);
		return TRUE;
	case GDK_KEY_Page_Down:
		sw_move (8);
		return TRUE;
	case GDK_KEY_Page_Up:
		sw_move (-8);
		return TRUE;
	}
	return FALSE;
}

static void
sw_row_activated (GtkTreeView *tv, GtkTreePath *p, GtkTreeViewColumn *col, gpointer ud)
{
	sw_activate ();
}

void
blackbug_switcher_show (void)
{
	GtkWidget *vbox, *scroll;
	GtkCellRenderer *rend;
	GtkTreeViewColumn *column;

	if (sw_win)			/* already open: just refocus the entry */
	{
		gtk_window_present (GTK_WINDOW (sw_win));
		gtk_widget_grab_focus (sw_entry);
		return;
	}

	sw_win = gtk_window_new (GTK_WINDOW_TOPLEVEL);
	gtk_window_set_title (GTK_WINDOW (sw_win), "\360\237\220\236 Jump to channel");
	gtk_window_set_type_hint (GTK_WINDOW (sw_win), GDK_WINDOW_TYPE_HINT_DIALOG);
	gtk_window_set_position (GTK_WINDOW (sw_win), GTK_WIN_POS_CENTER);
	gtk_window_set_default_size (GTK_WINDOW (sw_win), 420, 320);
	gtk_window_set_skip_taskbar_hint (GTK_WINDOW (sw_win), TRUE);
	gtk_container_set_border_width (GTK_CONTAINER (sw_win), 6);
	g_signal_connect (sw_win, "destroy", G_CALLBACK (gtk_widget_destroyed), &sw_win);
	g_signal_connect (sw_win, "key-press-event", G_CALLBACK (sw_key_press), NULL);

	vbox = gtk_vbox_new (FALSE, 6);
	gtk_container_add (GTK_CONTAINER (sw_win), vbox);

	sw_entry = gtk_entry_new ();
	gtk_box_pack_start (GTK_BOX (vbox), sw_entry, FALSE, FALSE, 0);
	g_signal_connect (sw_entry, "changed", G_CALLBACK (sw_rebuild), NULL);
	g_signal_connect (sw_entry, "key-press-event", G_CALLBACK (sw_key_press), NULL);

	sw_store = gtk_list_store_new (N_COLS, G_TYPE_STRING, G_TYPE_POINTER);
	sw_tree = gtk_tree_view_new_with_model (GTK_TREE_MODEL (sw_store));
	g_object_unref (sw_store);
	gtk_tree_view_set_headers_visible (GTK_TREE_VIEW (sw_tree), FALSE);
	rend = gtk_cell_renderer_text_new ();
	column = gtk_tree_view_column_new_with_attributes ("c", rend, "text", COL_LABEL, NULL);
	gtk_tree_view_append_column (GTK_TREE_VIEW (sw_tree), column);
	g_signal_connect (sw_tree, "row-activated", G_CALLBACK (sw_row_activated), NULL);

	scroll = gtk_scrolled_window_new (NULL, NULL);
	gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scroll),
									GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_shadow_type (GTK_SCROLLED_WINDOW (scroll), GTK_SHADOW_IN);
	gtk_container_add (GTK_CONTAINER (scroll), sw_tree);
	gtk_box_pack_start (GTK_BOX (vbox), scroll, TRUE, TRUE, 0);

	sw_rebuild ();
	blackbug_frame_dialog (sw_win, "Jump to channel");
	gtk_widget_show_all (sw_win);
	gtk_widget_grab_focus (sw_entry);
}

/* GtkAccelGroup activate closure (Ctrl+P) */
gboolean
blackbug_switcher_accel (GtkAccelGroup *g, GObject *o, guint key, GdkModifierType mod)
{
	blackbug_switcher_show ();
	return TRUE;
}
