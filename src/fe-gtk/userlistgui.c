/* X-Chat
 * Copyright (C) 1998 Peter Zelezny.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "fe-gtk.h"

#include <gdk/gdkkeysyms.h>

#include "../common/hexchat.h"
#include "../common/util.h"
#include "../common/userlist.h"
#include "../common/modes.h"
#include "../common/text.h"
#include "../common/notify.h"
#include "../common/hexchatc.h"
#include "../common/fe.h"
#include "gtkutil.h"
#include "palette.h"
#include "maingui.h"
#include "menu.h"
#include "pixmaps.h"
#include "userlistgui.h"
#include "fkeys.h"
#include "blackbug-avatar.h"

#define BLACKBUG_ULIST_AVATAR_PX 22

/* ready-callback (defined after the column enum): refresh any userlist rows
 * whose user matches `uid` once that avatar has downloaded */
static void blackbug_ulist_avatar_ready (const char *uid, GdkPixbuf *pix, gpointer user);
static void blackbug_ulist_resync (session *sess);

/* IRCCloud uid for a userlist row's User, or NULL (not IRCCloud) */
static char *
blackbug_user_uid (struct User *user)
{
	const char *at;
	char *ident, *uid;

	if (!user || !user->hostname || !user->hostname[0])
		return NULL;
	at = strchr (user->hostname, '@');
	ident = at ? g_strndup (user->hostname, at - user->hostname)
			   : g_strdup (user->hostname);
	uid = blackbug_irccloud_uid (ident);
	g_free (ident);
	if (uid)	/* remember nick->uid so message lines can find the avatar */
		blackbug_avatar_note_nick (user->nick, uid);
	return uid;
}

/* If this user is on IRCCloud and their avatar is cached, return a circular
 * copy for the icon column (caller unrefs). Otherwise kick off an async fetch
 * (which live-refreshes the row when it lands) and return NULL so the status
 * icon is used meanwhile. */
static GdkPixbuf *
blackbug_ulist_avatar (struct User *user)
{
	char *uid = blackbug_user_uid (user);
	GdkPixbuf *full;

	if (uid)
	{
		full = blackbug_avatar_get (uid, blackbug_ulist_avatar_ready, NULL);
		g_free (uid);
		if (full)	/* IRCCloud photo is cached */
			return blackbug_avatar_circular (full, BLACKBUG_ULIST_AVATAR_PX);
		/* else: fetching — the letter avatar shows until the photo lands */
	}
	/* every row gets an avatar: a generated letter avatar by default */
	if (user && user->nick)
		return blackbug_letter_avatar (user->nick, BLACKBUG_ULIST_AVATAR_PX);
	return NULL;
}

enum
{
	COL_PIX=0,		/* GdkPixbuf * */
	COL_NICK=1,		/* char * */
	COL_HOST=2,		/* char * */
	COL_USER=3,		/* struct User * — NULL on a section-header row */
	COL_GDKCOLOR=4,	/* GdkColor * */
	COL_TIER=5		/* int: tier index on a header row, else unused */
};

/* ---- CloudIRC / Blackbug.IRC: nicklist section headers ----
 * OWNERS / OPERATORS / HALF-OPS / VOICED / USERS, like the webdesktop app.
 * Header rows have COL_USER==NULL and carry their tier in COL_TIER. Grouping is
 * only applied under an "ops" sort (modes 0 and 2); alpha sorts stay flat. */

#define BLACKBUG_GROUPS_ENABLED \
	(prefs.hex_gui_ulist_sort == 0 || prefs.hex_gui_ulist_sort == 2)

static const char *blackbug_tier_label[5] =
	{ "OWNERS", "OPERATORS", "HALF-OPS", "VOICED", "USERS" };

/* muted grey for the header labels */
static GdkColor blackbug_hdr_color = { 0, 0x8b8b, 0x9393, 0xa7a7 };

/* which section a user belongs to, from their highest prefix */
static int
blackbug_user_tier (struct User *u)
{
	if (!u)
		return 4;
	switch (u->prefix[0])
	{
		case '~': case '&': case '!': return 0;	/* owner / admin */
		case '@': return 1;						/* op */
		case '%': return 2;						/* halfop */
		case '+': return 3;						/* voice */
		default:  return 4;						/* plain */
	}
}


GdkPixbuf *
get_user_icon (server *serv, struct User *user)
{
	char *pre;
	int level;

	if (!user)
		return NULL;

	/* these ones are hardcoded */
	switch (user->prefix[0])
	{
		case 0: return NULL;
		case '+': return pix_ulist_voice;
		case '%': return pix_ulist_halfop;
		case '@': return pix_ulist_op;
	}

	/* find out how many levels above Op this user is */
	pre = strchr (serv->nick_prefixes, '@');
	if (pre && pre != serv->nick_prefixes)
	{
		pre--;
		level = 0;
		while (1)
		{
			if (pre[0] == user->prefix[0])
			{
				switch (level)
				{
					case 0: return pix_ulist_owner;		/* 1 level above op */
					case 1: return pix_ulist_founder;	/* 2 levels above op */
					case 2: return pix_ulist_netop;		/* 3 levels above op */
				}
				break;	/* 4+, no icons */
			}
			level++;
			if (pre == serv->nick_prefixes)
				break;
			pre--;
		}
	}

	return NULL;
}

void
fe_userlist_numbers (session *sess)
{
	char tbuf[256];

	if (sess == current_tab || !sess->gui->is_tab)
	{
		if (sess->total)
		{
			g_snprintf (tbuf, sizeof (tbuf), _("%d ops, %d total"), sess->ops, sess->total);
			tbuf[sizeof (tbuf) - 1] = 0;
			gtk_label_set_text (GTK_LABEL (sess->gui->namelistinfo), tbuf);
		} else
		{
			gtk_label_set_text (GTK_LABEL (sess->gui->namelistinfo), NULL);
		}

		if (sess->type == SESS_CHANNEL && prefs.hex_gui_win_ucount)
			fe_set_title (sess);
	}
}

static void
scroll_to_iter (GtkTreeIter *iter, GtkTreeView *treeview, GtkTreeModel *model)
{
	GtkTreePath *path = gtk_tree_model_get_path (model, iter);
	if (path)
	{
		gtk_tree_view_scroll_to_cell (treeview, path, NULL, TRUE, 0.5, 0.5);
		gtk_tree_path_free (path);
	}
}

/* select a row in the userlist by nick-name */

void
userlist_select (session *sess, char *name)
{
	GtkTreeIter iter;
	GtkTreeView *treeview = GTK_TREE_VIEW (sess->gui->user_tree);
	GtkTreeModel *model = gtk_tree_view_get_model (treeview);
	GtkTreeSelection *selection = gtk_tree_view_get_selection (treeview);
	struct User *row_user;

	if (gtk_tree_model_get_iter_first (model, &iter))
	{
		do
		{
			gtk_tree_model_get (model, &iter, COL_USER, &row_user, -1);
			if (row_user && sess->server->p_cmp (row_user->nick, name) == 0)
			{
				if (gtk_tree_selection_iter_is_selected (selection, &iter))
					gtk_tree_selection_unselect_iter (selection, &iter);
				else
					gtk_tree_selection_select_iter (selection, &iter);

				/* and make sure it's visible */
				scroll_to_iter (&iter, treeview, model);
				return;
			}
		}
		while (gtk_tree_model_iter_next (model, &iter));
	}
}

char **
userlist_selection_list (GtkWidget *widget, int *num_ret)
{
	GtkTreeIter iter;
	GtkTreeView *treeview = (GtkTreeView *) widget;
	GtkTreeSelection *selection = gtk_tree_view_get_selection (treeview);
	GtkTreeModel *model = gtk_tree_view_get_model (treeview);
	struct User *user;
	int i, num_sel;
	char **nicks;

	*num_ret = 0;
	/* first, count the number of selections */
	num_sel = 0;
	if (gtk_tree_model_get_iter_first (model, &iter))
	{
		do
		{
			if (gtk_tree_selection_iter_is_selected (selection, &iter))
				num_sel++;
		}
		while (gtk_tree_model_iter_next (model, &iter));
	}

	if (num_sel < 1)
		return NULL;

	nicks = g_new (char *, num_sel + 1);

	i = 0;
	gtk_tree_model_get_iter_first (model, &iter);
	do
	{
		if (gtk_tree_selection_iter_is_selected (selection, &iter))
		{
			gtk_tree_model_get (model, &iter, COL_USER, &user, -1);
			if (!user)	/* a section header, not a nick */
				continue;
			nicks[i] = g_strdup (user->nick);
			i++;
			nicks[i] = NULL;
		}
	}
	while (gtk_tree_model_iter_next (model, &iter));

	*num_ret = i;
	return nicks;
}

void
fe_userlist_set_selected (struct session *sess)
{
	GtkListStore *store = sess->res->user_model;
	GtkTreeSelection *selection = gtk_tree_view_get_selection (GTK_TREE_VIEW (sess->gui->user_tree));
	GtkTreeIter iter;
	struct User *user;

	/* if it's not front-most tab it doesn't own the GtkTreeView! */
	if (store != (GtkListStore*) gtk_tree_view_get_model (GTK_TREE_VIEW (sess->gui->user_tree)))
		return;

	if (gtk_tree_model_get_iter_first (GTK_TREE_MODEL (store), &iter))
	{
		do
		{
			gtk_tree_model_get (GTK_TREE_MODEL (store), &iter, COL_USER, &user, -1);

			if (!user)	/* section header */
				continue;
			if (gtk_tree_selection_iter_is_selected (selection, &iter))
				user->selected = 1;
			else
				user->selected = 0;
				
		} while (gtk_tree_model_iter_next (GTK_TREE_MODEL (store), &iter));
	}
}

static GtkTreeIter *
find_row (GtkTreeView *treeview, GtkTreeModel *model, struct User *user,
			 int *selected)
{
	static GtkTreeIter iter;
	struct User *row_user;

	*selected = FALSE;
	if (gtk_tree_model_get_iter_first (model, &iter))
	{
		do
		{
			gtk_tree_model_get (model, &iter, COL_USER, &row_user, -1);
			if (row_user == user)
			{
				if (gtk_tree_view_get_model (treeview) == model)
				{
					if (gtk_tree_selection_iter_is_selected (gtk_tree_view_get_selection (treeview), &iter))
						*selected = TRUE;
				}
				return &iter;
			}
		}
		while (gtk_tree_model_iter_next (model, &iter));
	}

	return NULL;
}

void
userlist_set_value (GtkWidget *treeview, gfloat val)
{
	gtk_adjustment_set_value (
			gtk_tree_view_get_vadjustment (GTK_TREE_VIEW (treeview)), val);
}

gfloat
userlist_get_value (GtkWidget *treeview)
{
	return gtk_adjustment_get_value (gtk_tree_view_get_vadjustment (GTK_TREE_VIEW (treeview)));
}

int
fe_userlist_remove (session *sess, struct User *user)
{
	GtkTreeIter *iter;
/*	GtkAdjustment *adj;
	gfloat val, end;*/
	int sel;

	iter = find_row (GTK_TREE_VIEW (sess->gui->user_tree),
						  GTK_TREE_MODEL(sess->res->user_model), user, &sel);
	if (!iter)
		return 0;

/*	adj = gtk_tree_view_get_vadjustment (GTK_TREE_VIEW (sess->gui->user_tree));
	val = adj->value;*/

	gtk_list_store_remove (sess->res->user_model, iter);

	blackbug_ulist_resync (sess);	/* a section may now be empty */

	/* is it the front-most tab? */
/*	if (gtk_tree_view_get_model (GTK_TREE_VIEW (sess->gui->user_tree))
		 == sess->res->user_model)
	{
		end = adj->upper - adj->lower - adj->page_size;
		if (val > end)
			val = end;
		gtk_adjustment_set_value (adj, val);
	}*/

	return sel;
}

void
fe_userlist_rehash (session *sess, struct User *user)
{
	GtkTreeIter *iter;
	int sel;
	int nick_color = 0;

	iter = find_row (GTK_TREE_VIEW (sess->gui->user_tree),
						  GTK_TREE_MODEL(sess->res->user_model), user, &sel);
	if (!iter)
		return;

	if (prefs.hex_away_track && user->away)
		nick_color = COL_AWAY;
	else if (prefs.hex_gui_ulist_color)
		nick_color = text_color_of(user->nick);

	gtk_list_store_set (GTK_LIST_STORE (sess->res->user_model), iter,
							  COL_HOST, user->hostname,
							  COL_GDKCOLOR, nick_color ? &colors[nick_color] : NULL,
							  -1);
}

static void
blackbug_ulist_avatar_ready (const char *uid, GdkPixbuf *pix, gpointer user)
{
	GSList *l;
	GdkPixbuf *circ;

	(void) user;
	if (!pix || !uid)
		return;
	circ = blackbug_avatar_circular (pix, BLACKBUG_ULIST_AVATAR_PX);
	if (!circ)
		return;

	/* update every open userlist row whose user is this IRCCloud uid */
	for (l = sess_list; l; l = l->next)
	{
		session *sess = l->data;
		GtkTreeModel *model;
		GtkTreeIter iter;

		if (!sess->res || !sess->res->user_model)
			continue;
		model = GTK_TREE_MODEL (sess->res->user_model);
		if (!gtk_tree_model_get_iter_first (model, &iter))
			continue;
		do
		{
			struct User *u = NULL;
			char *ru;

			gtk_tree_model_get (model, &iter, COL_USER, &u, -1);
			ru = blackbug_user_uid (u);
			if (ru && !strcmp (ru, uid))
				gtk_list_store_set (GTK_LIST_STORE (model), &iter, COL_PIX, circ, -1);
			g_free (ru);
		}
		while (gtk_tree_model_iter_next (model, &iter));
	}
	g_object_unref (circ);
}

/* Rebuild the section headers for one session's userlist: drop every existing
 * header, note which tiers have members, then (re)insert exactly one header per
 * populated tier. The sorted store slots each header above its section. */
static void
blackbug_ulist_resync_one (session *sess)
{
	GtkListStore *store = sess->res->user_model;
	GtkTreeModel *model = GTK_TREE_MODEL (store);
	GtkTreeIter iter;
	int present[5] = { 0, 0, 0, 0, 0 };
	int i;

	if (!BLACKBUG_GROUPS_ENABLED)
		return;

	if (gtk_tree_model_get_iter_first (model, &iter))
	{
		gboolean valid = TRUE;
		while (valid)
		{
			struct User *u = NULL;
			gtk_tree_model_get (model, &iter, COL_USER, &u, -1);
			if (!u)					/* an old header row: remove it */
			{
				valid = gtk_list_store_remove (store, &iter);
				continue;
			}
			present[blackbug_user_tier (u)] = 1;
			valid = gtk_tree_model_iter_next (model, &iter);
		}
	}

	for (i = 0; i < 5; i++)
	{
		if (!present[i])
			continue;
		gtk_list_store_insert_with_values (store, &iter, 0,
			COL_PIX, NULL,
			COL_NICK, _(blackbug_tier_label[i]),
			COL_HOST, NULL,
			COL_USER, NULL,
			COL_GDKCOLOR, &blackbug_hdr_color,
			COL_TIER, i,
			-1);
	}
}

static GSList *blackbug_ulist_resync_pending = NULL;
static guint   blackbug_ulist_resync_id = 0;

static gboolean
blackbug_ulist_resync_idle (gpointer unused)
{
	GSList *l;

	(void) unused;
	for (l = blackbug_ulist_resync_pending; l; l = l->next)
	{
		session *sess = l->data;
		/* the session may have closed between scheduling and now */
		if (g_slist_find (sess_list, sess) && sess->res && sess->res->user_model)
			blackbug_ulist_resync_one (sess);
	}
	g_slist_free (blackbug_ulist_resync_pending);
	blackbug_ulist_resync_pending = NULL;
	blackbug_ulist_resync_id = 0;
	return FALSE;
}

/* schedule a (coalesced) header rebuild for this session */
static void
blackbug_ulist_resync (session *sess)
{
	if (!BLACKBUG_GROUPS_ENABLED)
		return;
	if (!g_slist_find (blackbug_ulist_resync_pending, sess))
		blackbug_ulist_resync_pending =
			g_slist_prepend (blackbug_ulist_resync_pending, sess);
	if (!blackbug_ulist_resync_id)
		blackbug_ulist_resync_id = g_idle_add (blackbug_ulist_resync_idle, NULL);
}

void
fe_userlist_insert (session *sess, struct User *newuser, gboolean sel)
{
	GtkTreeModel *model = GTK_TREE_MODEL(sess->res->user_model);
	GdkPixbuf *pix = get_user_icon (sess->server, newuser);
	GdkPixbuf *avatar = NULL;	/* CloudIRC: IRCCloud avatar (owned, unref below) */
	GtkTreeIter iter;
	char *nick;
	int nick_color = 0;

	/* show the IRCCloud avatar in the icon column when we have one cached */
	if (prefs.hex_gui_ulist_icons)
	{
		avatar = blackbug_ulist_avatar (newuser);
		if (avatar)
			pix = avatar;
	}

	if (prefs.hex_away_track && newuser->away)
		nick_color = COL_AWAY;
	else if (prefs.hex_gui_ulist_color)
		nick_color = text_color_of(newuser->nick);

	/* Blackbug / Neo: always show the mode prefix next to the nick
	 * (@ = op, + = voice, % ~ & for halfop/owner/admin) — even with avatars
	 * on, so the nicklist reads the same as Blackbug.IRC Neo. */
	nick = g_malloc (strlen (newuser->nick) + 2);
	if (newuser->prefix[0] == '\0' || newuser->prefix[0] == ' ')
		strcpy (nick, newuser->nick);
	else
	{
		nick[0] = newuser->prefix[0];
		strcpy (nick + 1, newuser->nick);
	}

	gtk_list_store_insert_with_values (GTK_LIST_STORE (model), &iter, 0,
									COL_PIX, pix,
									COL_NICK, nick,
									COL_HOST, newuser->hostname,
									COL_USER, newuser,
									COL_GDKCOLOR, nick_color ? &colors[nick_color] : NULL,
								  -1);

	g_free (nick);

	if (avatar)
		g_object_unref (avatar);	/* the store took its own ref */

	/* is it me? */
	if (newuser->me && sess->gui->nick_box)
	{
		if (!sess->gui->is_tab || sess == current_tab)
			mg_set_access_icon (sess->gui, pix, sess->server->is_away);
	}

	/* is it the front-most tab? */
	if (gtk_tree_view_get_model (GTK_TREE_VIEW (sess->gui->user_tree))
		 == model)
	{
		if (sel)
			gtk_tree_selection_select_iter (gtk_tree_view_get_selection
										(GTK_TREE_VIEW (sess->gui->user_tree)), &iter);
	}

	blackbug_ulist_resync (sess);
}

void
fe_userlist_clear (session *sess)
{
	gtk_list_store_clear (sess->res->user_model);
}

static void
userlist_dnd_drop (GtkTreeView *widget, GdkDragContext *context,
						 gint x, gint y, GtkSelectionData *selection_data,
						 guint info, guint ttime, gpointer userdata)
{
	struct User *user;
	gchar *data;
	GtkTreePath *path;
	GtkTreeModel *model;
	GtkTreeIter iter;

	if (!gtk_tree_view_get_path_at_pos (widget, x, y, &path, NULL, NULL, NULL))
		return;

	model = gtk_tree_view_get_model (widget);
	if (!gtk_tree_model_get_iter (model, &iter, path))
		return;
	gtk_tree_model_get (model, &iter, COL_USER, &user, -1);

	data = (char *)gtk_selection_data_get_data (selection_data);

	if (data)
		mg_dnd_drop_file (current_sess, user->nick, data);
}

static gboolean
userlist_dnd_motion (GtkTreeView *widget, GdkDragContext *context, gint x,
							gint y, guint ttime, gpointer tree)
{
	GtkTreePath *path;
	GtkTreeSelection *sel;

	if (!tree)
		return FALSE;

	if (gtk_tree_view_get_path_at_pos (widget, x, y, &path, NULL, NULL, NULL))
	{
		sel = gtk_tree_view_get_selection (widget);
		gtk_tree_selection_unselect_all (sel);
		gtk_tree_selection_select_path (sel, path);
	}

	return FALSE;
}

static gboolean
userlist_dnd_leave (GtkTreeView *widget, GdkDragContext *context, guint ttime)
{
	gtk_tree_selection_unselect_all (gtk_tree_view_get_selection (widget));
	return TRUE;
}

static int
userlist_alpha_cmp (GtkTreeModel *model, GtkTreeIter *iter_a, GtkTreeIter *iter_b, gpointer userdata)
{
	struct User *user_a, *user_b;

	gtk_tree_model_get (model, iter_a, COL_USER, &user_a, -1);
	gtk_tree_model_get (model, iter_b, COL_USER, &user_b, -1);

	return nick_cmp_alpha (user_a, user_b, ((session*)userdata)->server);
}

/* group-aware comparator: sections first (OWNERS..USERS), each header pinned
 * above its own section, members alpha-sorted within. Sort direction is folded
 * in here (the store is always ASCENDING) so the tiers never invert. */
static int
userlist_group_cmp (GtkTreeModel *model, GtkTreeIter *iter_a, GtkTreeIter *iter_b, gpointer userdata)
{
	struct User *ua = NULL, *ub = NULL;
	int tier_a = 0, tier_b = 0, ta, tb, r;

	gtk_tree_model_get (model, iter_a, COL_USER, &ua, COL_TIER, &tier_a, -1);
	gtk_tree_model_get (model, iter_b, COL_USER, &ub, COL_TIER, &tier_b, -1);

	ta = ua ? blackbug_user_tier (ua) : tier_a;
	tb = ub ? blackbug_user_tier (ub) : tier_b;
	if (ta != tb)
		return ta - tb;

	/* same section: the header sorts to the top of it */
	if (!ua && ub)
		return -1;
	if (!ub && ua)
		return 1;
	if (!ua && !ub)
		return 0;

	r = nick_cmp_alpha (ua, ub, ((session *) userdata)->server);
	return (prefs.hex_gui_ulist_sort == 2) ? -r : r;
}

GtkListStore *
userlist_create_model (session *sess)
{
	GtkListStore *store;
	GtkTreeIterCompareFunc cmp_func;
	GtkSortType sort_type;

	store = gtk_list_store_new (6, GDK_TYPE_PIXBUF, G_TYPE_STRING, G_TYPE_STRING,
										G_TYPE_POINTER, GDK_TYPE_COLOR, G_TYPE_INT);

	switch (prefs.hex_gui_ulist_sort)
	{
	case 0:
		cmp_func = userlist_group_cmp;	/* ops sort -> sectioned */
		sort_type = GTK_SORT_ASCENDING;
		break;
	case 1:
		cmp_func = userlist_alpha_cmp;
		sort_type = GTK_SORT_ASCENDING;
		break;
	case 2:
		cmp_func = userlist_group_cmp;	/* ops sort (desc within) -> sectioned */
		sort_type = GTK_SORT_ASCENDING;
		break;
	case 3:
		cmp_func = userlist_alpha_cmp;
		sort_type = GTK_SORT_DESCENDING;
		break;
	default:
		/* No sorting */
		gtk_tree_sortable_set_default_sort_func (GTK_TREE_SORTABLE(store), NULL, NULL, NULL);
		return store;
	}

	gtk_tree_sortable_set_default_sort_func (GTK_TREE_SORTABLE(store), cmp_func, sess, NULL);
	gtk_tree_sortable_set_sort_column_id (GTK_TREE_SORTABLE(store),
						GTK_TREE_SORTABLE_DEFAULT_SORT_COLUMN_ID, sort_type);

	return store;
}

static void
userlist_add_columns (GtkTreeView * treeview)
{
	GtkCellRenderer *renderer;

	/* icon column — CloudIRC: tight padding so the avatar hugs the nick */
	renderer = gtk_cell_renderer_pixbuf_new ();
	g_object_set (G_OBJECT (renderer), "xpad", 1, "ypad", 0, NULL);
	gtk_tree_view_insert_column_with_attributes (GTK_TREE_VIEW (treeview),
																-1, NULL, renderer,
																"pixbuf", 0, NULL);

	/* nick column — ellipsize long nicks so the panel can stay slim */
	renderer = gtk_cell_renderer_text_new ();
	g_object_set (G_OBJECT (renderer), "ypad", 0, "xpad", 1,
				  "ellipsize", PANGO_ELLIPSIZE_END, NULL);
	gtk_cell_renderer_text_set_fixed_height_from_font (GTK_CELL_RENDERER_TEXT (renderer), 1);
	gtk_tree_view_insert_column_with_attributes (GTK_TREE_VIEW (treeview),
																-1, NULL, renderer,
													"text", 1, "foreground-gdk", 4, NULL);

	if (prefs.hex_gui_ulist_show_hosts)
	{
		/* hostname column */
		renderer = gtk_cell_renderer_text_new ();
		if (prefs.hex_gui_compact)
			g_object_set (G_OBJECT (renderer), "ypad", 0, NULL);
		gtk_cell_renderer_text_set_fixed_height_from_font (GTK_CELL_RENDERER_TEXT (renderer), 1);
		gtk_tree_view_insert_column_with_attributes (GTK_TREE_VIEW (treeview),
																	-1, NULL, renderer,
																	"text", 2, NULL);
	}
}

static gint
userlist_click_cb (GtkWidget *widget, GdkEventButton *event, gpointer userdata)
{
	char **nicks;
	int i;
	GtkTreeSelection *sel;
	GtkTreePath *path;

	if (!event)
		return FALSE;

	if (!(event->state & STATE_CTRL) &&
		event->type == GDK_2BUTTON_PRESS && prefs.hex_gui_ulist_doubleclick[0])
	{
		nicks = userlist_selection_list (widget, &i);
		if (nicks)
		{
			nick_command_parse (current_sess, prefs.hex_gui_ulist_doubleclick, nicks[0],
									  nicks[0]);
			while (i)
			{
				i--;
				g_free (nicks[i]);
			}
			g_free (nicks);
		}
		return TRUE;
	}

	if (event->button == 3)
	{
		/* do we have a multi-selection? */
		nicks = userlist_selection_list (widget, &i);
		if (nicks && i > 1)
		{
			menu_nickmenu (current_sess, event, nicks[0], i);
			while (i)
			{
				i--;
				g_free (nicks[i]);
			}
			g_free (nicks);
			return TRUE;
		}
		if (nicks)
		{
			g_free (nicks[0]);
			g_free (nicks);
		}

		sel = gtk_tree_view_get_selection (GTK_TREE_VIEW (widget));
		if (gtk_tree_view_get_path_at_pos (GTK_TREE_VIEW (widget),
			 event->x, event->y, &path, 0, 0, 0))
		{
			gtk_tree_selection_unselect_all (sel);
			gtk_tree_selection_select_path (sel, path);
			gtk_tree_path_free (path);
			nicks = userlist_selection_list (widget, &i);
			if (nicks)
			{
				menu_nickmenu (current_sess, event, nicks[0], i);
				while (i)
				{
					i--;
					g_free (nicks[i]);
				}
				g_free (nicks);
			}
		} else
		{
			gtk_tree_selection_unselect_all (sel);
		}

		return TRUE;
	}

	return FALSE;
}

/* section-header rows (COL_USER==NULL) can't be selected */
static gboolean
blackbug_ulist_selectable (GtkTreeSelection *sel, GtkTreeModel *model,
						   GtkTreePath *path, gboolean cur_sel, gpointer d)
{
	GtkTreeIter iter;
	struct User *u = NULL;

	(void) sel; (void) cur_sel; (void) d;
	if (gtk_tree_model_get_iter (model, &iter, path))
	{
		gtk_tree_model_get (model, &iter, COL_USER, &u, -1);
		if (!u)
			return FALSE;
	}
	return TRUE;
}

static gboolean
userlist_key_cb (GtkWidget *wid, GdkEventKey *evt, gpointer userdata)
{
	if (evt->keyval >= GDK_KEY_asterisk && evt->keyval <= GDK_KEY_z)
	{
		/* dirty trick to avoid auto-selection */
		SPELL_ENTRY_SET_EDITABLE (current_sess->gui->input_box, FALSE);
		gtk_widget_grab_focus (current_sess->gui->input_box);
		SPELL_ENTRY_SET_EDITABLE (current_sess->gui->input_box, TRUE);
		gtk_widget_event (current_sess->gui->input_box, (GdkEvent *)evt);
		return TRUE;
	}

	return FALSE;
}

GtkWidget *
userlist_create (GtkWidget *box)
{
	GtkWidget *sw, *treeview;
	static const GtkTargetEntry dnd_dest_targets[] =
	{
		{"text/uri-list", 0, 1},
		{"HEXCHAT_CHANVIEW", GTK_TARGET_SAME_APP, 75 }
	};
	static const GtkTargetEntry dnd_src_target[] =
	{
		{"HEXCHAT_USERLIST", GTK_TARGET_SAME_APP, 75 }
	};

	sw = gtk_scrolled_window_new (NULL, NULL);
	gtk_scrolled_window_set_shadow_type (GTK_SCROLLED_WINDOW (sw),
													 GTK_SHADOW_NONE);	/* CloudIRC: flat */
	gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (sw),
											  prefs.hex_gui_ulist_show_hosts ?
												GTK_POLICY_AUTOMATIC :
												GTK_POLICY_NEVER,
											  GTK_POLICY_AUTOMATIC);
	gtk_box_pack_start (GTK_BOX (box), sw, TRUE, TRUE, 0);
	gtk_widget_show (sw);

	/* CloudIRC: flatten the nicklist scrollbar to blend into the bg */
	{
		GtkWidget *nsb = gtk_scrolled_window_get_vscrollbar (GTK_SCROLLED_WINDOW (sw));
		if (nsb)
		{
			GdkColor bg = colors[COL_BG], slider;
			slider.red   = bg.red   + (guint16) ((65535 - bg.red)   * 0.16);
			slider.green = bg.green + (guint16) ((65535 - bg.green) * 0.16);
			slider.blue  = bg.blue  + (guint16) ((65535 - bg.blue)  * 0.16);
			gtk_widget_modify_bg (nsb, GTK_STATE_NORMAL, &slider);
			gtk_widget_modify_bg (nsb, GTK_STATE_PRELIGHT, &slider);
			gtk_widget_modify_bg (nsb, GTK_STATE_ACTIVE, &bg);
			gtk_widget_modify_bg (nsb, GTK_STATE_INSENSITIVE, &bg);
		}
	}

	treeview = gtk_tree_view_new ();
	gtk_widget_set_name (treeview, "hexchat-userlist");
	gtk_tree_view_set_headers_visible (GTK_TREE_VIEW (treeview), FALSE);
	gtk_tree_selection_set_mode (gtk_tree_view_get_selection
										  (GTK_TREE_VIEW (treeview)),
										  GTK_SELECTION_MULTIPLE);
	gtk_tree_selection_set_select_function (gtk_tree_view_get_selection
										  (GTK_TREE_VIEW (treeview)),
										  blackbug_ulist_selectable, NULL, NULL);

	/* set up drops */
	gtk_drag_dest_set (treeview, GTK_DEST_DEFAULT_ALL, dnd_dest_targets, 2,
							 GDK_ACTION_MOVE | GDK_ACTION_COPY | GDK_ACTION_LINK);
	gtk_drag_source_set (treeview, GDK_BUTTON1_MASK, dnd_src_target, 1, GDK_ACTION_MOVE);

	/* file DND (for DCC) */
	g_signal_connect (G_OBJECT (treeview), "drag_motion",
							G_CALLBACK (userlist_dnd_motion), treeview);
	g_signal_connect (G_OBJECT (treeview), "drag_leave",
							G_CALLBACK (userlist_dnd_leave), 0);
	g_signal_connect (G_OBJECT (treeview), "drag_data_received",
							G_CALLBACK (userlist_dnd_drop), treeview);

	g_signal_connect (G_OBJECT (treeview), "button_press_event",
							G_CALLBACK (userlist_click_cb), 0);
	g_signal_connect (G_OBJECT (treeview), "key_press_event",
							G_CALLBACK (userlist_key_cb), 0);

	/* tree/chanview DND */
	g_signal_connect (G_OBJECT (treeview), "drag_begin",
							G_CALLBACK (mg_drag_begin_cb), NULL);
	g_signal_connect (G_OBJECT (treeview), "drag_drop",
							G_CALLBACK (mg_drag_drop_cb), NULL);
	g_signal_connect (G_OBJECT (treeview), "drag_motion",
							G_CALLBACK (mg_drag_motion_cb), NULL);
	g_signal_connect (G_OBJECT (treeview), "drag_end",
							G_CALLBACK (mg_drag_end_cb), NULL);

	userlist_add_columns (GTK_TREE_VIEW (treeview));

	gtk_container_add (GTK_CONTAINER (sw), treeview);
	gtk_widget_show (treeview);

	return treeview;
}

void
userlist_show (session *sess)
{
	gtk_tree_view_set_model (GTK_TREE_VIEW (sess->gui->user_tree),
									 GTK_TREE_MODEL(sess->res->user_model));
}

void
fe_uselect (session *sess, char *word[], int do_clear, int scroll_to)
{
	int thisname;
	char *name;
	GtkTreeIter iter;
	GtkTreeView *treeview = GTK_TREE_VIEW (sess->gui->user_tree);
	GtkTreeModel *model = gtk_tree_view_get_model (treeview);
	GtkTreeSelection *selection = gtk_tree_view_get_selection (treeview);
	struct User *row_user;

	if (gtk_tree_model_get_iter_first (model, &iter))
	{
		if (do_clear)
			gtk_tree_selection_unselect_all (selection);

		do
		{
			if (*word[0])
			{
				gtk_tree_model_get (model, &iter, COL_USER, &row_user, -1);
				if (!row_user)	/* section header */
					continue;
				thisname = 0;
				while ( *(name = word[thisname++]) )
				{
					if (sess->server->p_cmp (row_user->nick, name) == 0)
					{
						gtk_tree_selection_select_iter (selection, &iter);
						if (scroll_to)
							scroll_to_iter (&iter, treeview, model);
						break;
					}
				}
			}

		}
		while (gtk_tree_model_iter_next (model, &iter));
	}
}
