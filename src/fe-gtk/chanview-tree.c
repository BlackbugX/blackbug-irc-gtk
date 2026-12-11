/* HexChat
 * Copyright (C) 1998-2010 Peter Zelezny.
 * Copyright (C) 2009-2013 Berke Viktor.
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

/* file included in chanview.c */

typedef struct
{
	GtkTreeView *tree;
	GtkWidget *scrollw;	/* scrolledWindow */
	GtkTreeViewColumn *xcol;	/* CloudIRC: per-row "x" close column */
} treeview;

#include <gdk/gdk.h>
#include <gdk/gdkkeysyms.h>

/* shared muted "x" glyph for every tree row's close button */
static GdkPixbuf *blackbug_tree_xpix = NULL;

static void 	/* row-activated, when a row is double clicked */
cv_tree_activated_cb (GtkTreeView *view, GtkTreePath *path,
							 GtkTreeViewColumn *column, gpointer data)
{
	if (gtk_tree_view_row_expanded (view, path))
		gtk_tree_view_collapse_row (view, path);
	else
		gtk_tree_view_expand_row (view, path, FALSE);
}

static void		/* row selected callback */
cv_tree_sel_cb (GtkTreeSelection *sel, chanview *cv)
{
	GtkTreeModel *model;
	GtkTreeIter iter;
	chan *ch;

	if (gtk_tree_selection_get_selected (sel, &model, &iter))
	{
		gtk_tree_model_get (model, &iter, COL_CHAN, &ch, -1);

		cv->focused = ch;
		cv->cb_focus (cv, ch, ch->tag, ch->userdata);
	}
}

static gboolean
cv_tree_click_cb (GtkTreeView *tree, GdkEventButton *event, chanview *cv)
{
	chan *ch;
	GtkTreePath *path;
	GtkTreeViewColumn *col = NULL;
	GtkTreeIter iter;
	int ret = FALSE;

	if (gtk_tree_view_get_path_at_pos (tree, event->x, event->y, &path, &col, 0, 0))
	{
		if (gtk_tree_model_get_iter (GTK_TREE_MODEL (cv->store), &iter, path))
		{
			gtk_tree_model_get (GTK_TREE_MODEL (cv->store), &iter, COL_CHAN, &ch, -1);

			/* click on the per-row "x" closes that channel/query */
			if (col && col == ((treeview *)cv)->xcol &&
				 event->type == GDK_BUTTON_PRESS && event->button == 1)
			{
				gtk_tree_path_free (path);
				cv->cb_xbutton (cv, ch, ch->tag, ch->userdata);
				return TRUE;
			}

			ret = cv->cb_contextmenu (cv, ch, ch->tag, ch->userdata, event);
		}
		gtk_tree_path_free (path);
	}
	return ret;
}

static gboolean
cv_tree_scroll_event_cb (GtkWidget *widget, GdkEventScroll *event, gpointer user_data)
{
	if (prefs.hex_gui_tab_scrollchans)
	{
		if (event->direction == GDK_SCROLL_DOWN)
			mg_switch_page (1, 1);
		else if (event->direction == GDK_SCROLL_UP)
			mg_switch_page (1, -1);

		return TRUE;
	}

	return FALSE;
}

/* substring, case-insensitive search for the tree-side search LINE.
 * (a tree-search equal func returns FALSE when the row matches) */
static gboolean
cv_tree_search_cb (GtkTreeModel *model, gint column, const gchar *key,
				   GtkTreeIter *iter, gpointer data)
{
	char *name = NULL;
	gboolean nomatch = TRUE;

	gtk_tree_model_get (model, iter, COL_NAME, &name, -1);
	if (name)
	{
		char *hay = g_utf8_casefold (name, -1);
		char *ndl = g_utf8_casefold (key, -1);
		nomatch = (strstr (hay, ndl) == NULL);
		g_free (hay);
		g_free (ndl);
		g_free (name);
	}
	return nomatch;
}

static void
cv_tree_search_changed_cb (GtkEntry *entry, GtkTreeView *view)
{
	/* expand everything so matches below a collapsed server are reachable */
	if (gtk_entry_get_text (entry)[0])
		gtk_tree_view_expand_all (view);
}

/* find the first row carrying an unread/mention badge (COL_PULSE pixbuf) */
static gboolean
cv_tree_find_unread (GtkTreeModel *m, GtkTreeIter *parent, GtkTreeIter *out)
{
	GtkTreeIter it;
	if (!gtk_tree_model_iter_children (m, &it, parent))
		return FALSE;
	do
	{
		GdkPixbuf *pulse = NULL;
		gtk_tree_model_get (m, &it, COL_PULSE, &pulse, -1);
		if (pulse)
		{
			g_object_unref (pulse);
			*out = it;
			return TRUE;
		}
		if (cv_tree_find_unread (m, &it, out))
			return TRUE;
	}
	while (gtk_tree_model_iter_next (m, &it));
	return FALSE;
}

/* Blackbug: Enter on an EMPTY search box jumps to the next unread conversation;
 * Escape clears the box. Typing already filters-and-jumps via the tree's
 * incremental search (selection change switches the conversation). */
static gboolean
cv_tree_search_key_cb (GtkWidget *entry, GdkEventKey *ev, chanview *cv)
{
	if (ev->keyval == GDK_Escape)
	{
		gtk_entry_set_text (GTK_ENTRY (entry), "");
		return FALSE;
	}
	if ((ev->keyval == GDK_Return || ev->keyval == GDK_KP_Enter)
		&& gtk_entry_get_text (GTK_ENTRY (entry))[0] == 0)
	{
		GtkTreeIter it;
		GtkTreeView *view = ((treeview *) cv)->tree;
		if (view && cv_tree_find_unread (GTK_TREE_MODEL (cv->store), NULL, &it))
		{
			GtkTreePath *path =
				gtk_tree_model_get_path (GTK_TREE_MODEL (cv->store), &it);
			gtk_tree_view_expand_to_path (view, path);
			gtk_tree_view_set_cursor (view, path, NULL, FALSE);
			gtk_tree_path_free (path);
		}
		return TRUE;
	}
	return FALSE;
}

#if GTK_CHECK_VERSION(2,16,0)
static void
cv_tree_search_icon_cb (GtkEntry *entry, gint pos, GdkEvent *event, gpointer d)
{
	if (pos == GTK_ENTRY_ICON_SECONDARY)
		gtk_entry_set_text (entry, "");
}
#endif

/* CloudIRC: draw our OWN white connector lines from each network down to its
 * channels. GTK2's built-in tree lines are a text/base midpoint (always grey),
 * so we disable those and paint crisp white elbows here instead. */
static gboolean
cv_tree_lines_expose (GtkWidget *view, GdkEventExpose *ev, gpointer unused)
{
	GtkTreeView *tv = GTK_TREE_VIEW (view);
	GtkTreeModel *m = gtk_tree_view_get_model (tv);
	GdkWindow *bin = gtk_tree_view_get_bin_window (tv);
	GtkTreeViewColumn *c0 = gtk_tree_view_get_column (tv, 0);
	GtkTreeIter parent;
	cairo_t *cr;
	int exp = 12, hsep = 2;

	if (ev->window != bin || !m || !c0)
		return FALSE;

	gtk_widget_style_get (view, "expander-size", &exp,
						  "horizontal-separator", &hsep, NULL);

	cr = gdk_cairo_create (bin);
	cairo_set_source_rgba (cr, 1, 1, 1, 0.9);	/* white connectors */
	cairo_set_line_width (cr, 1.0);
	cairo_set_line_cap (cr, CAIRO_LINE_CAP_ROUND);

	if (gtk_tree_model_get_iter_first (m, &parent))
	{
		do
		{
			GtkTreePath *ppath = gtk_tree_model_get_path (m, &parent);
			GtkTreeIter child;

			if (gtk_tree_view_row_expanded (tv, ppath)
				&& gtk_tree_model_iter_children (m, &child, &parent))
			{
				GdkRectangle prect, crect, cell;
				int vx = -1, top = -1, last_mid = -1;

				gtk_tree_view_get_background_area (tv, ppath, NULL, &prect);
				top = prect.y + prect.height / 2;	/* from the parent's centre */

				do
				{
					GtkTreePath *cpath = gtk_tree_model_get_path (m, &child);
					int mid;

					gtk_tree_view_get_background_area (tv, cpath, NULL, &crect);
					gtk_tree_view_get_cell_area (tv, cpath, c0, &cell);
					mid = crect.y + crect.height / 2;
					vx = cell.x - exp / 2 - 2;	/* spine in the indent gutter */

					cairo_move_to (cr, vx + 0.5, mid + 0.5);
					cairo_line_to (cr, cell.x - 2 + 0.5, mid + 0.5);	/* elbow */
					last_mid = mid;
					gtk_tree_path_free (cpath);
				}
				while (gtk_tree_model_iter_next (m, &child));

				if (vx >= 0 && last_mid >= 0)
				{
					cairo_move_to (cr, vx + 0.5, top + 0.5);		/* vertical spine */
					cairo_line_to (cr, vx + 0.5, last_mid + 0.5);
				}
				cairo_stroke (cr);
			}
			gtk_tree_path_free (ppath);
		}
		while (gtk_tree_model_iter_next (m, &parent));
	}

	cairo_destroy (cr);
	return FALSE;
}

/* CloudIRC: show the per-row "×" close only on the row under the mouse. */
static void
cv_tree_xcell_data (GtkTreeViewColumn *col, GtkCellRenderer *rend,
					GtkTreeModel *model, GtkTreeIter *iter, gpointer view)
{
	char *hov = g_object_get_data (G_OBJECT (view), "bb_hover_path");
	GtkTreePath *p = gtk_tree_model_get_path (model, iter);
	char *ps = p ? gtk_tree_path_to_string (p) : NULL;

	g_object_set (rend, "pixbuf",
				  (hov && ps && !strcmp (hov, ps)) ? blackbug_tree_xpix : NULL, NULL);
	g_free (ps);
	if (p)
		gtk_tree_path_free (p);
}

static gboolean
cv_tree_xhover (GtkWidget *view, GdkEventMotion *e, gpointer unused)
{
	GtkTreePath *p = NULL;
	char *ps = NULL, *old;

	gtk_tree_view_get_path_at_pos (GTK_TREE_VIEW (view), (int) e->x, (int) e->y,
								   &p, NULL, NULL, NULL);
	if (p)
	{
		ps = gtk_tree_path_to_string (p);
		gtk_tree_path_free (p);
	}
	old = g_object_get_data (G_OBJECT (view), "bb_hover_path");
	if ((ps && (!old || strcmp (old, ps))) || (!ps && old))
	{
		g_object_set_data_full (G_OBJECT (view), "bb_hover_path",
								ps ? g_strdup (ps) : NULL, g_free);
		gtk_widget_queue_draw (view);
	}
	g_free (ps);
	return FALSE;
}

static gboolean
cv_tree_xleave (GtkWidget *view, GdkEventCrossing *e, gpointer unused)
{
	if (g_object_get_data (G_OBJECT (view), "bb_hover_path"))
	{
		g_object_set_data_full (G_OBJECT (view), "bb_hover_path", NULL, NULL);
		gtk_widget_queue_draw (view);
	}
	return FALSE;
}

static void
cv_tree_init (chanview *cv)
{
	GtkWidget *view, *win, *vbox, *search;
	GtkCellRenderer *renderer;
	GtkTreeViewColumn *col;
	int wid1, wid2;
	static const GtkTargetEntry dnd_src_target[] =
	{
		{"HEXCHAT_CHANVIEW", GTK_TARGET_SAME_APP, 75 }
	};
	static const GtkTargetEntry dnd_dest_target[] =
	{
		{"HEXCHAT_USERLIST", GTK_TARGET_SAME_APP, 75 }
	};

	/* CloudIRC: a search LINE above the tree + the scrolled tree below */
	vbox = gtk_vbox_new (FALSE, 1);
	gtk_container_add (GTK_CONTAINER (cv->box), vbox);
	gtk_widget_show (vbox);

	search = gtk_entry_new ();
	gtk_widget_set_name (search, "blackbug-tree-search");
	gtk_entry_set_width_chars (GTK_ENTRY (search), 6);
	gtk_widget_set_tooltip_text (search, _("Search channels & queries"));
#if GTK_CHECK_VERSION(2,16,0)
	gtk_entry_set_icon_from_stock (GTK_ENTRY (search),
								   GTK_ENTRY_ICON_PRIMARY, GTK_STOCK_FIND);
	gtk_entry_set_icon_from_stock (GTK_ENTRY (search),
								   GTK_ENTRY_ICON_SECONDARY, GTK_STOCK_CLEAR);
	g_signal_connect (G_OBJECT (search), "icon-release",
							G_CALLBACK (cv_tree_search_icon_cb), NULL);
#endif
	gtk_box_pack_start (GTK_BOX (vbox), search, FALSE, FALSE, 0);
	gtk_widget_show (search);

	win = gtk_scrolled_window_new (0, 0);
	/*gtk_container_set_border_width (GTK_CONTAINER (win), 1);*/
	gtk_scrolled_window_set_shadow_type (GTK_SCROLLED_WINDOW (win),
													 GTK_SHADOW_NONE);	/* CloudIRC: flat */
	gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (win),
											  GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
	gtk_box_pack_start (GTK_BOX (vbox), win, TRUE, TRUE, 0);
	gtk_widget_show (win);

	/* CloudIRC: flatten the tree scrollbar — trough blends into the bg, slider a
	 * hair lighter — so it matches the seamless chat side. */
	{
		GtkWidget *sb = gtk_scrolled_window_get_vscrollbar (GTK_SCROLLED_WINDOW (win));
		if (sb)
		{
			GdkColor bg = colors[COL_BG], slider;
			slider.red   = bg.red   + (guint16) ((65535 - bg.red)   * 0.16);
			slider.green = bg.green + (guint16) ((65535 - bg.green) * 0.16);
			slider.blue  = bg.blue  + (guint16) ((65535 - bg.blue)  * 0.16);
			gtk_widget_modify_bg (sb, GTK_STATE_NORMAL, &slider);
			gtk_widget_modify_bg (sb, GTK_STATE_PRELIGHT, &slider);
			gtk_widget_modify_bg (sb, GTK_STATE_ACTIVE, &bg);
			gtk_widget_modify_bg (sb, GTK_STATE_INSENSITIVE, &bg);
		}
	}

	view = gtk_tree_view_new_with_model (GTK_TREE_MODEL (cv->store));
	gtk_widget_set_name (view, "hexchat-tree");
	if (cv->style)
		gtk_widget_set_style (view, cv->style);
	/*gtk_widget_modify_base (view, GTK_STATE_NORMAL, &colors[COL_BG]);*/
	gtk_widget_set_can_focus (view, FALSE);
	gtk_tree_view_set_headers_visible (GTK_TREE_VIEW (view), FALSE);

	/* CloudIRC: draw our own WHITE network->channel connector lines (GTK2's
	 * built-in tree lines are always a grey text/base midpoint). */
	gtk_tree_view_set_enable_tree_lines (GTK_TREE_VIEW (view), FALSE);
	g_signal_connect_after (G_OBJECT (view), "expose-event",
							G_CALLBACK (cv_tree_lines_expose), NULL);

	/* Indented channels with no server looks silly, but we still want expanders */
	if (!prefs.hex_gui_tab_server)
	{
		gtk_widget_style_get (view, "expander-size", &wid1, "horizontal-separator", &wid2, NULL);
		gtk_tree_view_set_level_indentation (GTK_TREE_VIEW (view), -wid1 - wid2);
	}


	gtk_container_add (GTK_CONTAINER (win), view);
	col = gtk_tree_view_column_new();

	/* icon column */
	if (cv->use_icons)
	{
		renderer = gtk_cell_renderer_pixbuf_new ();
		if (prefs.hex_gui_compact)
			g_object_set (G_OBJECT (renderer), "ypad", 0, NULL);

		gtk_tree_view_column_pack_start(col, renderer, FALSE);
		gtk_tree_view_column_set_attributes (col, renderer, "pixbuf", COL_PIXBUF, NULL);
	}

	/* main column */
	renderer = gtk_cell_renderer_text_new ();
	if (prefs.hex_gui_compact)
		g_object_set (G_OBJECT (renderer), "ypad", 0, NULL);
	/* CloudIRC: ellipsize long names so they NEVER push the count/× columns off
	 * the right edge — the "x" close stays visible without widening the tree. */
	g_object_set (G_OBJECT (renderer), "ellipsize", PANGO_ELLIPSIZE_END, NULL);
	gtk_cell_renderer_text_set_fixed_height_from_font (GTK_CELL_RENDERER_TEXT (renderer), 1);
	gtk_tree_view_column_pack_start(col, renderer, TRUE);
	gtk_tree_view_column_set_attributes (col, renderer, "text", COL_NAME, "attributes", COL_ATTR, NULL);
	gtk_tree_view_column_set_expand (col, TRUE);	/* push the "x" to the right edge */
	gtk_tree_view_column_set_sizing (col, GTK_TREE_VIEW_COLUMN_FIXED);
	gtk_tree_view_column_set_min_width (col, 20);
	gtk_tree_view_append_column(GTK_TREE_VIEW(view), col);

	/* CloudIRC: activity heartbeat column (pulse glyph, no message counts) */
	{
		GtkTreeViewColumn *pcol = gtk_tree_view_column_new ();
		GtkCellRenderer *prend = gtk_cell_renderer_pixbuf_new ();

		g_object_set (G_OBJECT (prend), "xpad", 0, "ypad", 0, NULL);
		gtk_tree_view_column_pack_start (pcol, prend, FALSE);
		gtk_tree_view_column_set_attributes (pcol, prend, "pixbuf", COL_PULSE, NULL);
		gtk_tree_view_column_set_sizing (pcol, GTK_TREE_VIEW_COLUMN_FIXED);
		gtk_tree_view_column_set_fixed_width (pcol, 22);
		gtk_tree_view_append_column (GTK_TREE_VIEW (view), pcol);
	}

	/* CloudIRC: a per-row "x" close button column at the right edge */
	{
		GtkTreeViewColumn *xcol = gtk_tree_view_column_new ();
		GtkCellRenderer *xrend = gtk_cell_renderer_pixbuf_new ();

		if (!blackbug_tree_xpix)
			blackbug_tree_xpix = blackbug_close_icon (16);
		g_object_set (G_OBJECT (xrend), "xpad", 3, "ypad", 0, NULL);
		gtk_tree_view_column_pack_start (xcol, xrend, FALSE);
		/* × only on the hovered row (cleaner, less busy) */
		gtk_tree_view_column_set_cell_data_func (xcol, xrend,
												 cv_tree_xcell_data, view, NULL);
		gtk_tree_view_column_set_sizing (xcol, GTK_TREE_VIEW_COLUMN_FIXED);
		gtk_tree_view_column_set_fixed_width (xcol, 20);
		gtk_tree_view_append_column (GTK_TREE_VIEW (view), xcol);
		((treeview *)cv)->xcol = xcol;
	}

	g_signal_connect (G_OBJECT (gtk_tree_view_get_selection (GTK_TREE_VIEW (view))),
							"changed", G_CALLBACK (cv_tree_sel_cb), cv);
	g_signal_connect (G_OBJECT (view), "button-press-event",
							G_CALLBACK (cv_tree_click_cb), cv);
	/* hover tracking so the × only shows on the row under the mouse */
	gtk_widget_add_events (view, GDK_POINTER_MOTION_MASK | GDK_LEAVE_NOTIFY_MASK);
	g_signal_connect (G_OBJECT (view), "motion-notify-event",
							G_CALLBACK (cv_tree_xhover), NULL);
	g_signal_connect (G_OBJECT (view), "leave-notify-event",
							G_CALLBACK (cv_tree_xleave), NULL);
	g_signal_connect (G_OBJECT (view), "row-activated",
							G_CALLBACK (cv_tree_activated_cb), NULL);
	g_signal_connect (G_OBJECT (view), "scroll_event",
							G_CALLBACK (cv_tree_scroll_event_cb), NULL);

	gtk_drag_dest_set (view, GTK_DEST_DEFAULT_ALL, dnd_dest_target, 1,
							 GDK_ACTION_MOVE | GDK_ACTION_COPY | GDK_ACTION_LINK);
	gtk_drag_source_set (view, GDK_BUTTON1_MASK, dnd_src_target, 1, GDK_ACTION_COPY);

	g_signal_connect (G_OBJECT (view), "drag_begin",
							G_CALLBACK (mg_drag_begin_cb), NULL);
	g_signal_connect (G_OBJECT (view), "drag_drop",
							G_CALLBACK (mg_drag_drop_cb), NULL);
	g_signal_connect (G_OBJECT (view), "drag_motion",
							G_CALLBACK (mg_drag_motion_cb), NULL);
	g_signal_connect (G_OBJECT (view), "drag_end",
							G_CALLBACK (mg_drag_end_cb), NULL);

	/* hook the search LINE up to this tree (substring, incremental) */
	gtk_tree_view_set_enable_search (GTK_TREE_VIEW (view), TRUE);
	gtk_tree_view_set_search_column (GTK_TREE_VIEW (view), COL_NAME);
	/* CloudIRC: hover shows the full name (e.g. "NETWORK — yournick" or a long
	 * channel name) when it's ellipsized in the slim tree. */
	gtk_tree_view_set_tooltip_column (GTK_TREE_VIEW (view), COL_NAME);
	gtk_tree_view_set_search_entry (GTK_TREE_VIEW (view), GTK_ENTRY (search));
	gtk_tree_view_set_search_equal_func (GTK_TREE_VIEW (view),
										 cv_tree_search_cb, NULL, NULL);
	g_signal_connect (G_OBJECT (search), "changed",
							G_CALLBACK (cv_tree_search_changed_cb), view);
	g_signal_connect (G_OBJECT (search), "key-press-event",
							G_CALLBACK (cv_tree_search_key_cb), cv);

	((treeview *)cv)->tree = GTK_TREE_VIEW (view);
	((treeview *)cv)->scrollw = vbox;	/* cleanup destroys the whole column */
	gtk_widget_show (view);
}

static void
cv_tree_postinit (chanview *cv)
{
	gtk_tree_view_expand_all (((treeview *)cv)->tree);
}

static void *
cv_tree_add (chanview *cv, chan *ch, char *name, GtkTreeIter *parent)
{
	GtkTreePath *path;

	if (parent)
	{
		/* expand the parent node */
		path = gtk_tree_model_get_path (GTK_TREE_MODEL (cv->store), parent);
		if (path)
		{
			gtk_tree_view_expand_row (((treeview *)cv)->tree, path, FALSE);
			gtk_tree_path_free (path);
		}
	}

	return NULL;
}

static void
cv_tree_change_orientation (chanview *cv)
{
}

static void
cv_tree_focus (chan *ch)
{
	GtkTreeView *tree = ((treeview *)ch->cv)->tree;
	GtkTreeModel *model = gtk_tree_view_get_model (tree);
	GtkTreePath *path;
	GtkTreeIter parent;
	GdkRectangle cell_rect;
	GdkRectangle vis_rect;
	gint dest_y;

	/* expand the parent node */
	if (gtk_tree_model_iter_parent (model, &parent, &ch->iter))
	{
		path = gtk_tree_model_get_path (model, &parent);
		if (path)
		{
			/*if (!gtk_tree_view_row_expanded (tree, path))
			{
				gtk_tree_path_free (path);
				return;
			}*/
			gtk_tree_view_expand_row (tree, path, FALSE);
			gtk_tree_path_free (path);
		}
	}

	path = gtk_tree_model_get_path (model, &ch->iter);
	if (path)
	{
		/* This full section does what
		 * gtk_tree_view_scroll_to_cell (tree, path, NULL, TRUE, 0.5, 0.5);
		 * does, except it only scrolls the window if the provided cell is
		 * not visible. Basic algorithm taken from gtktreeview.c */

		/* obtain information to see if the cell is visible */
		gtk_tree_view_get_background_area (tree, path, NULL, &cell_rect);
		gtk_tree_view_get_visible_rect (tree, &vis_rect);

		/* The cordinates aren't offset correctly */
		gtk_tree_view_convert_widget_to_bin_window_coords ( tree, cell_rect.x, cell_rect.y, NULL, &cell_rect.y );

		/* only need to scroll if out of bounds */
		if (cell_rect.y < vis_rect.y ||
				cell_rect.y + cell_rect.height > vis_rect.y + vis_rect.height)
		{
			dest_y = cell_rect.y - ((vis_rect.height - cell_rect.height) * 0.5);
			if (dest_y < 0)
				dest_y = 0;
			gtk_tree_view_scroll_to_point (tree, -1, dest_y);
		}
		/* theft done, now make it focused like */
		gtk_tree_view_set_cursor (tree, path, NULL, FALSE);
		gtk_tree_path_free (path);
	}
}

static void
cv_tree_move_focus (chanview *cv, gboolean relative, int num)
{
	chan *ch;

	if (relative)
	{
		num += cv_find_number_of_chan (cv, cv->focused);
		num %= cv->size;
		/* make it wrap around at both ends */
		if (num < 0)
			num = cv->size - 1;
	}

	ch = cv_find_chan_by_number (cv, num);
	if (ch)
		cv_tree_focus (ch);
}

static void
cv_tree_remove (chan *ch)
{
}

static void
move_row (chan *ch, int delta, GtkTreeIter *parent)
{
	GtkTreeStore *store = ch->cv->store;
	GtkTreeIter *src = &ch->iter;
	GtkTreeIter dest = ch->iter;
	GtkTreePath *dest_path;

	if (delta < 0) /* down */
	{
		if (gtk_tree_model_iter_next (GTK_TREE_MODEL (store), &dest))
			gtk_tree_store_swap (store, src, &dest);
		else	/* move to top */
			gtk_tree_store_move_after (store, src, NULL);

	} else
	{
		dest_path = gtk_tree_model_get_path (GTK_TREE_MODEL (store), &dest);
		if (gtk_tree_path_prev (dest_path))
		{
			gtk_tree_model_get_iter (GTK_TREE_MODEL (store), &dest, dest_path);
			gtk_tree_store_swap (store, src, &dest);
		} else
		{	/* move to bottom */
			gtk_tree_store_move_before (store, src, NULL);
		}

		gtk_tree_path_free (dest_path);
	}
}

static void
cv_tree_move (chan *ch, int delta)
{
	GtkTreeIter parent;

	/* do nothing if this is a server row */
	if (gtk_tree_model_iter_parent (GTK_TREE_MODEL (ch->cv->store), &parent, &ch->iter))
		move_row (ch, delta, &parent);
}

static void
cv_tree_move_family (chan *ch, int delta)
{
	move_row (ch, delta, NULL);
}

static void
cv_tree_cleanup (chanview *cv)
{
	if (cv->box)
		/* kill the scrolled window */
		gtk_widget_destroy (((treeview *)cv)->scrollw);
}

static void
cv_tree_set_color (chan *ch, PangoAttrList *list)
{
	/* nothing to do, it's already set in the store */
}

static void
cv_tree_rename (chan *ch, char *name)
{
	/* nothing to do, it's already renamed in the store */
}

static chan *
cv_tree_get_parent (chan *ch)
{
	chan *parent_ch = NULL;
	GtkTreeIter parent;

	if (gtk_tree_model_iter_parent (GTK_TREE_MODEL (ch->cv->store), &parent, &ch->iter))
	{
		gtk_tree_model_get (GTK_TREE_MODEL (ch->cv->store), &parent, COL_CHAN, &parent_ch, -1);
	}

	return parent_ch;
}

static gboolean
cv_tree_is_collapsed (chan *ch)
{
	chan *parent = cv_tree_get_parent (ch);
	GtkTreePath *path = NULL;
	gboolean ret;

	if (parent == NULL)
		return FALSE;

	path = gtk_tree_model_get_path (GTK_TREE_MODEL (parent->cv->store),
											  &parent->iter);
	ret = !gtk_tree_view_row_expanded (((treeview *)parent->cv)->tree, path);
	gtk_tree_path_free (path);
	
	return ret;
}
