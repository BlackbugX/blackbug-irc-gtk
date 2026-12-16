/* X-Chat
 * Copyright (C) 1998-2007 Peter Zelezny.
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
#include <stdlib.h>
#include <fcntl.h>
#include <string.h>

#ifdef WIN32
#include <windows.h>
#include <io.h>
#else
#include <unistd.h>
#endif

#include "fe-gtk.h"
#include "../common/blackbug-version.h"

#include <gdk/gdkkeysyms.h>
#include <gio/gio.h>		/* HTTPS network discovery for the bouncer login */

#include "../common/hexchat.h"
#include "../common/hexchatc.h"
#include "../common/cfgfiles.h"
#include "../common/outbound.h"
#include "../common/ignore.h"
#include "../common/fe.h"
#include "../common/server.h"
#include "../common/servlist.h"
#include "../common/notify.h"
#include "../common/util.h"
#include "../common/text.h"
#include "../common/blackbug-fancy.h"
#include "xtext.h"
#include "ascii.h"
#include "banlist.h"
#include "chanlist.h"
#include "editlist.h"
#include "fkeys.h"
#include "gtkutil.h"
#include "maingui.h"
#include "notifygui.h"
#include "pixmaps.h"
#include "rawlog.h"
#include "palette.h"
#include "blackbug-themes.h"
#include "blackbug-linkpreview.h"
#include "blackbug-icons.h"
#include "blackbug-avatar.h"
#include "blackbug-mentions.h"
#include "blackbug-splash.h"
#include "blackbug-prefs.h"
#include "plugingui.h"
#include "search.h"
#include "textgui.h"
#include "urlgrab.h"
#include "userlistgui.h"
#include "menu.h"
#include "blackbug-frame.h"
#include "servlistgui.h"

static GSList *submenu_list;

enum
{
	M_MENUITEM,
	M_NEWMENU,
	M_END,
	M_SEP,
	M_MENUTOG,
	M_MENURADIO,
	M_MENUSTOCK,
	M_MENUPIX,
	M_MENUSUB
};

struct mymenu
{
	char *text;
	void *callback;
	char *image;
	unsigned char type;	/* M_XXX */
	unsigned char id;		/* MENU_ID_XXX (menu.h) */
	unsigned char state;	/* ticked or not? */
	unsigned char sensitive;	/* shaded out? */
	guint key;				/* GDK_KEY_x */
};

#define XCMENU_DOLIST 1
#define XCMENU_SHADED 1
#define XCMENU_MARKUP 2
#define XCMENU_MNEMONIC 4

/* execute a userlistbutton/popupmenu command */

static void
nick_command (session * sess, char *cmd)
{
	if (*cmd == '!')
		hexchat_exec (cmd + 1);
	else
		handle_command (sess, cmd, TRUE);
}

/* fill in the %a %s %n etc and execute the command */

void
nick_command_parse (session *sess, char *cmd, char *nick, char *allnick)
{
	char *buf;
	char *host = _("Host unknown");
	char *account = _("Account unknown");
	struct User *user;
	int len;

/*	if (sess->type == SESS_DIALOG)
	{
		buf = (char *)(GTK_ENTRY (sess->gui->topic_entry)->text);
		buf = strrchr (buf, '@');
		if (buf)
			host = buf + 1;
	} else*/
	{
		user = userlist_find (sess, nick);
		if (user)
		{
			if (user->hostname)
				host = strchr (user->hostname, '@') + 1;
			if (user->account)
				account = user->account;
		}
	}

	/* this can't overflow, since popup->cmd is only 256 */
	len = strlen (cmd) + strlen (nick) + strlen (allnick) + 512;
	buf = g_malloc (len);

	auto_insert (buf, len, cmd, 0, 0, allnick, sess->channel, "",
					 server_get_network (sess->server, TRUE), host,
					 sess->server->nick, nick, account);

	nick_command (sess, buf);

	g_free (buf);
}

/* userlist button has been clicked */

void
userlist_button_cb (GtkWidget * button, char *cmd)
{
	int i, num_sel, using_allnicks = FALSE;
	char **nicks, *allnicks;
	char *nick = NULL;
	session *sess;

	sess = current_sess;

	if (strstr (cmd, "%a"))
		using_allnicks = TRUE;

	if (sess->type == SESS_DIALOG)
	{
		/* fake a selection */
		nicks = g_new (char *, 2);
		nicks[0] = g_strdup (sess->channel);
		nicks[1] = NULL;
		num_sel = 1;
	}
	else
	{
		/* find number of selected rows */
		nicks = userlist_selection_list (sess->gui->user_tree, &num_sel);
		if (num_sel < 1)
		{
			nick_command_parse (sess, cmd, "", "");

			g_free (nicks);
			return;
		}
	}

	/* create "allnicks" string */
	allnicks = g_malloc (((NICKLEN + 1) * num_sel) + 1);
	*allnicks = 0;

	i = 0;
	while (nicks[i])
	{
		if (i > 0)
			strcat (allnicks, " ");
		strcat (allnicks, nicks[i]);

		if (!nick)
			nick = nicks[0];

		/* if not using "%a", execute the command once for each nickname */
		if (!using_allnicks)
			nick_command_parse (sess, cmd, nicks[i], "");

		i++;
	}

	if (using_allnicks)
	{
		if (!nick)
			nick = "";
		nick_command_parse (sess, cmd, nick, allnicks);
	}

	while (num_sel)
	{
		num_sel--;
		g_free (nicks[num_sel]);
	}

	g_free (nicks);
	g_free (allnicks);
}

/* a popup-menu-item has been selected */

static void
popup_menu_cb (GtkWidget * item, char *cmd)
{
	char *nick;

	/* the userdata is set in menu_quick_item() */
	nick = g_object_get_data (G_OBJECT (item), "u");

	if (!nick)	/* userlist popup menu */
	{
		/* treat it just like a userlist button */
		userlist_button_cb (NULL, cmd);
		return;
	}

	if (!current_sess)	/* for url grabber window */
		nick_command_parse (sess_list->data, cmd, nick, nick);
	else
		nick_command_parse (current_sess, cmd, nick, nick);
}

GtkWidget *
menu_toggle_item (char *label, GtkWidget *menu, void *callback, void *userdata,
						int state)
{
	GtkWidget *item;

	item = gtk_check_menu_item_new_with_mnemonic (label);
	gtk_check_menu_item_set_active ((GtkCheckMenuItem*)item, state);
	gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
	g_signal_connect (G_OBJECT (item), "activate",
							G_CALLBACK (callback), userdata);
	gtk_widget_show (item);

	return item;
}

static const char *menu_item_icon_key (const char *eng);	/* defined below */

GtkWidget *
menu_quick_item (char *cmd, char *label, GtkWidget * menu, int flags,
					  gpointer userdata, char *icon)
{
	GtkWidget *img, *item;
	char *path;

	if (!label)
		item = gtk_menu_item_new ();
	else
	{
		if (icon)
		{
			/* CloudIRC: GTK stock icons -> our matching Blackbug line icon, so
			 * the whole menu is one recolourable line-icon set */
			GdkPixbuf *lpb = NULL;
			if (label[0] && g_str_has_prefix (icon, "gtk-"))
				lpb = blackbug_ui_icon (menu_item_icon_key (label), 16);

			item = gtk_image_menu_item_new_with_mnemonic (label);
			img = NULL;
			if (lpb)
			{
				img = gtk_image_new_from_pixbuf (lpb);
				g_object_unref (lpb);
			}
			else if (access (icon, R_OK) == 0)	/* try fullpath */
				img = gtk_image_new_from_file (icon);
			else
			{
				/* try relative to <xdir> */
				path = g_build_filename (get_xdir (), icon, NULL);
				if (access (path, R_OK) == 0)
					img = gtk_image_new_from_file (path);
				else
					img = gtk_image_new_from_stock (icon, GTK_ICON_SIZE_MENU);
				g_free (path);
			}

			if (img)
			{
				gtk_image_menu_item_set_image ((GtkImageMenuItem *)item, img);
#if GTK_CHECK_VERSION(2,16,0)
				gtk_image_menu_item_set_always_show_image ((GtkImageMenuItem *) item, TRUE);
#endif
			}
		}
		else if (flags & XCMENU_MARKUP)
		{
			item = gtk_menu_item_new_with_label ("");
			if (flags & XCMENU_MNEMONIC)
				gtk_label_set_markup_with_mnemonic (GTK_LABEL (GTK_BIN (item)->child), label);
			else
				gtk_label_set_markup (GTK_LABEL (GTK_BIN (item)->child), label);
		}
		else
		{
			/* CloudIRC: no explicit icon -> attach a Blackbug line icon derived
			 * from the label, so every popup-menu item has a (recolourable) icon */
			GdkPixbuf *lpb = label[0] ? blackbug_ui_icon (menu_item_icon_key (label), 16) : NULL;

			if (lpb)
			{
				if (flags & XCMENU_MNEMONIC)
					item = gtk_image_menu_item_new_with_mnemonic (label);
				else
					item = gtk_image_menu_item_new_with_label (label);
				img = gtk_image_new_from_pixbuf (lpb);
				g_object_unref (lpb);
				gtk_image_menu_item_set_image ((GtkImageMenuItem *) item, img);
#if GTK_CHECK_VERSION(2,16,0)
				gtk_image_menu_item_set_always_show_image ((GtkImageMenuItem *) item, TRUE);
#endif
			}
			else if (flags & XCMENU_MNEMONIC)
				item = gtk_menu_item_new_with_mnemonic (label);
			else
				item = gtk_menu_item_new_with_label (label);
		}
	}
	gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
	g_object_set_data (G_OBJECT (item), "u", userdata);
	if (cmd)
		g_signal_connect (G_OBJECT (item), "activate",
								G_CALLBACK (popup_menu_cb), cmd);
	if (flags & XCMENU_SHADED)
		gtk_widget_set_sensitive (GTK_WIDGET (item), FALSE);
	gtk_widget_show_all (item);

	return item;
}

static void
menu_quick_item_with_callback (void *callback, char *label, GtkWidget * menu,
										 void *arg)
{
	GtkWidget *item, *img;
	/* CloudIRC: give these (channel menu, URL menu, usermenu edit) a line icon */
	GdkPixbuf *lpb = (label && label[0]) ?
		blackbug_ui_icon (menu_item_icon_key (label), 16) : NULL;

	if (lpb)
	{
		item = gtk_image_menu_item_new_with_label (label);
		img = gtk_image_new_from_pixbuf (lpb);
		g_object_unref (lpb);
		gtk_image_menu_item_set_image ((GtkImageMenuItem *) item, img);
#if GTK_CHECK_VERSION(2,16,0)
		gtk_image_menu_item_set_always_show_image ((GtkImageMenuItem *) item, TRUE);
#endif
	}
	else
		item = gtk_menu_item_new_with_label (label);

	gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
	g_signal_connect (G_OBJECT (item), "activate",
							G_CALLBACK (callback), arg);
	gtk_widget_show (item);
}

GtkWidget *
menu_quick_sub (char *name, GtkWidget *menu, GtkWidget **sub_item_ret, int flags, int pos)
{
	GtkWidget *sub_menu;
	GtkWidget *sub_item;

	if (!name)
		return menu;

	/* Code to add a submenu */
	sub_menu = gtk_menu_new ();
	if (flags & XCMENU_MARKUP)
	{
		sub_item = gtk_menu_item_new_with_label ("");
		gtk_label_set_markup (GTK_LABEL (GTK_BIN (sub_item)->child), name);
	}
	else
	{
		/* CloudIRC: line icon on submenu parents (Operator Actions, Kick/Ban,
		 * CTCP, the nick submenu...) */
		GdkPixbuf *lpb = name[0] ? blackbug_ui_icon (menu_item_icon_key (name), 16) : NULL;

		if (lpb)
		{
			GtkWidget *img;
			if (flags & XCMENU_MNEMONIC)
				sub_item = gtk_image_menu_item_new_with_mnemonic (name);
			else
				sub_item = gtk_image_menu_item_new_with_label (name);
			img = gtk_image_new_from_pixbuf (lpb);
			g_object_unref (lpb);
			gtk_image_menu_item_set_image ((GtkImageMenuItem *) sub_item, img);
#if GTK_CHECK_VERSION(2,16,0)
			gtk_image_menu_item_set_always_show_image ((GtkImageMenuItem *) sub_item, TRUE);
#endif
		}
		else if (flags & XCMENU_MNEMONIC)
			sub_item = gtk_menu_item_new_with_mnemonic (name);
		else
			sub_item = gtk_menu_item_new_with_label (name);
	}
	gtk_menu_shell_insert (GTK_MENU_SHELL (menu), sub_item, pos);
	gtk_widget_show (sub_item);
	gtk_menu_item_set_submenu (GTK_MENU_ITEM (sub_item), sub_menu);

	if (sub_item_ret)
		*sub_item_ret = sub_item;

	if (flags & XCMENU_DOLIST)
		/* We create a new element in the list */
		submenu_list = g_slist_prepend (submenu_list, sub_menu);
	return sub_menu;
}

static GtkWidget *
menu_quick_endsub (void)
{
	/* Just delete the first element in the linked list pointed to by first */
	if (submenu_list)
		submenu_list = g_slist_remove (submenu_list, submenu_list->data);

	if (submenu_list)
		return (submenu_list->data);
	else
		return NULL;
}

static void
toggle_cb (GtkWidget *item, char *pref_name)
{
	char buf[256];

	if (GTK_CHECK_MENU_ITEM (item)->active)
		g_snprintf (buf, sizeof (buf), "set %s 1", pref_name);
	else
		g_snprintf (buf, sizeof (buf), "set %s 0", pref_name);

	handle_command (current_sess, buf, FALSE);
}

static int
is_in_path (char *cmd)
{
	char *orig = g_strdup (cmd + 1);	/* 1st char is "!" */
	char *prog = orig;
	char **argv;
	int argc;

	/* special-case these default entries. */
	/*                  123456789012345678 */
	if (strncmp (prog, "gnome-terminal -x ", 18) == 0)
	/* don't check for gnome-terminal, but the thing it's executing! */
		prog += 18;

	if (g_shell_parse_argv (prog, &argc, &argv, NULL))
	{
		char *path = g_find_program_in_path (argv[0]);
		g_strfreev (argv);
		if (path)
		{
			g_free (path);
			g_free (orig);
			return 1;
		}
	}

	g_free (orig);
	return 0;
}

/* syntax: "LABEL~ICON~STUFF~ADDED~LATER~" */

static void
menu_extract_icon (char *name, char **label, char **icon)
{
	char *p = name;
	char *start = NULL;
	char *end = NULL;

	while (*p)
	{
		if (*p == '~')
		{
			/* escape \~ */
			if (p == name || p[-1] != '\\')
			{
				if (!start)
					start = p + 1;
				else if (!end)
					end = p + 1;
			}
		}
		p++;
	}

	if (!end)
		end = p;

	if (start && start != end)
	{
		*label = g_strndup (name, (start - name) - 1);
		*icon = g_strndup (start, (end - start) - 1);
	}
	else
	{
		*label = g_strdup (name);
		*icon = NULL;
	}
}

/* append items to "menu" using the (struct popup*) list provided */

void
menu_create (GtkWidget *menu, GSList *list, char *target, int check_path)
{
	struct popup *pop;
	GtkWidget *tempmenu = menu, *subitem = NULL;
	int childcount = 0;

	submenu_list = g_slist_prepend (0, menu);
	while (list)
	{
		pop = (struct popup *) list->data;

		if (!g_ascii_strncasecmp (pop->name, "SUB", 3))
		{
			childcount = 0;
			tempmenu = menu_quick_sub (pop->cmd, tempmenu, &subitem, XCMENU_DOLIST|XCMENU_MNEMONIC, -1);

		} else if (!g_ascii_strncasecmp (pop->name, "TOGGLE", 6))
		{
			childcount++;
			menu_toggle_item (pop->name + 7, tempmenu, toggle_cb, pop->cmd,
									cfg_get_bool (pop->cmd));

		} else if (!g_ascii_strncasecmp (pop->name, "ENDSUB", 6))
		{
			/* empty sub menu due to no programs in PATH? */
			if (check_path && childcount < 1)
				gtk_widget_destroy (subitem);
			subitem = NULL;

			if (tempmenu != menu)
				tempmenu = menu_quick_endsub ();
			/* If we get here and tempmenu equals menu that means we havent got any submenus to exit from */

		} else if (!g_ascii_strncasecmp (pop->name, "SEP", 3))
		{
			menu_quick_item (0, 0, tempmenu, XCMENU_SHADED, 0, 0);

		} else
		{
			char *icon, *label;

			/* default command in hexchat.c */
			if (pop->cmd[0] == 'n' && !strcmp (pop->cmd, "notify -n ASK %s"))
			{
				/* don't create this item if already in notify list */
				if (!target || notify_is_in_list (current_sess->server, target))
				{
					list = list->next;
					continue;
				}
			}

			menu_extract_icon (pop->name, &label, &icon);

			if (!check_path || pop->cmd[0] != '!')
			{
				menu_quick_item (pop->cmd, label, tempmenu, 0, target, icon);
			/* check if the program is in path, if not, leave it out! */
			} else if (is_in_path (pop->cmd))
			{
				childcount++;
				menu_quick_item (pop->cmd, label, tempmenu, 0, target, icon);
			}

			g_free (label);
			g_free (icon);
		}

		list = list->next;
	}

	/* Let's clean up the linked list from mem */
	while (submenu_list)
		submenu_list = g_slist_remove (submenu_list, submenu_list->data);
}

static char *str_copy = NULL;		/* for all pop-up menus */
static GtkWidget *nick_submenu = NULL;	/* user info submenu */

static void
menu_destroy (GtkWidget *menu, gpointer objtounref)
{
	gtk_widget_destroy (menu);
	g_object_unref (menu);
	if (objtounref)
		g_object_unref (G_OBJECT (objtounref));
	nick_submenu = NULL;
}

static void
menu_popup (GtkWidget *menu, GdkEventButton *event, gpointer objtounref)
{
	if (event && event->window)
		gtk_menu_set_screen (GTK_MENU (menu), gdk_window_get_screen (event->window));

	g_object_ref (menu);
	g_object_ref_sink (menu);
	g_object_unref (menu);
	g_signal_connect (G_OBJECT (menu), "selection-done",
							G_CALLBACK (menu_destroy), objtounref);
	gtk_menu_popup (GTK_MENU (menu), NULL, NULL, NULL, NULL,
						 0, event ? event->time : 0);
}

static void
menu_nickinfo_cb (GtkWidget *menu, session *sess)
{
	char buf[512];

	if (!is_session (sess))
		return;

	/* issue a /WHOIS */
	g_snprintf (buf, sizeof (buf), "WHOIS %s %s", str_copy, str_copy);
	handle_command (sess, buf, FALSE);
	/* and hide the output */
	sess->server->skip_next_whois = 1;
}

static void
copy_to_clipboard_cb (GtkWidget *item, char *url)
{
	gtkutil_copy_to_clipboard (item, NULL, url);
}

/* returns boolean: Some data is missing */

/* append one "<b>Label</b> value" markup row to the info vbox */
static void
nickinfo_row (GtkWidget *vbox, const char *label, const char *value)
{
	GtkWidget *l = gtk_label_new (NULL);
	char *m = g_markup_printf_escaped (
		"<span foreground='#8b93a7'><tt><b>%-10s</b></tt></span> %s",
		label, value ? value : "");
	gtk_label_set_markup (GTK_LABEL (l), m);
	g_free (m);
	gtk_misc_set_alignment (GTK_MISC (l), 0.0, 0.5);
	gtk_box_pack_start (GTK_BOX (vbox), l, FALSE, FALSE, 0);
}

static gboolean
menu_create_nickinfo_menu (struct User *user, GtkWidget *submenu)
{
	char unknown[96];
	char *real, *users_country;
	struct away_msg *away;
	gboolean missing = FALSE;
	GtkWidget *item, *hbox, *vbox, *img;
	GdkPixbuf *avatar;

	g_snprintf (unknown, sizeof (unknown), "<i>%s</i>", _("Unknown"));

	/* One composite "card" row: avatar on the left (full height of the info
	 * block), the info fields stacked on the right — like Blackbug.IRC Neo. */
	item = gtk_menu_item_new ();
	hbox = gtk_hbox_new (FALSE, 12);
	gtk_container_set_border_width (GTK_CONTAINER (hbox), 4);
	gtk_container_add (GTK_CONTAINER (item), hbox);

	avatar = blackbug_avatar_for_nick (user->nick, 72);
	img = gtk_image_new_from_pixbuf (avatar);
	if (avatar)
		g_object_unref (avatar);
	gtk_misc_set_alignment (GTK_MISC (img), 0.5, 0.0);	/* top-aligned, left col */
	gtk_box_pack_start (GTK_BOX (hbox), img, FALSE, FALSE, 0);

	vbox = gtk_vbox_new (FALSE, 1);
	gtk_box_pack_start (GTK_BOX (hbox), vbox, TRUE, TRUE, 0);

	/* nick heading */
	{
		GtkWidget *head = gtk_label_new (NULL);
		char *m = g_markup_printf_escaped (
			"<span foreground='#eef0f6' weight='bold' size='large'>%s</span>",
			user->nick);
		gtk_label_set_markup (GTK_LABEL (head), m);
		g_free (m);
		gtk_misc_set_alignment (GTK_MISC (head), 0.0, 0.5);
		gtk_box_pack_start (GTK_BOX (vbox), head, FALSE, FALSE, 0);
	}

	if (user->realname)
	{
		real = strip_color (user->realname, -1, STRIP_ALL | STRIP_ESCMARKUP);
		nickinfo_row (vbox, _("Real Name:"), real);
		g_free (real);
	}
	else
		nickinfo_row (vbox, _("Real Name:"), unknown);

	nickinfo_row (vbox, _("User:"), user->hostname ? user->hostname : unknown);
	nickinfo_row (vbox, _("Account:"), user->account ? user->account : unknown);

	users_country = country (user->hostname);
	if (users_country)
		nickinfo_row (vbox, _("Country:"), users_country);

	nickinfo_row (vbox, _("Server:"), user->servername ? user->servername : unknown);

	if (user->lasttalk)
	{
		char min[96];
		g_snprintf (min, sizeof (min), _("%u minutes ago"),
					(unsigned int) ((time (0) - user->lasttalk) / 60));
		nickinfo_row (vbox, _("Last Msg:"), min);
	}
	else
		nickinfo_row (vbox, _("Last Msg:"), unknown);

	if (user->away)
	{
		away = server_away_find_message (current_sess->server, user->nick);
		if (away)
		{
			char *msg = strip_color (away->message ? away->message : unknown,
									 -1, STRIP_ALL | STRIP_ESCMARKUP);
			nickinfo_row (vbox, _("Away Msg:"), msg);
			g_free (msg);
		}
		else
			missing = TRUE;
	}

	gtk_widget_show_all (item);
	gtk_menu_shell_append (GTK_MENU_SHELL (submenu), item);

	return missing;
}

void
fe_userlist_update (session *sess, struct User *user)
{
	GList *items, *next;

	if (!nick_submenu || !str_copy)
		return;

	/* not the same nick as the menu? */
	if (sess->server->p_cmp (user->nick, str_copy))
		return;

	/* get rid of the "show" signal */
	g_signal_handlers_disconnect_by_func (nick_submenu, menu_nickinfo_cb, sess);

	/* destroy all the old items */
	items = ((GtkMenuShell *) nick_submenu)->children;
	while (items)
	{
		next = items->next;
		gtk_widget_destroy (items->data);
		items = next;
	}

	/* and re-create them with new info */
	menu_create_nickinfo_menu (user, nick_submenu);
}

/* CloudIRC: open the colourful profile/WHOIS card. Fire a card-only WHOIS so
 * the card gets the FULL picture — host, real name, channels, server, idle,
 * sign-on, account, away — with the text output suppressed (no server-tab
 * spam). The collector in proto-irc.c pops fe_whois_card() at end-of-whois. */
static void
menu_open_card_cb (GtkWidget *item, gpointer ud)
{
	char buf[512];
	struct User *user;
	struct whois_card_info info;
	char *at;

	if (!current_sess || !current_sess->server || !str_copy)
		return;

	/* 1) pop an INSTANT card from what the userlist already knows (no lag) */
	user = userlist_find (current_sess, str_copy);
	if (!user)
		user = userlist_find_global (current_sess->server, str_copy);
	if (user)
	{
		memset (&info, 0, sizeof info);
		info.idle = -1;
		g_strlcpy (info.nick, user->nick, sizeof info.nick);
		if (user->hostname)
		{
			at = strchr (user->hostname, '@');
			if (at)
			{
				int n = (int) (at - user->hostname);
				if (n >= (int) sizeof info.user)
					n = sizeof info.user - 1;
				memcpy (info.user, user->hostname, n);
				info.user[n] = 0;
				g_strlcpy (info.host, at + 1, sizeof info.host);
			}
			else
				g_strlcpy (info.host, user->hostname, sizeof info.host);
		}
		if (user->realname)   g_strlcpy (info.realname, user->realname, sizeof info.realname);
		if (user->account)    g_strlcpy (info.account, user->account, sizeof info.account);
		if (user->servername) g_strlcpy (info.server, user->servername, sizeof info.server);
		fe_whois_card (current_sess->server, &info);
	}

	/* 2) fire a card-only WHOIS in the background; when it lands the card is
	 * upgraded in place with the full info (channels, idle, sign-on, away). */
	current_sess->server->skip_next_whois = 1;
	current_sess->server->whois_want_card = 1;
	g_snprintf (buf, sizeof (buf), "WHOIS %s %s", str_copy, str_copy);
	handle_command (current_sess, buf, FALSE);
}

void
menu_nickmenu (session *sess, GdkEventButton *event, char *nick, int num_sel)
{
	char buf[512];
	struct User *user;
	GtkWidget *menu = gtk_menu_new ();

	g_free (str_copy);
	str_copy = g_strdup (nick);

	submenu_list = 0;	/* first time through, might not be 0 */

	/* more than 1 nick selected? */
	if (num_sel > 1)
	{
		g_snprintf (buf, sizeof (buf), _("%d nicks selected."), num_sel);
		menu_quick_item (0, buf, menu, 0, 0, 0);
		menu_quick_item (0, 0, menu, XCMENU_SHADED, 0, 0);
	} else
	{
		user = userlist_find (sess, nick);	/* lasttalk is channel specific */
		if (!user)
			user = userlist_find_global (current_sess->server, nick);
		if (user)
		{
			/* One entry, labelled with the nick and a mini avatar on the left:
			 * it opens the zoomable Profile Card (avatar + all the info). No
			 * separate "information" submenu — the card holds the same data. */
			GdkPixbuf *av = blackbug_avatar_for_nick (nick, 24);
			GtkWidget *it = gtk_image_menu_item_new_with_label (nick);

			if (av)
			{
				GtkWidget *im = gtk_image_new_from_pixbuf (av);
				gtk_image_menu_item_set_image (GTK_IMAGE_MENU_ITEM (it), im);
				g_object_unref (av);
			}
			gtk_image_menu_item_set_always_show_image (GTK_IMAGE_MENU_ITEM (it), TRUE);
			g_signal_connect (G_OBJECT (it), "activate",
							  G_CALLBACK (menu_open_card_cb), NULL);
			gtk_menu_shell_append (GTK_MENU_SHELL (menu), it);
			gtk_widget_show_all (it);

			menu_quick_item (0, 0, menu, XCMENU_SHADED, 0, 0);	/* separator */
			nick_submenu = NULL;
		}
	}

	if (num_sel > 1)
		menu_create (menu, popup_list, NULL, FALSE);
	else
		menu_create (menu, popup_list, str_copy, FALSE);

	if (num_sel == 0)	/* xtext click */
		menu_add_plugin_items (menu, "\x5$NICK", str_copy);
	else	/* userlist treeview click */
		menu_add_plugin_items (menu, "\x5$NICK", NULL);

	menu_popup (menu, event, NULL);
}

/* stuff for the View menu */

static void
menu_showhide_cb (session *sess)
{
	if (prefs.hex_gui_hide_menu)
		gtk_widget_hide (sess->gui->menu);
	else
		gtk_widget_show (sess->gui->menu);
}

static void
menu_topic_showhide_cb (session *sess)
{
	if (prefs.hex_gui_topicbar)
		gtk_widget_show (sess->gui->topic_bar);
	else
		gtk_widget_hide (sess->gui->topic_bar);
}

static void
menu_userlist_showhide_cb (session *sess)
{
	mg_decide_userlist (sess, TRUE);
}

static void
menu_ulbuttons_showhide_cb (session *sess)
{
	if (prefs.hex_gui_ulist_buttons)
		gtk_widget_show (sess->gui->button_box);
	else
		gtk_widget_hide (sess->gui->button_box);
}

static void
menu_cmbuttons_showhide_cb (session *sess)
{
	switch (sess->type)
	{
	case SESS_CHANNEL:
		if (prefs.hex_gui_mode_buttons)
			gtk_widget_show (sess->gui->topicbutton_box);
		else
			gtk_widget_hide (sess->gui->topicbutton_box);
		break;
	default:
		gtk_widget_hide (sess->gui->topicbutton_box);
	}
}

static void
menu_setting_foreach (void (*callback) (session *), int id, guint state)
{
	session *sess;
	GSList *list;
	int maindone = FALSE;	/* do it only once for EVERY tab */

	list = sess_list;
	while (list)
	{
		sess = list->data;

		if (!sess->gui->is_tab || !maindone)
		{
			if (sess->gui->is_tab)
				maindone = TRUE;
			if (id != -1)
				GTK_CHECK_MENU_ITEM (sess->gui->menu_item[id])->active = state;
			if (callback)
				callback (sess);
		}

		list = list->next;
	}
}

void
menu_bar_toggle (void)
{
	prefs.hex_gui_hide_menu = !prefs.hex_gui_hide_menu;
	menu_setting_foreach (menu_showhide_cb, MENU_ID_MENUBAR, !prefs.hex_gui_hide_menu);
}

static void
menu_bar_toggle_cb (void)
{
	menu_bar_toggle ();
	if (prefs.hex_gui_hide_menu)
		fe_message (_("The Menubar is now hidden. You can show it again"
						  " by pressing Control+F9 or right-clicking in a blank part of"
						  " the main text area."), FE_MSG_INFO);
}

static void
menu_topicbar_toggle (GtkWidget *wid, gpointer ud)
{
	prefs.hex_gui_topicbar = !prefs.hex_gui_topicbar;
	menu_setting_foreach (menu_topic_showhide_cb, MENU_ID_TOPICBAR,
								 prefs.hex_gui_topicbar);
}

static void
menu_userlist_toggle (GtkWidget *wid, gpointer ud)
{
	prefs.hex_gui_ulist_hide = !prefs.hex_gui_ulist_hide;
	menu_setting_foreach (menu_userlist_showhide_cb, MENU_ID_USERLIST,
								 !prefs.hex_gui_ulist_hide);
}

static void
menu_ulbuttons_toggle (GtkWidget *wid, gpointer ud)
{
	prefs.hex_gui_ulist_buttons = !prefs.hex_gui_ulist_buttons;
	menu_setting_foreach (menu_ulbuttons_showhide_cb, MENU_ID_ULBUTTONS,
								 prefs.hex_gui_ulist_buttons);
}

static void
menu_cmbuttons_toggle (GtkWidget *wid, gpointer ud)
{
	prefs.hex_gui_mode_buttons = !prefs.hex_gui_mode_buttons;
	menu_setting_foreach (menu_cmbuttons_showhide_cb, MENU_ID_MODEBUTTONS,
								 prefs.hex_gui_mode_buttons);
}

static void
menu_fullscreen_toggle (GtkWidget *wid, gpointer ud)
{
	if (!prefs.hex_gui_win_fullscreen)
		gtk_window_fullscreen (GTK_WINDOW(parent_window));
	else
	{
		gtk_window_unfullscreen (GTK_WINDOW(parent_window));

#ifdef WIN32
		if (!prefs.hex_gui_win_state) /* not maximized */
		{
			/* other window managers seem to handle this */
			gtk_window_resize (GTK_WINDOW (parent_window),
				prefs.hex_gui_win_width, prefs.hex_gui_win_height);
			gtk_window_move (GTK_WINDOW (parent_window),
				prefs.hex_gui_win_left, prefs.hex_gui_win_top);
		}
#endif
	}
}

void
menu_middlemenu (session *sess, GdkEventButton *event)
{
	GtkWidget *menu;
	GtkAccelGroup *accel_group;

	accel_group = gtk_accel_group_new ();
	menu = menu_create_main (accel_group, FALSE, sess->server->is_away, !sess->gui->is_tab, NULL);
	menu_popup (menu, event, accel_group);
}

static void
open_url_cb (GtkWidget *item, char *url)
{
	char buf[512];

	/* pass this to /URL so it can handle irc:// */
	g_snprintf (buf, sizeof (buf), "URL %s", url);
	handle_command (current_sess, buf, FALSE);
}

static void
preview_url_cb (GtkWidget *item, char *url)
{
	blackbug_linkpreview_show (url);
}

void
menu_urlmenu (GdkEventButton *event, char *url)
{
	GtkWidget *menu;
	char *tmp, *chop;

	g_free (str_copy);
	str_copy = g_strdup (url);

	menu = gtk_menu_new ();
	/* more than 51 chars? Chop it */
	if (g_utf8_strlen (str_copy, -1) >= 52)
	{
		tmp = g_strdup (str_copy);
		chop = g_utf8_offset_to_pointer (tmp, 48);
		chop[0] = chop[1] = chop[2] = '.';
		chop[3] = 0;
		menu_quick_item (0, tmp, menu, XCMENU_SHADED, 0, 0);
		g_free (tmp);
	} else
	{
		menu_quick_item (0, str_copy, menu, XCMENU_SHADED, 0, 0);
	}
	menu_quick_item (0, 0, menu, XCMENU_SHADED, 0, 0);

	/* Two hardcoded entries */
	if (strncmp (str_copy, "irc://", 6) == 0 ||
	    strncmp (str_copy, "ircs://",7) == 0)
		menu_quick_item_with_callback (open_url_cb, _("Connect"), menu, str_copy);
	else
	{
		menu_quick_item_with_callback (open_url_cb, _("Open Link in Browser"), menu, str_copy);
		menu_quick_item_with_callback (preview_url_cb, _("Preview Link"), menu, str_copy);
	}
	menu_quick_item_with_callback (copy_to_clipboard_cb, _("Copy Selected Link"), menu, str_copy);
	/* custom ones from urlhandlers.conf */
	menu_create (menu, urlhandler_list, str_copy, TRUE);
	menu_add_plugin_items (menu, "\x4$URL", str_copy);
	menu_popup (menu, event, NULL);
}

static void
menu_chan_cycle (GtkWidget * menu, char *chan)
{
	char tbuf[256];

	if (current_sess)
	{
		g_snprintf (tbuf, sizeof tbuf, "CYCLE %s", chan);
		handle_command (current_sess, tbuf, FALSE);
	}
}

static void
menu_chan_part (GtkWidget * menu, char *chan)
{
	char tbuf[256];

	if (current_sess)
	{
		g_snprintf (tbuf, sizeof tbuf, "part %s", chan);
		handle_command (current_sess, tbuf, FALSE);
	}
}

static void
menu_chan_focus (GtkWidget * menu, char *chan)
{
	char tbuf[256];

	if (current_sess)
	{
		g_snprintf (tbuf, sizeof tbuf, "doat %s gui focus", chan);
		handle_command (current_sess, tbuf, FALSE);
	}
}

static void
menu_chan_join (GtkWidget * menu, char *chan)
{
	char tbuf[256];

	if (current_sess)
	{
		g_snprintf (tbuf, sizeof tbuf, "join %s", chan);
		handle_command (current_sess, tbuf, FALSE);
	}
}

void
menu_chanmenu (struct session *sess, GdkEventButton * event, char *chan)
{
	GtkWidget *menu;
	int is_joined = FALSE;
	session * chan_session;

	chan_session = find_channel (sess->server, chan);

	if (chan_session)
		is_joined = TRUE;

	g_free (str_copy);
	str_copy = g_strdup (chan);

	menu = gtk_menu_new ();

	menu_quick_item (0, chan, menu, XCMENU_SHADED, str_copy, 0);
	menu_quick_item (0, 0, menu, XCMENU_SHADED, str_copy, 0);

	if (!is_joined)
		menu_quick_item_with_callback (menu_chan_join, _("Join Channel"), menu,
												 str_copy);
	else
	{
		if (chan_session != current_sess)
			menu_quick_item_with_callback (menu_chan_focus, _("Focus Channel"), menu,
													 str_copy);
		menu_quick_item_with_callback (menu_chan_part, _("Part Channel"), menu,
												 str_copy);
		menu_quick_item_with_callback (menu_chan_cycle, _("Cycle Channel"), menu,
												 str_copy);
	}

	menu_addfavoritemenu (sess->server, menu, str_copy, FALSE);

	menu_add_plugin_items (menu, "\x5$CHAN", str_copy);
	menu_popup (menu, event, NULL);
}

static void
menu_delfav_cb (GtkWidget *item, server *serv)
{
	servlist_autojoinedit (serv->network, str_copy, FALSE);
}

static void
menu_addfav_cb (GtkWidget *item, server *serv)
{
	servlist_autojoinedit (serv->network, str_copy, TRUE);
}

void
menu_addfavoritemenu (server *serv, GtkWidget *menu, char *channel, gboolean istree)
{
	char *str;
	
	if (!serv->network)
		return;

	if (channel != str_copy)
	{
		g_free (str_copy);
		str_copy = g_strdup (channel);
	}
	
	if (istree)
		str = _("_Autojoin");
	else
		str = _("Autojoin Channel");

	if (joinlist_is_in_list (serv, channel))
	{
		menu_toggle_item (str, menu, menu_delfav_cb, serv, TRUE);
	}
	else
	{
		menu_toggle_item (str, menu, menu_addfav_cb, serv, FALSE);
	}
}

static void
menu_delautoconn_cb (GtkWidget *item, server *serv)
{
	((ircnet*)serv->network)->flags &= ~FLAG_AUTO_CONNECT;
	servlist_save ();
}

static void
menu_addautoconn_cb (GtkWidget *item, server *serv)
{
	((ircnet*)serv->network)->flags |= FLAG_AUTO_CONNECT;
	servlist_save ();
}

void
menu_addconnectmenu (server *serv, GtkWidget *menu)
{
	if (!serv->network)
		return;

	if (((ircnet*)serv->network)->flags & FLAG_AUTO_CONNECT)
	{
		menu_toggle_item (_("_Auto-Connect"), menu, menu_delautoconn_cb, serv, TRUE);
	}
	else
	{
		menu_toggle_item (_("_Auto-Connect"), menu, menu_addautoconn_cb, serv, FALSE);
	}
}

static void
menu_open_server_list (GtkWidget *wid, gpointer none)
{
	fe_serverlist_open (current_sess);
}

static void
menu_settings (GtkWidget * wid, gpointer none)
{
	extern void setup_open (void);
	setup_open ();
}

static void
menu_bbsettings (GtkWidget * wid, gpointer none)
{
	blackbug_prefs_show ();
}

static void
menu_usermenu (void)
{
	char buf[128];
	g_snprintf(buf, sizeof(buf), _("User menu - %s"), _(DISPLAY_NAME));
	editlist_gui_open (NULL, NULL, usermenu_list, buf, "usermenu", "usermenu.conf", 0);
}

static void
usermenu_create (GtkWidget *menu)
{
	menu_create (menu, usermenu_list, "", FALSE);
	menu_quick_item (0, 0, menu, XCMENU_SHADED, 0, 0);	/* sep */
	menu_quick_item_with_callback (menu_usermenu, _("Edit This Menu" ELLIPSIS), menu, 0);
}

static void
usermenu_destroy (GtkWidget * menu)
{
	GList *items = ((GtkMenuShell *) menu)->children;
	GList *next;

	while (items)
	{
		next = items->next;
		gtk_widget_destroy (items->data);
		items = next;
	}
}

void
usermenu_update (void)
{
	int done_main = FALSE;
	GSList *list = sess_list;
	session *sess;
	GtkWidget *menu;

	while (list)
	{
		sess = list->data;
		menu = sess->gui->menu_item[MENU_ID_USERMENU];
		if (sess->gui->is_tab)
		{
			if (!done_main && menu)
			{
				usermenu_destroy (menu);
				usermenu_create (menu);
				done_main = TRUE;
			}
		} else if (menu)
		{
			usermenu_destroy (menu);
			usermenu_create (menu);
		}
		list = list->next;
	}
}

static void
menu_newserver_window (GtkWidget * wid, gpointer none)
{
	int old = prefs.hex_gui_tab_chans;

	prefs.hex_gui_tab_chans = 0;
	new_ircwindow (NULL, NULL, SESS_SERVER, 0);
	prefs.hex_gui_tab_chans = old;
}

static void
menu_newchannel_window (GtkWidget * wid, gpointer none)
{
	int old = prefs.hex_gui_tab_chans;

	prefs.hex_gui_tab_chans = 0;
	new_ircwindow (current_sess->server, NULL, SESS_CHANNEL, 0);
	prefs.hex_gui_tab_chans = old;
}

static void
menu_newserver_tab (GtkWidget * wid, gpointer none)
{
	int old = prefs.hex_gui_tab_chans;
	int oldf = prefs.hex_gui_tab_newtofront;

	prefs.hex_gui_tab_chans = 1;
	/* force focus if setting is "only requested tabs" */
	if (prefs.hex_gui_tab_newtofront == 2)
		prefs.hex_gui_tab_newtofront = 1;
	new_ircwindow (NULL, NULL, SESS_SERVER, 0);
	prefs.hex_gui_tab_chans = old;
	prefs.hex_gui_tab_newtofront = oldf;
}

static void
menu_newchannel_tab (GtkWidget * wid, gpointer none)
{
	int old = prefs.hex_gui_tab_chans;

	prefs.hex_gui_tab_chans = 1;
	new_ircwindow (current_sess->server, NULL, SESS_CHANNEL, 0);
	prefs.hex_gui_tab_chans = old;
}

static void
menu_rawlog (GtkWidget * wid, gpointer none)
{
	open_rawlog (current_sess->server);
}

static void
menu_mentions (GtkWidget * wid, gpointer none)
{
	blackbug_mentions_show ();
}

/* Blackbug: real in-app log out — hide the windows and re-show the app-lock
 * screen (re-enter your password, reset, or quit). */
static void
menu_lock (GtkWidget * wid, gpointer none)
{
	GList *tops = gtk_window_list_toplevels (), *l, *hidden = NULL;

	for (l = tops; l; l = l->next)
	{
		GtkWidget *win = l->data;
		if (GTK_IS_WINDOW (win)
			&& gtk_window_get_window_type (GTK_WINDOW (win)) == GTK_WINDOW_TOPLEVEL
			&& gtk_widget_get_visible (win))
		{
			gtk_widget_hide (win);
			hidden = g_list_prepend (hidden, win);
		}
	}
	g_list_free (tops);

	blackbug_lock_gate ();	/* blocks until unlocked (or quits on Exit) */

	for (l = hidden; l; l = l->next)
		gtk_widget_show (GTK_WIDGET (l->data));
	g_list_free (hidden);
}

static void
menu_detach (GtkWidget * wid, gpointer none)
{
	mg_detach (current_sess, 0);
}

static void
menu_close (GtkWidget * wid, gpointer none)
{
	mg_close_sess (current_sess);
}

static void
menu_quit (GtkWidget * wid, gpointer none)
{
	mg_open_quit_dialog (FALSE);
}

static void
menu_search (void)
{
	mg_search_toggle (current_sess);
}

static void
menu_search_next (GtkWidget *wid)
{
	mg_search_handle_next(wid, current_sess);
}

static void
menu_search_prev (GtkWidget *wid)
{
	mg_search_handle_previous(wid, current_sess);
}

static void
menu_resetmarker (GtkWidget * wid, gpointer none)
{
	gtk_xtext_reset_marker_pos (GTK_XTEXT (current_sess->gui->xtext));
}

static void
menu_movetomarker (GtkWidget *wid, gpointer none)
{
	marker_reset_reason reason;
	char *str;

	if (!prefs.hex_text_show_marker)
		PrintText (current_sess, _("Marker line disabled."));
	else
	{
		reason = gtk_xtext_moveto_marker_pos (GTK_XTEXT (current_sess->gui->xtext));
		switch (reason) {
		case MARKER_WAS_NEVER_SET:
			str = _("Marker line never set."); break;
		case MARKER_IS_SET:
			str = ""; break;
		case MARKER_RESET_MANUALLY:
			str = _("Marker line reset manually."); break;
		case MARKER_RESET_BY_KILL:
			str = _("Marker line reset because exceeded scrollback limit."); break;
		case MARKER_RESET_BY_CLEAR:
			str = _("Marker line reset by CLEAR command."); break;
		default:
			str = _("Marker line state unknown."); break;
		}
		if (str[0])
			PrintText (current_sess, str);
	}
}

static void
menu_copy_selection (GtkWidget * wid, gpointer none)
{
	gtk_xtext_copy_selection (GTK_XTEXT (current_sess->gui->xtext));
}

static void
menu_clearlogs (GtkWidget * wid, gpointer none)
{
	/* one click: clear the on-screen text + saved scrollback + log file */
	if (current_sess)
		handle_command (current_sess, "CLEARLOGS", FALSE);
}

static void
menu_flushbuffer (GtkWidget * wid, gpointer none)
{
	fe_text_clear (current_sess, 0);
}

static void
savebuffer_req_done (session *sess, char *file)
{
	int fh;

	if (!file)
		return;

	fh = g_open (file, O_TRUNC | O_WRONLY | O_CREAT, 0600);
	if (fh != -1)
	{
		gtk_xtext_save (GTK_XTEXT (sess->gui->xtext), fh);
		close (fh);
	}
}

static void
menu_savebuffer (GtkWidget * wid, gpointer none)
{
	gtkutil_file_req (NULL, _("Select an output filename"), savebuffer_req_done,
							current_sess, NULL, NULL, FRF_WRITE);
}

static void
menu_disconnect (GtkWidget * wid, gpointer none)
{
	handle_command (current_sess, "DISCON", FALSE);
}

static void
menu_reconnect (GtkWidget * wid, gpointer none)
{
	if (current_sess->server->hostname[0])
		handle_command (current_sess, "RECONNECT", FALSE);
	else
		fe_serverlist_open (current_sess);
}

static void
menu_join_cb (GtkWidget *dialog, gint response, GtkEntry *entry)
{
	switch (response)
	{
	case GTK_RESPONSE_ACCEPT:
		menu_chan_join (NULL, entry->text);
		break;

	case GTK_RESPONSE_HELP:
		chanlist_opengui (current_sess->server, TRUE);
		break;
	}

	gtk_widget_destroy (dialog);
}

static void
menu_join_entry_cb (GtkWidget *entry, GtkDialog *dialog)
{
	gtk_dialog_response (dialog, GTK_RESPONSE_ACCEPT);
}

static void
menu_join (GtkWidget * wid, gpointer none)
{
	GtkWidget *hbox, *dialog, *entry, *label;

	dialog = gtk_dialog_new_with_buttons (_("Join Channel"),
									GTK_WINDOW (parent_window), 0,
									_("Retrieve channel list"), GTK_RESPONSE_HELP,
									GTK_STOCK_CANCEL, GTK_RESPONSE_REJECT,
									GTK_STOCK_OK, GTK_RESPONSE_ACCEPT,
									NULL);
	gtk_box_set_homogeneous (GTK_BOX (GTK_DIALOG (dialog)->vbox), TRUE);
	gtk_window_set_position (GTK_WINDOW (dialog), GTK_WIN_POS_MOUSE);
	hbox = gtk_hbox_new (TRUE, 0);

	entry = gtk_entry_new ();
	GTK_ENTRY (entry)->editable = 0;	/* avoid auto-selection */
	gtk_entry_set_text (GTK_ENTRY (entry), "#");
	g_signal_connect (G_OBJECT (entry), "activate",
						 	G_CALLBACK (menu_join_entry_cb), dialog);
	gtk_box_pack_end (GTK_BOX (hbox), entry, 0, 0, 0);

	label = gtk_label_new (_("Enter Channel to Join:"));
	gtk_box_pack_end (GTK_BOX (hbox), label, 0, 0, 0);

	g_signal_connect (G_OBJECT (dialog), "response",
						   G_CALLBACK (menu_join_cb), entry);

	gtk_container_add (GTK_CONTAINER (GTK_DIALOG (dialog)->vbox), hbox);

	gtk_widget_show_all (dialog);

	gtk_editable_set_editable (GTK_EDITABLE (entry), TRUE);
	gtk_editable_set_position (GTK_EDITABLE (entry), 1);
}

static void
menu_away (GtkCheckMenuItem *item, gpointer none)
{
	handle_command (current_sess, gtk_check_menu_item_get_active (item) ? "away" : "back", FALSE);
}

static void
menu_chanlist (GtkWidget * wid, gpointer none)
{
	chanlist_opengui (current_sess->server, FALSE);
}

static void
menu_banlist (GtkWidget * wid, gpointer none)
{
	banlist_opengui (current_sess);
}

#ifdef USE_PLUGIN

static void
menu_loadplugin (void)
{
	plugingui_load ();
}

static void
menu_pluginlist (void)
{
	plugingui_open ();
}

#else

static void
menu_noplugin_info (void)
{
	fe_message (_(DISPLAY_NAME " has been build without plugin support."), FE_MSG_INFO);
}

#define menu_loadplugin menu_noplugin_info
#define menu_pluginlist menu_noplugin_info

#endif

#define usercommands_help  _("User Commands - Special codes:\n\n"\
                           "%c  =  current channel\n"\
									"%e  =  current network name\n"\
									"%m  =  machine info\n"\
                           "%n  =  your nick\n"\
									"%t  =  time/date\n"\
                           "%v  =  Blackbug.IRC version\n"\
                           "%2  =  word 2\n"\
                           "%3  =  word 3\n"\
                           "&2  =  word 2 to the end of line\n"\
                           "&3  =  word 3 to the end of line\n\n"\
                           "eg:\n"\
                           "/cmd john hello\n\n"\
                           "%2 would be \042john\042\n"\
                           "&2 would be \042john hello\042.")

#define ulbutton_help       _("Userlist Buttons - Special codes:\n\n"\
							"%a  =  all selected nicks\n"\
							"%c  =  current channel\n"\
							"%e  =  current network name\n"\
							"%h  =  selected nick's hostname\n"\
							"%m  =  machine info\n"\
							"%n  =  your nick\n"\
							"%s  =  selected nick\n"\
							"%t  =  time/date\n"\
							"%u  =  selected users account")

#define dlgbutton_help      _("Dialog Buttons - Special codes:\n\n"\
							"%a  =  all selected nicks\n"\
							"%c  =  current channel\n"\
							"%e  =  current network name\n"\
							"%h  =  selected nick's hostname\n"\
							"%m  =  machine info\n"\
							"%n  =  your nick\n"\
							"%s  =  selected nick\n"\
							"%t  =  time/date\n"\
							"%u  =  selected users account")

#define ctcp_help          _("CTCP Replies - Special codes:\n\n"\
                           "%d  =  data (the whole ctcp)\n"\
									"%e  =  current network name\n"\
									"%m  =  machine info\n"\
                           "%s  =  nick who sent the ctcp\n"\
                           "%t  =  time/date\n"\
                           "%2  =  word 2\n"\
                           "%3  =  word 3\n"\
                           "&2  =  word 2 to the end of line\n"\
                           "&3  =  word 3 to the end of line\n\n")

#define url_help           _("URL Handlers - Special codes:\n\n"\
                           "%s  =  the URL string\n\n"\
                           "Putting a ! in front of the command\n"\
                           "indicates it should be sent to a\n"\
                           "shell instead of Blackbug.IRC")

static void
menu_usercommands (void)
{
	char buf[128];
	g_snprintf(buf, sizeof(buf), _("User Defined Commands - %s"), _(DISPLAY_NAME));
	editlist_gui_open (NULL, NULL, command_list, buf, "commands", "commands.conf",
							usercommands_help);
}

static void
menu_ulpopup (void)
{
	char buf[128];
	g_snprintf(buf, sizeof(buf), _("Userlist Popup menu -  %s"), _(DISPLAY_NAME));
	editlist_gui_open (NULL, NULL, popup_list, buf, "popup", "popup.conf", ulbutton_help);
}

static void
menu_rpopup (void)
{
	char buf[128];
	g_snprintf(buf, sizeof(buf), _("Replace - %s"), _(DISPLAY_NAME));
	editlist_gui_open (_("Text"), _("Replace with"), replace_list, buf, "replace", "replace.conf", 0);
}

static void
menu_urlhandlers (void)
{
	char buf[128];
	g_snprintf(buf, sizeof(buf), _("URL Handlers - %s"), _(DISPLAY_NAME));
	editlist_gui_open (NULL, NULL, urlhandler_list, buf, "urlhandlers", "urlhandlers.conf", url_help);
}

static void
menu_evtpopup (void)
{
	pevent_dialog_show ();
}

static void
menu_keypopup (void)
{
	key_dialog_show ();
}

static void
menu_ulbuttons (void)
{
	char buf[128];
	g_snprintf(buf, sizeof(buf), _("Userlist buttons - %s"), _(DISPLAY_NAME));
	editlist_gui_open (NULL, NULL, button_list, buf, "buttons", "buttons.conf", ulbutton_help);
}

static void
menu_dlgbuttons (void)
{
	char buf[128];
	g_snprintf(buf, sizeof(buf), _("Dialog buttons - %s"), _(DISPLAY_NAME));
	editlist_gui_open (NULL, NULL, dlgbutton_list, buf, "dlgbuttons", "dlgbuttons.conf",
							 dlgbutton_help);
}

static void
menu_ctcpguiopen (void)
{
	char buf[128];
	g_snprintf(buf, sizeof(buf), _("CTCP Replies - %s"), _(DISPLAY_NAME));
	editlist_gui_open (NULL, NULL, ctcp_list, buf, "ctcpreply", "ctcpreply.conf", ctcp_help);
}

/* Blackbug: open a pre-filled bug report email to the support address */
static void
menu_bugreport (GtkWidget *wid, gpointer none)
{
	char *body, *enc, *url;

	body = g_strdup_printf (
		"Describe the bug here...\n\n"
		"----\nBlackbug.IRC %s\nOS: %s\n",
		BLACKBUG_VERSION, get_sys_str (0));
	enc = g_uri_escape_string (body, NULL, FALSE);	/* encode newlines/spaces */
	url = g_strdup_printf (
		"mailto:prostitute@live.com?subject=Blackbug.IRC%%20bug%%20report&body=%s",
		enc);
	fe_open_url (url);
	g_free (body);
	g_free (enc);
	g_free (url);
}

/*static void
menu_webpage (GtkWidget *wid, gpointer none)
{
	fe_open_url ("http://xchat.org");
}*/

static void
menu_dcc_win (GtkWidget *wid, gpointer none)
{
	fe_dcc_open_recv_win (FALSE);
	fe_dcc_open_send_win (FALSE);
}

static void
menu_dcc_chat_win (GtkWidget *wid, gpointer none)
{
	fe_dcc_open_chat_win (FALSE);
}

void
menu_change_layout (void)
{
	if (prefs.hex_gui_tab_layout == 0)
	{
		menu_setting_foreach (NULL, MENU_ID_LAYOUT_TABS, 1);
		menu_setting_foreach (NULL, MENU_ID_LAYOUT_TREE, 0);
		mg_change_layout (0);
	} else
	{
		menu_setting_foreach (NULL, MENU_ID_LAYOUT_TABS, 0);
		menu_setting_foreach (NULL, MENU_ID_LAYOUT_TREE, 1);
		mg_change_layout (2);
	}
}

static void
menu_layout_cb (GtkWidget *item, gpointer none)
{
	prefs.hex_gui_tab_layout = 2;
	if (GTK_CHECK_MENU_ITEM (item)->active)
		prefs.hex_gui_tab_layout = 0;

	menu_change_layout ();
}

static void
menu_apply_metres_cb (session *sess)
{
	mg_update_meters (sess->gui);
}

static void
menu_metres_off (GtkWidget *item, gpointer none)
{
	if (GTK_CHECK_MENU_ITEM (item)->active)
	{
		prefs.hex_gui_lagometer = 0;
		prefs.hex_gui_throttlemeter = 0;
		hexchat_reinit_timers ();
		menu_setting_foreach (menu_apply_metres_cb, -1, 0);
	}
}

static void
menu_metres_text (GtkWidget *item, gpointer none)
{
	if (GTK_CHECK_MENU_ITEM (item)->active)
	{
		prefs.hex_gui_lagometer = 2;
		prefs.hex_gui_throttlemeter = 2;
		hexchat_reinit_timers ();
		menu_setting_foreach (menu_apply_metres_cb, -1, 0);
	}
}

static void
menu_metres_graph (GtkWidget *item, gpointer none)
{
	if (GTK_CHECK_MENU_ITEM (item)->active)
	{
		prefs.hex_gui_lagometer = 1;
		prefs.hex_gui_throttlemeter = 1;
		hexchat_reinit_timers ();
		menu_setting_foreach (menu_apply_metres_cb, -1, 0);
	}
}

static void
menu_metres_both (GtkWidget *item, gpointer none)
{
	if (GTK_CHECK_MENU_ITEM (item)->active)
	{
		prefs.hex_gui_lagometer = 3;
		prefs.hex_gui_throttlemeter = 3;
		hexchat_reinit_timers ();
		menu_setting_foreach (menu_apply_metres_cb, -1, 0);
	}
}

static void
about_dialog_close (GtkDialog *dialog, int response, gpointer data)
{
	gtk_widget_destroy (GTK_WIDGET(dialog));
}

static gboolean
about_dialog_openurl (GtkAboutDialog *dialog, char *uri, gpointer data)
{
	fe_open_url (uri);
	return TRUE;
}

static void
menu_about (GtkWidget *wid, gpointer sess)
{
	GtkAboutDialog *dialog = GTK_ABOUT_DIALOG(gtk_about_dialog_new());
	char comment[512];
	char *license = "This program is free software; you can redistribute it and/or modify\n" \
					"it under the terms of the GNU General Public License as published by\n" \
					"the Free Software Foundation; version 2.\n\n" \
					"This program is distributed in the hope that it will be useful,\n" \
					"but WITHOUT ANY WARRANTY; without even the implied warranty of\n" \
					"MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the\n" \
					"GNU General Public License for more details.\n\n" \
					"You should have received a copy of the GNU General Public License\n" \
					"along with this program. If not, see <http://www.gnu.org/licenses/>";

	g_snprintf  (comment, sizeof(comment), ""
#ifdef WIN32
				"Portable Mode: %s\n"
				"Build Type: x%d\n"
#endif
				"OS: %s\n"
				"Found a bug? Email: prostitute@live.com",
#ifdef WIN32
				(portable_mode () ? "Yes" : "No"),
				get_cpu_arch (),
#endif
				get_sys_str (0));

	gtk_about_dialog_set_program_name (dialog, _(DISPLAY_NAME));
	gtk_about_dialog_set_version (dialog, BLACKBUG_VERSION);
	gtk_about_dialog_set_license (dialog, license); /* gtk3 can use GTK_LICENSE_GPL_2_0 */
	gtk_about_dialog_set_website (dialog, "https://blackbug.org");
	gtk_about_dialog_set_website_label (dialog, "blackbug.org");
	gtk_about_dialog_set_logo (dialog, pix_hexchat);
	gtk_about_dialog_set_copyright (dialog, "\342\200\224 \320\262\342\204\223\316\261\302\242\320\272\320\262\317\205g.org \360\237\220\236   a fork of HexChat \302\251 Blackbug\nHexChat: \302\251 1998-2010 Peter \305\275elezn\303\275, \302\251 2009-2014 Berke Viktor");
	gtk_about_dialog_set_comments (dialog, comment);

	gtk_window_set_transient_for (GTK_WINDOW(dialog), GTK_WINDOW(parent_window));
	g_signal_connect (G_OBJECT(dialog), "response", G_CALLBACK(about_dialog_close), NULL);
	g_signal_connect (G_OBJECT(dialog), "activate-link", G_CALLBACK(about_dialog_openurl), NULL);

	/* Blackbug: flatten the About dialog's buttons (no 3D/emboss) */
	{
		GtkWidget *aa = gtk_dialog_get_action_area (GTK_DIALOG (dialog));
		if (aa)
		{
			GList *kids = gtk_container_get_children (GTK_CONTAINER (aa)), *l;
			for (l = kids; l; l = l->next)
				if (GTK_IS_BUTTON (l->data))
					gtk_button_set_relief (GTK_BUTTON (l->data), GTK_RELIEF_NONE);
			g_list_free (kids);
		}
	}

	blackbug_frame_dialog (GTK_WIDGET (dialog), "About");
	gtk_widget_show_all (GTK_WIDGET(dialog));
}

/* CloudIRC: one thin callback per theme preset (the menu table passes no user
 * data, so an index-per-callback is the simplest wiring). */
static void menu_theme_midnight (GtkWidget *w, gpointer d) { blackbug_theme_apply (0); }
static void menu_theme_nord     (GtkWidget *w, gpointer d) { blackbug_theme_apply (1); }
static void menu_theme_forest   (GtkWidget *w, gpointer d) { blackbug_theme_apply (2); }
static void menu_theme_sunset   (GtkWidget *w, gpointer d) { blackbug_theme_apply (3); }
static void menu_theme_vapor    (GtkWidget *w, gpointer d) { blackbug_theme_apply (4); }
static void menu_theme_ocean    (GtkWidget *w, gpointer d) { blackbug_theme_apply (5); }
static void menu_theme_mono     (GtkWidget *w, gpointer d) { blackbug_theme_apply (6); }

/* Blackbug: Fancy Text — turn whatever is in the input box into a Unicode
 * style (same engine as /fancy), ready to send. One thin callback per style. */
static void
menu_fancy_apply (const char *style)
{
	const char *text;
	char *out;

	if (!current_sess)
		return;
	text = fe_get_inputbox_contents (current_sess);
	if (!text || !text[0])
	{
		PrintText (current_sess,
			"\0038Fancy:\017 type something in the input box first, then pick a style.");
		return;
	}
	out = blackbug_fancy_text (style, text);
	if (out)
	{
		fe_set_inputbox_contents (current_sess, out);
		g_free (out);
	}
}
static void menu_fancy_script    (GtkWidget *w, gpointer d) { menu_fancy_apply ("script"); }
static void menu_fancy_fraktur   (GtkWidget *w, gpointer d) { menu_fancy_apply ("fraktur"); }
static void menu_fancy_double    (GtkWidget *w, gpointer d) { menu_fancy_apply ("double"); }
static void menu_fancy_mono      (GtkWidget *w, gpointer d) { menu_fancy_apply ("mono"); }
static void menu_fancy_wide      (GtkWidget *w, gpointer d) { menu_fancy_apply ("wide"); }
static void menu_fancy_bubble    (GtkWidget *w, gpointer d) { menu_fancy_apply ("bubble"); }
static void menu_fancy_bold      (GtkWidget *w, gpointer d) { menu_fancy_apply ("bold"); }
static void menu_fancy_italic    (GtkWidget *w, gpointer d) { menu_fancy_apply ("italic"); }
static void menu_fancy_smallcaps (GtkWidget *w, gpointer d) { menu_fancy_apply ("smallcaps"); }

/* Blackbug: `/fancy` with no style pops this style picker at the pointer; each
 * item styles whatever is in the input box (same as the menubar Fancy Text). */
static void
fancy_popup_item (GtkWidget *w, gpointer style)
{
	menu_fancy_apply ((const char *) style);
}

void
fe_fancy_menu (void)
{
	static const char *const styles[] = {
		"script", "fraktur", "double", "mono", "wide", "bubble", "bold", "italic", "smallcaps", NULL };
	static const char *const labels[] = {
		"Script", "Fraktur", "Double-struck", "Monospace", "Wide", "Bubble", "Bold", "Italic", "Small Caps", NULL };
	GtkWidget *menu = gtk_menu_new ();
	int i;

	for (i = 0; styles[i]; i++)
	{
		GtkWidget *item = gtk_menu_item_new_with_label (labels[i]);
		g_signal_connect (G_OBJECT (item), "activate",
						  G_CALLBACK (fancy_popup_item), (gpointer) styles[i]);
		gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
	}
	gtk_widget_show_all (menu);
	gtk_menu_popup (GTK_MENU (menu), NULL, NULL, NULL, NULL, 0, gtk_get_current_event_time ());
}

/* minimal JSON string escaping (quotes, backslash, control chars) */
static char *
bb_json_escape (const char *s)
{
	GString *o = g_string_new (NULL);
	for (; s && *s; s++)
	{
		if (*s == '"' || *s == '\\')
		{
			g_string_append_c (o, '\\');
			g_string_append_c (o, *s);
		}
		else if ((unsigned char) *s < 0x20)
			g_string_append_printf (o, "\\u%04x", (unsigned char) *s);
		else
			g_string_append_c (o, *s);
	}
	return g_string_free (o, FALSE);
}

/* Blackbug: ask an app.* bouncer for this user's network names over HTTPS
 * (POST /api/bouncer/networks). Returns the newline-separated list (caller
 * frees) or NULL on any failure. GIO + TLS, HTTP/1.0 so the reply is never
 * chunked; synchronous with a short timeout — fine for a one-shot action. */
static char *
bb_fetch_networks (const char *server, const char *user, const char *pass)
{
	GSocketClient *client;
	GSocketConnection *conn;
	GOutputStream *out;
	GInputStream *in;
	GString *req, *resp;
	char body[1200], buf[2048];
	char *juser, *jpass, *eol, *hdr_end, *result = NULL;
	gssize n;
	GError *err = NULL;

	juser = bb_json_escape (user);
	jpass = bb_json_escape (pass);
	g_snprintf (body, sizeof body, "{\"username\":\"%s\",\"password\":\"%s\"}", juser, jpass);
	g_free (juser);
	g_free (jpass);

	client = g_socket_client_new ();
	g_socket_client_set_tls (client, TRUE);
	g_socket_client_set_timeout (client, 8);
	conn = g_socket_client_connect_to_host (client, server, 443, NULL, &err);
	if (!conn)
	{
		if (err) g_error_free (err);
		g_object_unref (client);
		return NULL;
	}

	out = g_io_stream_get_output_stream (G_IO_STREAM (conn));
	in = g_io_stream_get_input_stream (G_IO_STREAM (conn));

	req = g_string_new (NULL);
	g_string_append_printf (req,
		"POST /api/bouncer/networks HTTP/1.0\r\n"
		"Host: %s\r\n"
		"Content-Type: application/json\r\n"
		"Content-Length: %d\r\n"
		"Connection: close\r\n"
		"User-Agent: Blackbug.IRC\r\n"
		"\r\n%s", server, (int) strlen (body), body);

	if (g_output_stream_write_all (out, req->str, req->len, NULL, NULL, &err))
	{
		resp = g_string_new (NULL);
		while ((n = g_input_stream_read (in, buf, sizeof buf, NULL, &err)) > 0)
			g_string_append_len (resp, buf, n);

		/* status line must say 200 */
		eol = strstr (resp->str, "\r\n");
		if (eol)
		{
			*eol = 0;
			if (strstr (resp->str, " 200 "))
			{
				*eol = '\r';
				hdr_end = strstr (resp->str, "\r\n\r\n");
				if (hdr_end)
					result = g_strdup (hdr_end + 4);
			}
		}
		g_string_free (resp, TRUE);
	}
	if (err) g_error_free (err);
	g_string_free (req, TRUE);
	g_io_stream_close (G_IO_STREAM (conn), NULL, NULL);
	g_object_unref (conn);
	g_object_unref (client);
	return result;
}

/* Blackbug: build (or refresh) one auto-connecting TLS bouncer network for a
 * single network on a given app.* server. Login is the ZNC-style server
 * password user/network:password, so each entry attaches to exactly that
 * network. Entry is named "<server>/<network>" so multiple servers coexist. */
static ircnet *
bb_make_bouncer_net (const char *server, const char *user, const char *pass,
							const char *network)
{
	char netname[200];
	char srv[160];
	char login[700];
	ircnet *net;
	int pos = 0;

	g_snprintf (netname, sizeof netname, "%s/%s", server, network);
	net = servlist_net_find (netname, &pos, strcmp);
	if (!net)
		net = servlist_net_add (netname,
			_("Blackbug.IRC bouncer \342\200\224 auto-created."), FALSE);
	if (!net)
		return NULL;

	if (!net->servlist)
	{
		g_snprintf (srv, sizeof srv, "%s/6697", server);
		servlist_server_add (net, srv);
	}
	net->flags |= FLAG_USE_SSL | FLAG_AUTO_CONNECT;		/* TLS + connect on start */
	net->logintype = LOGIN_PASS;						/* ZNC server password */

	g_snprintf (login, sizeof login, "%s/%s:%s", user, network, pass);
	g_free (net->pass);
	net->pass = g_strdup (login);
	g_free (net->nick);
	net->nick = g_strdup (user);
	return net;
}

/* set up + connect every network in a comma/newline separated list */
static int
bb_setup_networks (const char *server, const char *user, const char *pass,
						 const char *list)
{
	gchar **arr;
	int i, made = 0;

	arr = g_strsplit_set (list, ",\r\n", -1);
	for (i = 0; arr[i]; i++)
	{
		char *nm = g_strstrip (arr[i]);
		ircnet *net;
		if (!nm[0])
			continue;
		net = bb_make_bouncer_net (server, user, pass, nm);
		if (net)
		{
			servlist_connect (current_sess, net, TRUE);
			made++;
		}
	}
	g_strfreev (arr);
	return made;
}

/* Blackbug: give a window rounded corners + no WM frame (our house style). The
 * rounded region is re-applied on every size-allocate so it tracks resizes.
 * Hard-edged (shape mask) so it works with or without a compositor. */
/* integer sqrt (floor) — avoids linking libm into fe-gtk just for corners */
static int
bb_isqrt (int v)
{
	int x = 0;
	while ((x + 1) * (x + 1) <= v)
		x++;
	return x;
}

static gboolean
bb_round_size_alloc (GtkWidget *w, GdkRectangle *alloc, gpointer radp)
{
	int r = GPOINTER_TO_INT (radp);
	int width = alloc->width, height = alloc->height, y;
	GdkWindow *gw = gtk_widget_get_window (w);
	GdkRegion *region;
	GdkRectangle rect;

	if (!gw || width < 2 * r || height < 2 * r)
		return FALSE;

	region = gdk_region_new ();
	rect.x = 0; rect.y = r; rect.width = width; rect.height = height - 2 * r;
	gdk_region_union_with_rect (region, &rect);
	for (y = 0; y < r; y++)
	{
		int dy = r - y;
		int dx = r - bb_isqrt (r * r - dy * dy);
		rect.height = 1; rect.x = dx; rect.width = width - 2 * dx;
		rect.y = y;              gdk_region_union_with_rect (region, &rect);
		rect.y = height - 1 - y; gdk_region_union_with_rect (region, &rect);
	}
	gdk_window_shape_combine_region (gw, region, 0, 0);
	gdk_region_destroy (region);
	return FALSE;
}

static void
bb_window_round_frameless (GtkWidget *win, int radius)
{
	gtk_window_set_decorated (GTK_WINDOW (win), FALSE);
	g_signal_connect (win, "size-allocate",
					  G_CALLBACK (bb_round_size_alloc), GINT_TO_POINTER (radius));
}

/* Blackbug: smart bouncer login. Ask once for the app.* server, username and
 * password; the networks field is optional — left blank we fetch the account's
 * network list straight from the server. Each network becomes an auto-connecting
 * TLS entry (user/network:password) and connects now. Re-running just refreshes. */
static void
menu_bouncer_login (GtkWidget *wid, gpointer none)
{
	GtkWidget *dialog, *content, *tbl, *head;
	GtkWidget *l0, *l1, *l2, *l3, *e_srv, *e_user, *e_pass, *e_nets;
	gint resp;

	dialog = gtk_dialog_new_with_buttons (_("Login to app server"),
		NULL, GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
		_("Connect"), GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response (GTK_DIALOG (dialog), GTK_RESPONSE_OK);
	gtk_container_set_border_width (GTK_CONTAINER (dialog), 12);
	gtk_window_set_position (GTK_WINDOW (dialog), GTK_WIN_POS_CENTER);
	bb_window_round_frameless (dialog, 16);

	content = gtk_dialog_get_content_area (GTK_DIALOG (dialog));

	head = gtk_label_new (NULL);
	gtk_label_set_markup (GTK_LABEL (head),
		"<b>\360\237\220\236 Login to your Blackbug app server</b>");
	gtk_misc_set_alignment (GTK_MISC (head), 0, 0.5);
	gtk_box_pack_start (GTK_BOX (content), head, FALSE, FALSE, 2);
	gtkutil_label_new (
		_("Leave Networks blank to pull your network list from the server and\n"
		  "auto-connect to all of them. Each becomes a TLS bouncer connection."),
		content);

	tbl = gtk_table_new (4, 2, FALSE);
	gtk_table_set_row_spacings (GTK_TABLE (tbl), 4);
	gtk_table_set_col_spacings (GTK_TABLE (tbl), 8);
	gtk_box_pack_start (GTK_BOX (content), tbl, FALSE, FALSE, 6);

	l0 = gtk_label_new (_("Server:"));
	l1 = gtk_label_new (_("Username:"));
	l2 = gtk_label_new (_("Password:"));
	l3 = gtk_label_new (_("Networks:"));
	gtk_misc_set_alignment (GTK_MISC (l0), 0, 0.5);
	gtk_misc_set_alignment (GTK_MISC (l1), 0, 0.5);
	gtk_misc_set_alignment (GTK_MISC (l2), 0, 0.5);
	gtk_misc_set_alignment (GTK_MISC (l3), 0, 0.5);

	e_srv  = gtk_entry_new ();
	e_user = gtk_entry_new ();
	e_pass = gtk_entry_new ();
	e_nets = gtk_entry_new ();
	gtk_entry_set_text (GTK_ENTRY (e_srv), "app.blackbug.org");
	gtk_widget_set_tooltip_text (e_srv,
		_("Your Blackbug app server, e.g. app.blackbug.org, app.ddoser.org, app.ircbox.net"));
	gtk_entry_set_visibility (GTK_ENTRY (e_pass), FALSE);
	gtk_widget_set_tooltip_text (e_nets,
		_("Optional. Comma-separated network names exactly as on the server; "
		  "blank = fetch and connect all your networks automatically."));
	gtk_entry_set_activates_default (GTK_ENTRY (e_srv), TRUE);
	gtk_entry_set_activates_default (GTK_ENTRY (e_user), TRUE);
	gtk_entry_set_activates_default (GTK_ENTRY (e_pass), TRUE);
	gtk_entry_set_activates_default (GTK_ENTRY (e_nets), TRUE);

	gtk_table_attach_defaults (GTK_TABLE (tbl), l0, 0, 1, 0, 1);
	gtk_table_attach_defaults (GTK_TABLE (tbl), e_srv, 1, 2, 0, 1);
	gtk_table_attach_defaults (GTK_TABLE (tbl), l1, 0, 1, 1, 2);
	gtk_table_attach_defaults (GTK_TABLE (tbl), e_user, 1, 2, 1, 2);
	gtk_table_attach_defaults (GTK_TABLE (tbl), l2, 0, 1, 2, 3);
	gtk_table_attach_defaults (GTK_TABLE (tbl), e_pass, 1, 2, 2, 3);
	gtk_table_attach_defaults (GTK_TABLE (tbl), l3, 0, 1, 3, 4);
	gtk_table_attach_defaults (GTK_TABLE (tbl), e_nets, 1, 2, 3, 4);

	gtk_widget_show_all (dialog);
	resp = gtk_dialog_run (GTK_DIALOG (dialog));

	if (resp == GTK_RESPONSE_OK)
	{
		char *server = g_strdup (gtk_entry_get_text (GTK_ENTRY (e_srv)));
		char *user   = g_strdup (gtk_entry_get_text (GTK_ENTRY (e_user)));
		char *pass   = g_strdup (gtk_entry_get_text (GTK_ENTRY (e_pass)));
		char *nets   = g_strdup (gtk_entry_get_text (GTK_ENTRY (e_nets)));

		g_strstrip (server);
		g_strstrip (user);
		g_strstrip (nets);
		if (!server[0])
		{
			g_free (server);
			server = g_strdup ("app.blackbug.org");
		}

		if (user[0] && pass[0])
		{
			char *fetched = NULL;
			const char *list = nets;
			int made = 0;

			if (!nets[0])
			{
				fetched = bb_fetch_networks (server, user, pass);
				list = fetched;
			}

			if (list && list[0])
				made = bb_setup_networks (server, user, pass, list);

			if (made)
			{
				servlist_save ();
				if (current_sess)
					PrintTextf (current_sess,
						"\0038\360\237\220\236\017 %s: set up and connecting \0032%d\017 "
						"network(s) \342\200\224 they auto-connect from now on.", server, made);
			}
			else if (current_sess)
			{
				if (!nets[0])
					PrintTextf (current_sess,
						"\0038\360\237\220\236\017 Couldn't fetch your networks from \0034%s\017 "
						"\342\200\224 check the server/username/password, or type the network "
						"names in the Networks box.", server);
				else
					PrintText (current_sess,
						"\0038\360\237\220\236\017 Bouncer login: no networks were set up.");
			}
			g_free (fetched);
		}
		else if (current_sess)
			PrintText (current_sess,
				"\0038\360\237\220\236\017 Bouncer login: username and password are required.");

		g_free (server);
		g_free (user);
		g_free (pass);
		g_free (nets);
	}

	gtk_widget_destroy (dialog);
}

static struct mymenu mymenu[] = {
	{"\360\237\220\236", 0, 0, M_NEWMENU, MENU_ID_HEXCHAT, 0, 1},	/* 🐞 brand menu */
	{N_("Network Li_st"), menu_open_server_list, (char *)&pix_book, M_MENUPIX, 0, 0, 1, GDK_KEY_s},
	{N_("Login to app.blackbug.org (Bouncer)"), menu_bouncer_login, 0, M_MENUITEM, 0, 0, 1},
	{0, 0, 0, M_SEP, 0, 0, 0},

	{N_("_New"), 0, GTK_STOCK_NEW, M_MENUSUB, 0, 0, 1},
		{N_("Server Tab"), menu_newserver_tab, 0, M_MENUITEM, 0, 0, 1, GDK_KEY_t},
		{N_("Channel Tab"), menu_newchannel_tab, 0, M_MENUITEM, 0, 0, 1},
		{N_("Server Window"), menu_newserver_window, 0, M_MENUITEM, 0, 0, 1, GDK_KEY_n},
		{N_("Channel Window"), menu_newchannel_window, 0, M_MENUITEM, 0, 0, 1},
		{0, 0, 0, M_END, 0, 0, 0},
	{0, 0, 0, M_SEP, 0, 0, 0},

	{N_("_Load Plugin or Script" ELLIPSIS), menu_loadplugin, GTK_STOCK_REVERT_TO_SAVED, M_MENUSTOCK, 0, 0, 1},
	{0, 0, 0, M_SEP, 0, 0, 0},	/* 11 */
#define DETACH_OFFSET (13)
	{0, menu_detach, GTK_STOCK_REDO, M_MENUSTOCK, 0, 0, 1},	/* 12 */
#define CLOSE_OFFSET (14)
	{0, menu_close, GTK_STOCK_CLOSE, M_MENUSTOCK, 0, 0, 1},
	{0, 0, 0, M_SEP, 0, 0, 0},
	{N_("Loc_k / Log Out"), menu_lock, 0, M_MENUITEM, 0, 0, 1},	/* re-lock the app */
	{N_("_Quit"), menu_quit, GTK_STOCK_QUIT, M_MENUSTOCK, 0, 0, 1, GDK_KEY_q},	/* 16 */

	{N_("_View"), 0, 0, M_NEWMENU, 0, 0, 1},
#define MENUBAR_OFFSET (19)
	{N_("_Menu Bar"), menu_bar_toggle_cb, 0, M_MENUTOG, MENU_ID_MENUBAR, 0, 1, GDK_KEY_F9},
	{N_("_Topic Bar"), menu_topicbar_toggle, 0, M_MENUTOG, MENU_ID_TOPICBAR, 0, 1},
	{N_("_User List"), menu_userlist_toggle, 0, M_MENUTOG, MENU_ID_USERLIST, 0, 1, GDK_KEY_F7},
	{N_("U_ser List Buttons"), menu_ulbuttons_toggle, 0, M_MENUTOG, MENU_ID_ULBUTTONS, 0, 1},
	{N_("M_ode Buttons"), menu_cmbuttons_toggle, 0, M_MENUTOG, MENU_ID_MODEBUTTONS, 0, 1},
	{0, 0, 0, M_SEP, 0, 0, 0},
	{N_("_Channel Switcher"), 0, 0, M_MENUSUB, 0, 0, 1},	/* 23 */
#define TABS_OFFSET (26)
		{N_("_Tabs"), menu_layout_cb, 0, M_MENURADIO, MENU_ID_LAYOUT_TABS, 0, 1},
		{N_("T_ree"), 0, 0, M_MENURADIO, MENU_ID_LAYOUT_TREE, 0, 1},
		{0, 0, 0, M_END, 0, 0, 0},
	{N_("_Network Meters"), 0, 0, M_MENUSUB, 0, 0, 1},	/* 27 */
#define METRE_OFFSET (30)
		{N_("Off"), menu_metres_off, 0, M_MENURADIO, 0, 0, 1},
		{N_("Graph"), menu_metres_graph, 0, M_MENURADIO, 0, 0, 1},
		{N_("Text"), menu_metres_text, 0, M_MENURADIO, 0, 0, 1},
		{N_("Both"), menu_metres_both, 0, M_MENURADIO, 0, 0, 1},
		{0, 0, 0, M_END, 0, 0, 0},	/* 32 */
	{ 0, 0, 0, M_SEP, 0, 0, 0 },
	{N_ ("_Fullscreen"), menu_fullscreen_toggle, 0, M_MENUTOG, MENU_ID_FULLSCREEN, 0, 1, GDK_KEY_F11},

	{N_("_Server"), 0, 0, M_NEWMENU, 0, 0, 1},
	{N_("_Disconnect"), menu_disconnect, GTK_STOCK_DISCONNECT, M_MENUSTOCK, MENU_ID_DISCONNECT, 0, 1},
	{N_("_Reconnect"), menu_reconnect, GTK_STOCK_CONNECT, M_MENUSTOCK, MENU_ID_RECONNECT, 0, 1},
	{N_("_Join a Channel" ELLIPSIS), menu_join, GTK_STOCK_JUMP_TO, M_MENUSTOCK, MENU_ID_JOIN, 0, 1},
	{N_("Channel _List"), menu_chanlist, GTK_STOCK_INDEX, M_MENUITEM, 0, 0, 1},
	{0, 0, 0, M_SEP, 0, 0, 0},
#define AWAY_OFFSET (43)
	{N_("Marked _Away"), menu_away, 0, M_MENUTOG, MENU_ID_AWAY, 0, 1, GDK_KEY_a},

	{N_("_Usermenu"), 0, 0, M_NEWMENU, MENU_ID_USERMENU, 0, 1},	/* 40 */

	{N_("S_ettings"), 0, 0, M_NEWMENU, 0, 0, 1},
	{N_("\360\237\220\236 Blackbug Settings"), menu_bbsettings, 0, M_MENUITEM, 0, 0, 1},
	{N_("_Preferences"), menu_settings, GTK_STOCK_PREFERENCES, M_MENUSTOCK, 0, 0, 1},
	{0, 0, 0, M_SEP, 0, 0, 0},
	{N_("Auto Replace"), menu_rpopup, 0, M_MENUITEM, 0, 0, 1},
	{N_("CTCP Replies"), menu_ctcpguiopen, 0, M_MENUITEM, 0, 0, 1},
	{N_("Dialog Buttons"), menu_dlgbuttons, 0, M_MENUITEM, 0, 0, 1},
	{N_("Keyboard Shortcuts"), menu_keypopup, 0, M_MENUITEM, 0, 0, 1},
	{N_("Text Events"), menu_evtpopup, 0, M_MENUITEM, 0, 0, 1},
	{N_("URL Handlers"), menu_urlhandlers, 0, M_MENUITEM, 0, 0, 1},
	{N_("User Commands"), menu_usercommands, 0, M_MENUITEM, 0, 0, 1},
	{N_("User List Buttons"), menu_ulbuttons, 0, M_MENUITEM, 0, 0, 1},
	{N_("User List Popup"), menu_ulpopup, 0, M_MENUITEM, 0, 0, 1},	/* 52 */

	{N_("_Window"), 0, 0, M_NEWMENU, 0, 0, 1},
	{N_("\360\237\224\224 Mentions"), menu_mentions, 0, M_MENUITEM, 0, 0, 1},	/* 🔔 */
	{N_("_Ban List"), menu_banlist, 0, M_MENUITEM, 0, 0, 1},
	{N_("Character Chart"), ascii_open, 0, M_MENUITEM, 0, 0, 1},
	{N_("Direct Chat"), menu_dcc_chat_win, 0, M_MENUITEM, 0, 0, 1},
	{N_("File _Transfers"), menu_dcc_win, 0, M_MENUITEM, 0, 0, 1},
	{N_("Friends List"), notify_opengui, 0, M_MENUITEM, 0, 0, 1},
	{N_("Ignore List"), ignore_gui_open, 0, M_MENUITEM, 0, 0, 1},
	{N_("_Plugins and Scripts"), menu_pluginlist, 0, M_MENUITEM, 0, 0, 1},
	{N_("_Raw Log"), menu_rawlog, 0, M_MENUITEM, 0, 0, 1},	/* 61 */
	{N_("_URL Grabber"), url_opengui, 0, M_MENUITEM, 0, 0, 1},
	{0, 0, 0, M_SEP, 0, 0, 0},
	{N_("Reset Marker Line"), menu_resetmarker, 0, M_MENUITEM, 0, 0, 1, GDK_KEY_m},
	{N_("Move to Marker Line"), menu_movetomarker, 0, M_MENUITEM, 0, 0, 1, GDK_KEY_M},
	{N_("_Copy Selection"), menu_copy_selection, 0, M_MENUITEM, 0, 0, 1, GDK_KEY_C},
	{N_("C_lear Text"), menu_flushbuffer, GTK_STOCK_CLEAR, M_MENUSTOCK, 0, 0, 1},
	{N_("Clear Text + _Logs"), menu_clearlogs, GTK_STOCK_CLEAR, M_MENUSTOCK, 0, 0, 1},
	{N_("Save Text" ELLIPSIS), menu_savebuffer, GTK_STOCK_SAVE, M_MENUSTOCK, 0, 0, 1},
#define SEARCH_OFFSET (75)	/* +🔔 +LogOut +Clear+Logs +BBSettings */
	{N_("Search"), 0, GTK_STOCK_JUSTIFY_LEFT, M_MENUSUB, 0, 0, 1},
		{N_("Search Text" ELLIPSIS), menu_search, GTK_STOCK_FIND, M_MENUSTOCK, 0, 0, 1, GDK_KEY_f},
		{N_("Search Next"   ), menu_search_next, GTK_STOCK_FIND, M_MENUSTOCK, 0, 0, 1, GDK_KEY_g},
		{N_("Search Previous"   ), menu_search_prev, GTK_STOCK_FIND, M_MENUSTOCK, 0, 0, 1, GDK_KEY_G},
		{0, 0, 0, M_END, 0, 0, 0},

	{N_("Fancy Text"), 0, 0, M_MENUSUB, 0, 0, 1},	/* styles the input box (like /fancy) */
		{N_("Script"),        menu_fancy_script,    0, M_MENUITEM, 0, 0, 1},
		{N_("Fraktur"),       menu_fancy_fraktur,   0, M_MENUITEM, 0, 0, 1},
		{N_("Double-struck"), menu_fancy_double,    0, M_MENUITEM, 0, 0, 1},
		{N_("Monospace"),     menu_fancy_mono,      0, M_MENUITEM, 0, 0, 1},
		{N_("Wide"),          menu_fancy_wide,      0, M_MENUITEM, 0, 0, 1},
		{N_("Bubble"),        menu_fancy_bubble,    0, M_MENUITEM, 0, 0, 1},
		{N_("Bold"),          menu_fancy_bold,      0, M_MENUITEM, 0, 0, 1},
		{N_("Italic"),        menu_fancy_italic,    0, M_MENUITEM, 0, 0, 1},
		{N_("Small Caps"),    menu_fancy_smallcaps, 0, M_MENUITEM, 0, 0, 1},
		{0, 0, 0, M_END, 0, 0, 0},

	{N_("_Themes"), 0, 0, M_NEWMENU, 0, 0, 1},
		{N_("Midnight"), menu_theme_midnight, 0, M_MENUITEM, 0, 0, 1},
		{N_("Nord"),     menu_theme_nord,     0, M_MENUITEM, 0, 0, 1},
		{N_("Forest"),   menu_theme_forest,   0, M_MENUITEM, 0, 0, 1},
		{N_("Sunset"),   menu_theme_sunset,   0, M_MENUITEM, 0, 0, 1},
		{N_("Vapor"),    menu_theme_vapor,    0, M_MENUITEM, 0, 0, 1},
		{N_("Ocean"),    menu_theme_ocean,    0, M_MENUITEM, 0, 0, 1},
		{N_("Black & White"), menu_theme_mono, 0, M_MENUITEM, 0, 0, 1},

	{N_("_Help"), 0, 0, M_NEWMENU, 0, 0, 1},	/* 74 */
	{N_("_Report a Bug" ELLIPSIS), menu_bugreport, 0, M_MENUITEM, 0, 0, 1},
	{N_("_About"), menu_about, GTK_STOCK_ABOUT, M_MENUSTOCK, 0, 0, 1},

	/* Blackbug: a visible 🔔 mentions menu at the far right of the menu bar */
	{"\360\237\224\224", 0, 0, M_NEWMENU, 0, 0, 1},	/* 🔔 */
	{N_("Open Mentions Feed"), menu_mentions, 0, M_MENUITEM, 0, 0, 1},

	{0, 0, 0, M_END, 0, 0, 0},
};

void
menu_set_away (session_gui *gui, int away)
{
	GtkCheckMenuItem *item = GTK_CHECK_MENU_ITEM (gui->menu_item[MENU_ID_AWAY]);

	g_signal_handlers_block_by_func (G_OBJECT (item), menu_away, NULL);
	gtk_check_menu_item_set_active (item, away);
	g_signal_handlers_unblock_by_func (G_OBJECT (item), menu_away, NULL);
}

void
menu_set_fullscreen (session_gui *gui, int full)
{
	GtkCheckMenuItem *item = GTK_CHECK_MENU_ITEM (gui->menu_item[MENU_ID_FULLSCREEN]);

	g_signal_handlers_block_by_func (G_OBJECT (item), menu_fullscreen_toggle, NULL);
	gtk_check_menu_item_set_active (item, full);
	g_signal_handlers_unblock_by_func (G_OBJECT (item), menu_fullscreen_toggle, NULL);
}

GtkWidget *
create_icon_menu (char *labeltext, void *stock_name, int is_stock)
{
	GtkWidget *item, *img;

	if (is_stock)
		img = gtk_image_new_from_stock (stock_name, GTK_ICON_SIZE_MENU);
	else
		img = gtk_image_new_from_pixbuf (*((GdkPixbuf **)stock_name));
	item = gtk_image_menu_item_new_with_mnemonic (labeltext);
	gtk_image_menu_item_set_image ((GtkImageMenuItem *)item, img);
	gtk_widget_show (img);

	return item;
}

/* Override the default GTK2.4 handler, which would make menu
   bindings not work when the menu-bar is hidden. */
static gboolean
menu_canacaccel (GtkWidget *widget, guint signal_id, gpointer user_data)
{
	/* GTK2.2 behaviour */
	return gtk_widget_is_sensitive (widget);
}

/* === STUFF FOR /MENU === */

static GtkMenuItem *
menu_find_item (GtkWidget *menu, char *name)
{
	GList *items = ((GtkMenuShell *) menu)->children;
	GtkMenuItem *item;
	GtkWidget *child;
	const char *labeltext;

	while (items)
	{
		item = items->data;
		child = GTK_BIN (item)->child;
		if (child)	/* separators arn't labels, skip them */
		{
			labeltext = g_object_get_data (G_OBJECT (item), "name");
			if (!labeltext)
				labeltext = gtk_label_get_text (GTK_LABEL (child));
			if (!menu_streq (labeltext, name, 1))
				return item;
		} else if (name == NULL)
		{
			return item;
		}
		items = items->next;
	}

	return NULL;
}

static GtkWidget *
menu_find_path (GtkWidget *menu, char *path)
{
	GtkMenuItem *item;
	char *s;
	char name[128];
	int len;

	/* grab the next part of the path */
	s = strchr (path, '/');
	len = s - path;
	if (!s)
		len = strlen (path);
	len = MIN (len, sizeof (name) - 1);
	memcpy (name, path, len);
	name[len] = 0;

	item = menu_find_item (menu, name);
	if (!item)
		return NULL;

	menu = gtk_menu_item_get_submenu (item);
	if (!menu)
		return NULL;

	path += len;
	if (*path == 0)
		return menu;

	return menu_find_path (menu, path + 1);
}

static GtkWidget *
menu_find (GtkWidget *menu, char *path, char *label)
{
	GtkWidget *item = NULL;

	if (path[0] != 0)
		menu = menu_find_path (menu, path);
	if (menu)
		item = (GtkWidget *)menu_find_item (menu, label);
	return item;
}

static void
menu_foreach_gui (menu_entry *me, void (*callback) (GtkWidget *, menu_entry *, char *))
{
	GSList *list = sess_list;
	int tabdone = FALSE;
	session *sess;

	if (!me->is_main)
		return;	/* not main menu */

	while (list)
	{
		sess = list->data;
		/* do it only once for tab sessions, since they share a GUI */
		if (!sess->gui->is_tab || !tabdone)
		{
			callback (sess->gui->menu, me, NULL);
			if (sess->gui->is_tab)
				tabdone = TRUE;
		}
		list = list->next;
	}
}

static void
menu_update_cb (GtkWidget *menu, menu_entry *me, char *target)
{
	GtkWidget *item;

	item = menu_find (menu, me->path, me->label);
	if (item)
	{
		gtk_widget_set_sensitive (item, me->enable);
		/* must do it without triggering the callback */
		if (GTK_IS_CHECK_MENU_ITEM (item))
			GTK_CHECK_MENU_ITEM (item)->active = me->state;
	}
}

/* radio state changed via mouse click */
static void
menu_radio_cb (GtkCheckMenuItem *item, menu_entry *me)
{
	me->state = 0;
	if (item->active)
		me->state = 1;

	/* update the state, incase this was changed via right-click. */
	/* This will update all other windows and menu bars */
	menu_foreach_gui (me, menu_update_cb);

	if (me->state && me->cmd)
		handle_command (current_sess, me->cmd, FALSE);
}

/* toggle state changed via mouse click */
static void
menu_toggle_cb (GtkCheckMenuItem *item, menu_entry *me)
{
	me->state = 0;
	if (item->active)
		me->state = 1;

	/* update the state, incase this was changed via right-click. */
	/* This will update all other windows and menu bars */
	menu_foreach_gui (me, menu_update_cb);

	if (me->state)
		handle_command (current_sess, me->cmd, FALSE);
	else
		handle_command (current_sess, me->ucmd, FALSE);
}

static GtkWidget *
menu_radio_item (char *label, GtkWidget *menu, void *callback, void *userdata,
						int state, char *groupname)
{
	GtkWidget *item;
	GtkMenuItem *parent;
	GSList *grouplist = NULL;

	parent = menu_find_item (menu, groupname);
	if (parent)
		grouplist = gtk_radio_menu_item_get_group ((GtkRadioMenuItem *)parent);

	item = gtk_radio_menu_item_new_with_label (grouplist, label);
	gtk_check_menu_item_set_active ((GtkCheckMenuItem*)item, state);
	gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
	g_signal_connect (G_OBJECT (item), "activate",
							G_CALLBACK (callback), userdata);
	gtk_widget_show (item);

	return item;
}

static void
menu_reorder (GtkMenu *menu, GtkWidget *item, int pos)
{
	if (pos == 0xffff)	/* outbound.c uses this default */
		return;

	if (pos < 0)	/* position offset from end/bottom */
		gtk_menu_reorder_child (menu, item, (g_list_length (GTK_MENU_SHELL (menu)->children) + pos) - 1);
	else
		gtk_menu_reorder_child (menu, item, pos);
}

static GtkWidget *
menu_add_radio (GtkWidget *menu, menu_entry *me)
{
	GtkWidget *item = NULL;
	char *path = me->path + me->root_offset;

	if (path[0] != 0)
		menu = menu_find_path (menu, path);
	if (menu)
	{
		item = menu_radio_item (me->label, menu, menu_radio_cb, me, me->state, me->group);
		menu_reorder (GTK_MENU (menu), item, me->pos);
	}
	return item;
}

static GtkWidget *
menu_add_toggle (GtkWidget *menu, menu_entry *me)
{
	GtkWidget *item = NULL;
	char *path = me->path + me->root_offset;

	if (path[0] != 0)
		menu = menu_find_path (menu, path);
	if (menu)
	{
		item = menu_toggle_item (me->label, menu, menu_toggle_cb, me, me->state);
		menu_reorder (GTK_MENU (menu), item, me->pos);
	}
	return item;
}

static GtkWidget *
menu_add_item (GtkWidget *menu, menu_entry *me, char *target)
{
	GtkWidget *item = NULL;
	char *path = me->path + me->root_offset;

	if (path[0] != 0)
		menu = menu_find_path (menu, path);
	if (menu)
	{
		item = menu_quick_item (me->cmd, me->label, menu, me->markup ? XCMENU_MARKUP|XCMENU_MNEMONIC : XCMENU_MNEMONIC, target, me->icon);
		menu_reorder (GTK_MENU (menu), item, me->pos);
	}
	return item;
}

static GtkWidget *
menu_add_sub (GtkWidget *menu, menu_entry *me)
{
	GtkWidget *item = NULL;
	char *path = me->path + me->root_offset;
	int pos;

	if (path[0] != 0)
		menu = menu_find_path (menu, path);
	if (menu)
	{
		pos = me->pos;
		if (pos < 0)	/* position offset from end/bottom */
			pos = g_list_length (GTK_MENU_SHELL (menu)->children) + pos;
		menu_quick_sub (me->label, menu, &item, me->markup ? XCMENU_MARKUP|XCMENU_MNEMONIC : XCMENU_MNEMONIC, pos);
	}
	return item;
}

static void
menu_del_cb (GtkWidget *menu, menu_entry *me, char *target)
{
	GtkWidget *item = menu_find (menu, me->path + me->root_offset, me->label);
	if (item)
		gtk_widget_destroy (item);
}

static void
menu_add_cb (GtkWidget *menu, menu_entry *me, char *target)
{
	GtkWidget *item;
	GtkAccelGroup *accel_group;

	if (me->group)	/* have a group name? Must be a radio item */
		item = menu_add_radio (menu, me);
	else if (me->ucmd)	/* have unselect-cmd? Must be a toggle item */
		item = menu_add_toggle (menu, me);
	else if (me->cmd || !me->label)	/* label=NULL for separators */
		item = menu_add_item (menu, me, target);
	else
		item = menu_add_sub (menu, me);

	if (item)
	{
		gtk_widget_set_sensitive (item, me->enable);
		if (me->key)
		{
			accel_group = g_object_get_data (G_OBJECT (menu), "accel");
			if (accel_group)	/* popup menus don't have them */
				gtk_widget_add_accelerator (item, "activate", accel_group, me->key,
													 me->modifier, GTK_ACCEL_VISIBLE);
		}
	}
}

char *
fe_menu_add (menu_entry *me)
{
	char *text;

	menu_foreach_gui (me, menu_add_cb);

	if (!me->markup)
		return NULL;

	if (!pango_parse_markup (me->label, -1, 0, NULL, &text, NULL, NULL))
		return NULL;

	/* return the label with markup stripped */
	return text;
}

void
fe_menu_del (menu_entry *me)
{
	menu_foreach_gui (me, menu_del_cb);
}

void
fe_menu_update (menu_entry *me)
{
	menu_foreach_gui (me, menu_update_cb);
}

/* used to add custom menus to the right-click menu */

static void
menu_add_plugin_mainmenu_items (GtkWidget *menu)
{
	GSList *list;
	menu_entry *me;

	list = menu_list;	/* outbound.c */
	while (list)
	{
		me = list->data;
		if (me->is_main)
			menu_add_cb (menu, me, NULL);
		list = list->next;
	}
}

void
menu_add_plugin_items (GtkWidget *menu, char *root, char *target)
{
	GSList *list;
	menu_entry *me;

	list = menu_list;	/* outbound.c */
	while (list)
	{
		me = list->data;
		if (!me->is_main && !strncmp (me->path, root + 1, root[0]))
			menu_add_cb (menu, me, target);
		list = list->next;
	}
}

/* === END STUFF FOR /MENU === */

/* CloudIRC: map a top-level menu's English name to a line-icon key, or NULL */
static const char *
menu_toplevel_icon_key (const char *eng)
{
	if (!eng)
		return NULL;
	if (!strcmp (eng, "_View"))     return "view";
	if (!strcmp (eng, "_Server"))   return "server";
	if (!strcmp (eng, "_Usermenu")) return "user";
	if (!strcmp (eng, "S_ettings")) return "settings";
	if (!strcmp (eng, "_Window"))   return "window";
	if (!strcmp (eng, "_Themes"))   return "themes";
	if (!strcmp (eng, "_Help"))     return "help";
	return NULL;
}

/* CloudIRC: pick a line-icon key for a menu item from its English label.
 * Falls back to a generic bullet ("dot") so every item gets an icon. */
static const char *
menu_item_icon_key (const char *eng)
{
	char buf[128];
	const char *s;
	char *d;

	if (!eng || !eng[0])
		return "dot";
	for (s = eng, d = buf; *s && d < buf + sizeof (buf) - 1; s++)
		if (*s != '_')
			*d++ = g_ascii_tolower ((guchar) *s);
	*d = 0;

	if (strstr (buf, "disconnect"))  return "disconnect";
	if (strstr (buf, "reconnect") || strstr (buf, "connect")) return "connect";
	if (strstr (buf, "quit"))        return "quit";
	if (strstr (buf, "close"))       return "close";
	if (strstr (buf, "join"))        return "join";
	if (strstr (buf, "network"))     return "server";
	if (strstr (buf, "profile") || strstr (buf, "card")) return "user";
	if (strstr (buf, "friend") || strstr (buf, "clone") || strstr (buf, "notify")) return "friends";
	if (strstr (buf, "ignore"))      return "ignore";
	if (strstr (buf, "preferences")) return "settings";
	if (strstr (buf, "character chart")) return "chart";
	if (strstr (buf, "network meters"))  return "chart";
	if (strstr (buf, "direct chat")) return "bubble";
	if (strstr (buf, "transfer"))    return "transfer";
	if (strstr (buf, "friends"))     return "friends";
	if (strstr (buf, "ignore"))      return "ignore";
	if (strstr (buf, "plugin") || strstr (buf, "script")) return "plugin";
	if (strstr (buf, "raw log"))     return "log";
	if (strstr (buf, "url"))         return "link";
	if (strstr (buf, "marker"))      return "marker";
	if (strstr (buf, "copy"))        return "copy";
	if (strstr (buf, "clear"))       return "clear";
	if (strstr (buf, "save"))        return "save";
	if (strstr (buf, "search"))      return "search";
	if (strstr (buf, "detach"))      return "window";
	if (strstr (buf, "switcher"))    return "list";
	if (strstr (buf, "contents"))    return "help";
	if (strstr (buf, "about"))       return "about";
	if (strstr (buf, "keyboard"))    return "keyboard";
	if (strstr (buf, "list"))        return "list";
	/* nicklist / context-menu actions */
	if (strstr (buf, "kickban") || strstr (buf, "kick")) return "close";
	if (strstr (buf, "unban"))       return "connect";
	if (strstr (buf, "ban"))         return "ignore";
	if (strstr (buf, "query") || strstr (buf, "dialog") || strstr (buf, "message") ||
		 strstr (buf, "msg") || strstr (buf, "ctcp")) return "bubble";
	if (strstr (buf, "send") || strstr (buf, "dcc") || strstr (buf, "offer") ||
		 strstr (buf, "file")) return "transfer";
	if (strstr (buf, "whois") || strstr (buf, "user info") || strstr (buf, "info") ||
		 strstr (buf, "finger") || strstr (buf, "version") || strstr (buf, "time") ||
		 strstr (buf, "ping"))  return "about";
	if (strstr (buf, "clone") || strstr (buf, "notify") || strstr (buf, "friend")) return "friends";
	if (strstr (buf, "op") || strstr (buf, "voice") || strstr (buf, "mode") ||
		 strstr (buf, "owner") || strstr (buf, "halfop")) return "user";
	if (strstr (buf, "part") || strstr (buf, "leave")) return "close";
	if (strstr (buf, "replace") || strstr (buf, "text events") ||
		 strstr (buf, "command")) return "settings";
	if (strstr (buf, "midnight") || strstr (buf, "nord") || strstr (buf, "forest") ||
		 strstr (buf, "sunset") || strstr (buf, "vapor") || strstr (buf, "ocean")) return "themes";
	return "dot";
}

/* build an image menu item carrying a Blackbug line icon chosen from `eng` */
static GtkWidget *
menu_lineicon_item (const char *label, const char *eng)
{
	GtkWidget *item = gtk_image_menu_item_new_with_mnemonic (label);
	GdkPixbuf *pb = blackbug_ui_icon (menu_item_icon_key (eng), 16);

	if (pb)
	{
		GtkWidget *img = gtk_image_new_from_pixbuf (pb);
		g_object_unref (pb);
		gtk_image_menu_item_set_image (GTK_IMAGE_MENU_ITEM (item), img);
		gtk_widget_show (img);
#if GTK_CHECK_VERSION(2,16,0)
		gtk_image_menu_item_set_always_show_image (GTK_IMAGE_MENU_ITEM (item), TRUE);
#endif
	}
	return item;
}

/* copy of `src` with mnemonic underscores removed (for a tooltip) */
static char *
menu_strip_mnemonic (const char *src)
{
	char *out = g_malloc (strlen (src) + 1);
	char *o = out;
	while (*src)
	{
		if (*src != '_')
			*o++ = *src;
		src++;
	}
	*o = 0;
	return out;
}

GtkWidget *
menu_create_main (void *accel_group, int bar, int away, int toplevel,
						GtkWidget **menu_widgets)
{
	int i = 0;
	GtkWidget *item;
	GtkWidget *menu = 0;
	GtkWidget *menu_item = 0;
	GtkWidget *menu_bar;
	GtkWidget *usermenu = 0;
	GtkWidget *submenu = 0;
	int close_mask = STATE_CTRL;
	int away_mask = STATE_ALT;
	char *key_theme = NULL;
	GtkSettings *settings;
	GSList *group = NULL;
#ifdef HAVE_GTK_MAC
	int appmenu_offset = 1; /* 0 is for about */
#endif

	if (bar)
	{
		menu_bar = gtk_menu_bar_new ();
#ifdef HAVE_GTK_MAC
		gtkosx_application_set_menu_bar (osx_app, GTK_MENU_SHELL (menu_bar));
#endif
	}
	else
		menu_bar = gtk_menu_new ();

	/* /MENU needs to know this later */
	g_object_set_data (G_OBJECT (menu_bar), "accel", accel_group);

	g_signal_connect (G_OBJECT (menu_bar), "can-activate-accel",
							G_CALLBACK (menu_canacaccel), 0);

	/* set the initial state of toggles */
	mymenu[MENUBAR_OFFSET].state = !prefs.hex_gui_hide_menu;
	mymenu[MENUBAR_OFFSET+1].state = prefs.hex_gui_topicbar;
	mymenu[MENUBAR_OFFSET+2].state = !prefs.hex_gui_ulist_hide;
	mymenu[MENUBAR_OFFSET+3].state = prefs.hex_gui_ulist_buttons;
	mymenu[MENUBAR_OFFSET+4].state = prefs.hex_gui_mode_buttons;

	mymenu[AWAY_OFFSET].state = away;

	switch (prefs.hex_gui_tab_layout)
	{
	case 0:
		mymenu[TABS_OFFSET].state = 1;
		mymenu[TABS_OFFSET+1].state = 0;
		break;
	default:
		mymenu[TABS_OFFSET].state = 0;
		mymenu[TABS_OFFSET+1].state = 1;
	}

	mymenu[METRE_OFFSET].state = 0;
	mymenu[METRE_OFFSET+1].state = 0;
	mymenu[METRE_OFFSET+2].state = 0;
	mymenu[METRE_OFFSET+3].state = 0;
	switch (prefs.hex_gui_lagometer)
	{
	case 0:
		mymenu[METRE_OFFSET].state = 1;
		break;
	case 1:
		mymenu[METRE_OFFSET+1].state = 1;
		break;
	case 2:
		mymenu[METRE_OFFSET+2].state = 1;
		break;
	default:
		mymenu[METRE_OFFSET+3].state = 1;
	}

	/* change Close binding to ctrl-shift-w when using emacs keys */
	settings = gtk_widget_get_settings (menu_bar);
	if (settings)
	{
		/* CloudIRC: show our line icons in menus (GTK hides menu images by
		 * default on many themes) */
		g_object_set (settings, "gtk-menu-images", TRUE, NULL);
		g_object_get (settings, "gtk-key-theme-name", &key_theme, NULL);
		if (key_theme)
		{
			if (!g_ascii_strcasecmp (key_theme, "Emacs"))
			{
				close_mask = STATE_SHIFT | STATE_CTRL;
				mymenu[SEARCH_OFFSET].key = 0;
			}
			g_free (key_theme);
		}
	}

	/* Away binding to ctrl-alt-a if the _Help menu conflicts (FR/PT/IT) */
	{
		char *help = _("_Help");
		char *under = strchr (help, '_');
		if (under && (under[1] == 'a' || under[1] == 'A'))
			away_mask = STATE_ALT | STATE_CTRL;
	}

	if (!toplevel)
	{
		mymenu[DETACH_OFFSET].text = N_("_Detach");
		mymenu[CLOSE_OFFSET].text = N_("_Close");
	}
	else
	{
		mymenu[DETACH_OFFSET].text = N_("_Attach");
		mymenu[CLOSE_OFFSET].text = N_("_Close");
	}

	while (1)
	{
		item = NULL;
		if (mymenu[i].id == MENU_ID_USERMENU && !prefs.hex_gui_usermenu)
		{
			i++;
			continue;
		}
		/* Blackbug: drop 'Close' from the 🐞 menu — tabs close via their ✕,
		 * right-click ▸ Close, or middle-click. (Entry kept so *_OFFSET stay valid.) */
		if (i == CLOSE_OFFSET)
		{
			i++;
			continue;
		}

		switch (mymenu[i].type)
		{
		case M_NEWMENU:
			if (menu)
				gtk_menu_item_set_submenu (GTK_MENU_ITEM (menu_item), menu);
			item = menu = gtk_menu_new ();
			if (mymenu[i].id == MENU_ID_USERMENU)
				usermenu = menu;
			/* CloudIRC: the brand menu is the 🐞 icon, and the other top-level
			 * menus (View/Server/Usermenu/Settings/Window/Themes/Help) are line
			 * icons with a tooltip instead of text labels. */
			if (bar && mymenu[i].id == MENU_ID_HEXCHAT && pix_hexchat)
			{
				GtkWidget *brand_img;
				GdkPixbuf *small = gdk_pixbuf_scale_simple (pix_hexchat, 18, 18,
															GDK_INTERP_BILINEAR);
				menu_item = gtk_menu_item_new ();
				brand_img = gtk_image_new_from_pixbuf (small);
				if (small)
					g_object_unref (small);
				gtk_container_add (GTK_CONTAINER (menu_item), brand_img);
				gtk_widget_show (brand_img);
			}
			else
			{
				const char *ikey = bar ? menu_toplevel_icon_key (mymenu[i].text) : NULL;
				GdkPixbuf *uip = ikey ? blackbug_ui_icon (ikey, 18) : NULL;
				if (uip)
				{
					GtkWidget *im = gtk_image_new_from_pixbuf (uip);
					char *tt = menu_strip_mnemonic (_(mymenu[i].text));
					g_object_unref (uip);
					menu_item = gtk_menu_item_new ();
					gtk_container_add (GTK_CONTAINER (menu_item), im);
					gtk_widget_show (im);
					gtk_widget_set_tooltip_text (menu_item, tt);
					g_free (tt);
				}
				else
					menu_item = gtk_menu_item_new_with_mnemonic (_(mymenu[i].text));
			}
			/* record the English name for /menu */
			g_object_set_data (G_OBJECT (menu_item), "name", mymenu[i].text);
			/* Blackbug: the 🔔 menu-bar item carries the unread-mention badge */
			if (bar && mymenu[i].text
				&& !strcmp (mymenu[i].text, "\360\237\224\224"))
				blackbug_mentions_register_bell (menu_item);
#ifdef HAVE_GTK_MAC /* Added to app menu, see below */
			if (!bar || mymenu[i].id != MENU_ID_HEXCHAT)
#endif
				gtk_menu_shell_append (GTK_MENU_SHELL (menu_bar), menu_item);
			gtk_widget_show (menu_item);
			break;

		case M_MENUPIX:
			item = create_icon_menu (_(mymenu[i].text), mymenu[i].image, FALSE);
			goto normalitem;

		case M_MENUSTOCK:
			/* CloudIRC: use our line icon instead of the GTK stock icon */
			item = menu_lineicon_item (_(mymenu[i].text), mymenu[i].text);
			goto normalitem;

		case M_MENUITEM:
			item = menu_lineicon_item (_(mymenu[i].text), mymenu[i].text);
normalitem:
			if (mymenu[i].key != 0)
				gtk_widget_add_accelerator (item, "activate", accel_group,
										mymenu[i].key,
										mymenu[i].key == GDK_KEY_F1 ? 0 :
										mymenu[i].key == GDK_KEY_w ? close_mask :
										(g_ascii_isupper (mymenu[i].key)) ?
											STATE_SHIFT | STATE_CTRL :
											STATE_CTRL,
										GTK_ACCEL_VISIBLE);
			if (mymenu[i].callback)
				g_signal_connect (G_OBJECT (item), "activate",
										G_CALLBACK (mymenu[i].callback), 0);
			if (submenu)
				gtk_menu_shell_append (GTK_MENU_SHELL (submenu), item);
			else
				gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
			gtk_widget_show (item);
			break;

		case M_MENUTOG:
			item = gtk_check_menu_item_new_with_mnemonic (_(mymenu[i].text));
togitem:
			/* must avoid callback for Radio buttons */
			GTK_CHECK_MENU_ITEM (item)->active = mymenu[i].state;
			/*gtk_check_menu_item_set_active (GTK_CHECK_MENU_ITEM (item),
													 mymenu[i].state);*/
			if (mymenu[i].key != 0)
				gtk_widget_add_accelerator (item, "activate", accel_group,
											mymenu[i].key,
											mymenu[i].id == MENU_ID_FULLSCREEN ? 0 :
											mymenu[i].id == MENU_ID_AWAY ? away_mask :
											STATE_CTRL, GTK_ACCEL_VISIBLE);
			if (mymenu[i].callback)
				g_signal_connect (G_OBJECT (item), "toggled",
									G_CALLBACK (mymenu[i].callback), NULL);

			if (submenu)
				gtk_menu_shell_append (GTK_MENU_SHELL (submenu), item);
			else
				gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
			gtk_widget_show (item);
			gtk_widget_set_sensitive (item, mymenu[i].sensitive);
			break;

		case M_MENURADIO:
			item = gtk_radio_menu_item_new_with_mnemonic (group, _(mymenu[i].text));
			group = gtk_radio_menu_item_get_group (GTK_RADIO_MENU_ITEM (item));
			goto togitem;

		case M_SEP:
			item = gtk_menu_item_new ();
			gtk_widget_set_sensitive (item, FALSE);
			gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
			gtk_widget_show (item);
			break;

		case M_MENUSUB:
			group = NULL;
			submenu = gtk_menu_new ();
			/* CloudIRC: line icon on submenu parents too */
			item = menu_lineicon_item (_(mymenu[i].text), mymenu[i].text);
			/* record the English name for /menu */
			g_object_set_data (G_OBJECT (item), "name", mymenu[i].text);
			gtk_menu_item_set_submenu (GTK_MENU_ITEM (item), submenu);
			gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
			gtk_widget_show (item);
			break;

		/*case M_END:*/ default:
			if (!submenu)
			{
				if (menu)
				{
					gtk_menu_item_set_submenu (GTK_MENU_ITEM (menu_item), menu);
					menu_add_plugin_mainmenu_items (menu_bar);
				}
				if (usermenu)
					usermenu_create (usermenu);
				return (menu_bar);
			}
			submenu = NULL;
		}

		/* record this GtkWidget * so it's state might be changed later */
		if (mymenu[i].id != 0 && menu_widgets)
			/* this ends up in sess->gui->menu_item[MENU_ID_XXX] */
			menu_widgets[mymenu[i].id] = item;

#ifdef HAVE_GTK_MAC
		/* We want HexChat to be the app menu, not including Quit or HexChat itself */
		if (bar && item && i <= CLOSE_OFFSET + 1 && mymenu[i].id != MENU_ID_HEXCHAT)
		{
			if (!submenu || mymenu[i].type == M_MENUSUB)
				gtkosx_application_insert_app_menu_item (osx_app, item, appmenu_offset++);
		}
#endif

		i++;
	}
}
