/* Blackbug.IRC — a slim, themed preferences panel.
 *
 * HexChat's own settings dialog is dense; this is a compact panel for the
 * settings most people actually touch: theme, notifications, history/logging,
 * tray behaviour, and the app lock. Changes apply live and are saved on close. */

#include <string.h>

#include <gtk/gtk.h>
#include <glib/gstdio.h>	/* g_fopen for the paste config */

#include "../common/hexchat.h"
#include "../common/hexchatc.h"
#include "../common/cfgfiles.h"
#include "../common/util.h"	/* ELLIPSIS */
#include "fe-gtk.h"
#include "maingui.h"	/* parent_window */
#include "pixmaps.h"
#include "blackbug-icons.h"
#include "blackbug-themes.h"
#include "blackbug-splash.h"
#include "blackbug-frame.h"
#include "blackbug-prefs.h"

static GtkWidget *prefs_win = NULL;
static GtkWidget *paste_ep_entry = NULL;
static GtkWidget *paste_tok_entry = NULL;

#define PASTE_EP_DEFAULT "https://app.blackbug.org/api/paste"

/* read endpoint/token from blackbug-paste.conf (key=value lines) */
static void
paste_conf_read (char *ep, int elen, char *tok, int tlen)
{
	char path[1024], line[1024];
	FILE *f;

	g_strlcpy (ep, "", elen);
	g_strlcpy (tok, "", tlen);
	g_snprintf (path, sizeof path, "%s" G_DIR_SEPARATOR_S "blackbug-paste.conf",
				get_xdir ());
	f = g_fopen (path, "r");
	if (!f)
		return;
	while (fgets (line, sizeof line, f))
	{
		char *p = strchr (line, '=');
		if (!p)
			continue;
		*p++ = 0;
		g_strchomp (p);
		g_strstrip (line);
		if (!strcmp (line, "endpoint"))
			g_strlcpy (ep, p, elen);
		else if (!strcmp (line, "token"))
			g_strlcpy (tok, p, tlen);
	}
	fclose (f);
}

/* Save button: write the two fields to blackbug-paste.conf (0600). */
static void
paste_save_cb (GtkWidget *btn, gpointer d)
{
	char path[1024];
	const char *ep = gtk_entry_get_text (GTK_ENTRY (paste_ep_entry));
	const char *tok = gtk_entry_get_text (GTK_ENTRY (paste_tok_entry));
	char *body = g_strdup_printf ("endpoint=%s\ntoken=%s\n",
								  ep[0] ? ep : PASTE_EP_DEFAULT, tok);

	g_snprintf (path, sizeof path, "%s" G_DIR_SEPARATOR_S "blackbug-paste.conf",
				get_xdir ());
	if (g_file_set_contents (path, body, -1, NULL))
		g_chmod (path, 0600);	/* token is a secret */
	g_free (body);
	gtk_button_set_label (GTK_BUTTON (btn), _("Saved \342\234\223"));
}

static void
prefs_win_destroy (GtkWidget *w, gpointer d)
{
	prefs_win = NULL;
	save_config ();	/* persist on close */
}

/* a bold section heading */
static void
section (GtkWidget *box, const char *title)
{
	GtkWidget *l = gtk_label_new (NULL);
	char *m = g_markup_printf_escaped (
		"<span weight='bold' size='medium'>%s</span>", title);
	gtk_label_set_markup (GTK_LABEL (l), m);
	g_free (m);
	gtk_misc_set_alignment (GTK_MISC (l), 0.0, 0.5);
	gtk_box_pack_start (GTK_BOX (box), l, FALSE, FALSE, 6);
}

static void
toggle_cb (GtkWidget *chk, gpointer pref)
{
	*(unsigned int *) pref =
		gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (chk)) ? 1 : 0;
}

static void
add_toggle (GtkWidget *box, const char *label, unsigned int *pref)
{
	GtkWidget *chk = gtk_check_button_new_with_label (label);
	gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (chk), *pref ? TRUE : FALSE);
	g_signal_connect (chk, "toggled", G_CALLBACK (toggle_cb), pref);
	gtk_box_pack_start (GTK_BOX (box), chk, FALSE, FALSE, 0);
}

static void
theme_cb (GtkWidget *btn, gpointer idx)
{
	blackbug_theme_apply (GPOINTER_TO_INT (idx));
}

static void
lock_now_cb (GtkWidget *btn, gpointer d)
{
	if (prefs_win)
		gtk_widget_hide (prefs_win);
	blackbug_lock_gate ();	/* re-lock; returns on unlock */
	if (prefs_win)
		gtk_widget_show (prefs_win);
}

/* --- backup / restore the whole config dir as a .tar.gz --- */
static void
prefs_export_cb (GtkWidget *btn, gpointer d)
{
	GtkWidget *dlg;

	save_config ();	/* flush current settings first */
	dlg = gtk_file_chooser_dialog_new (_("Export Blackbug Settings"),
		GTK_WINDOW (prefs_win), GTK_FILE_CHOOSER_ACTION_SAVE,
		GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
		GTK_STOCK_SAVE, GTK_RESPONSE_ACCEPT, NULL);
	gtk_file_chooser_set_do_overwrite_confirmation (GTK_FILE_CHOOSER (dlg), TRUE);
	gtk_file_chooser_set_current_name (GTK_FILE_CHOOSER (dlg),
									   "blackbug-irc-settings.tar.gz");

	if (gtk_dialog_run (GTK_DIALOG (dlg)) == GTK_RESPONSE_ACCEPT)
	{
		char *file = gtk_file_chooser_get_filename (GTK_FILE_CHOOSER (dlg));
		char *parent = g_path_get_dirname (get_xdir ());	/* ~/.config */
		char *base = g_path_get_basename (get_xdir ());		/* blackbug-irc */
		char *argv[] = { "tar", "czf", file, "-C", parent,
						 "--exclude=logs", "--exclude=scrollback", base, NULL };
		g_spawn_sync (NULL, argv, NULL, G_SPAWN_SEARCH_PATH,
					  NULL, NULL, NULL, NULL, NULL, NULL);
		g_free (file);
		g_free (parent);
		g_free (base);
	}
	gtk_widget_destroy (dlg);
}

static void
prefs_import_cb (GtkWidget *btn, gpointer d)
{
	GtkWidget *dlg = gtk_file_chooser_dialog_new (_("Restore Blackbug Settings"),
		GTK_WINDOW (prefs_win), GTK_FILE_CHOOSER_ACTION_OPEN,
		GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
		GTK_STOCK_OPEN, GTK_RESPONSE_ACCEPT, NULL);

	if (gtk_dialog_run (GTK_DIALOG (dlg)) == GTK_RESPONSE_ACCEPT)
	{
		char *file = gtk_file_chooser_get_filename (GTK_FILE_CHOOSER (dlg));
		char *parent = g_path_get_dirname (get_xdir ());
		char *argv[] = { "tar", "xzf", file, "-C", parent, NULL };
		GtkWidget *msg;

		g_spawn_sync (NULL, argv, NULL, G_SPAWN_SEARCH_PATH,
					  NULL, NULL, NULL, NULL, NULL, NULL);
		g_free (file);
		g_free (parent);

		msg = gtk_message_dialog_new (GTK_WINDOW (prefs_win),
			GTK_DIALOG_MODAL, GTK_MESSAGE_INFO, GTK_BUTTONS_OK,
			"Settings restored.\n\nRestart Blackbug.IRC for them to take effect.");
		gtk_dialog_run (GTK_DIALOG (msg));
		gtk_widget_destroy (msg);
	}
	gtk_widget_destroy (dlg);
}

void
blackbug_prefs_show (void)
{
	GtkWidget *vbox, *row, *close;
	int i;

	if (prefs_win)
	{
		gtk_window_present (GTK_WINDOW (prefs_win));
		return;
	}

	prefs_win = gtk_window_new (GTK_WINDOW_TOPLEVEL);
	gtk_window_set_type_hint (GTK_WINDOW (prefs_win), GDK_WINDOW_TYPE_HINT_DIALOG);
	gtk_window_set_skip_taskbar_hint (GTK_WINDOW (prefs_win), TRUE);
	if (parent_window) gtk_window_set_transient_for (GTK_WINDOW (prefs_win), GTK_WINDOW (parent_window));
	gtk_window_set_title (GTK_WINDOW (prefs_win),
		"\360\237\220\236 Blackbug Settings");
	gtk_window_set_position (GTK_WINDOW (prefs_win), GTK_WIN_POS_CENTER);
	gtk_window_set_resizable (GTK_WINDOW (prefs_win), FALSE);
	if (pix_hexchat)
		gtk_window_set_icon (GTK_WINDOW (prefs_win), pix_hexchat);
	g_signal_connect (prefs_win, "destroy", G_CALLBACK (prefs_win_destroy), NULL);

	vbox = gtk_vbox_new (FALSE, 2);
	gtk_container_set_border_width (GTK_CONTAINER (vbox), 14);
	gtk_container_add (GTK_CONTAINER (prefs_win), vbox);

	/* --- Theme --- */
	section (vbox, _("Theme"));
	row = gtk_hbox_new (FALSE, 6);
	gtk_box_pack_start (GTK_BOX (vbox), row, FALSE, FALSE, 0);
	for (i = 0; i < BLACKBUG_THEME_COUNT; i++)
	{
		const char *name = blackbug_theme_name (i);
		GtkWidget *b;
		if (!name)
			continue;
		b = gtk_button_new_with_label (name);
		gtk_button_set_relief (GTK_BUTTON (b), GTK_RELIEF_NONE);
		g_signal_connect (b, "clicked", G_CALLBACK (theme_cb), GINT_TO_POINTER (i));
		gtk_box_pack_start (GTK_BOX (row), b, FALSE, FALSE, 0);
	}

	/* --- Notifications --- */
	section (vbox, _("Notifications on highlight"));
	add_toggle (vbox, _("Beep"), &prefs.hex_input_beep_hilight);
	add_toggle (vbox, _("Flash the task bar"), &prefs.hex_input_flash_hilight);
	add_toggle (vbox, _("Blink the tray icon"), &prefs.hex_input_tray_hilight);

	/* --- History --- */
	section (vbox, _("History"));
	add_toggle (vbox, _("Write channel logs to disk"), &prefs.hex_irc_logging);
	add_toggle (vbox, _("Restore scrollback on open"), &prefs.hex_text_replay);

	/* --- Tray --- */
	section (vbox, _("Tray"));
	add_toggle (vbox, _("Show tray icon"), &prefs.hex_gui_tray);
	add_toggle (vbox, _("Minimise to tray"), &prefs.hex_gui_tray_minimize);
	add_toggle (vbox, _("Close to tray"), &prefs.hex_gui_tray_close);
	add_toggle (vbox, _("Confirm on quit"), &prefs.hex_gui_quit_dialog);

	/* --- Paste bin --- */
	section (vbox, _("Paste bin"));
	{
		char ep[512], tok[256];
		GtkWidget *lbl, *save;
		paste_conf_read (ep, sizeof ep, tok, sizeof tok);

		lbl = gtk_label_new (NULL);
		gtk_label_set_markup (GTK_LABEL (lbl),
			"<span size='small'>Pasting an image or a long block uploads it and "
			"drops a link in your input box. Generate a token in your account "
			"(app.blackbug.org \342\206\222 Account \342\206\222 Desktop paste token) "
			"and paste it here.</span>");
		gtk_label_set_line_wrap (GTK_LABEL (lbl), TRUE);
		gtk_misc_set_alignment (GTK_MISC (lbl), 0.0, 0.5);
		gtk_box_pack_start (GTK_BOX (vbox), lbl, FALSE, FALSE, 0);

		row = gtk_hbox_new (FALSE, 6);
		gtk_box_pack_start (GTK_BOX (vbox), row, FALSE, FALSE, 0);
		gtk_box_pack_start (GTK_BOX (row), gtk_label_new (_("Endpoint")), FALSE, FALSE, 0);
		paste_ep_entry = gtk_entry_new ();
		gtk_entry_set_text (GTK_ENTRY (paste_ep_entry), ep[0] ? ep : PASTE_EP_DEFAULT);
		gtk_box_pack_start (GTK_BOX (row), paste_ep_entry, TRUE, TRUE, 0);

		row = gtk_hbox_new (FALSE, 6);
		gtk_box_pack_start (GTK_BOX (vbox), row, FALSE, FALSE, 0);
		gtk_box_pack_start (GTK_BOX (row), gtk_label_new (_("Token")), FALSE, FALSE, 0);
		paste_tok_entry = gtk_entry_new ();
		gtk_entry_set_visibility (GTK_ENTRY (paste_tok_entry), FALSE);	/* secret */
		gtk_entry_set_text (GTK_ENTRY (paste_tok_entry), tok);
		gtk_box_pack_start (GTK_BOX (row), paste_tok_entry, TRUE, TRUE, 0);
		save = gtk_button_new_with_label (_("Save"));
		gtk_button_set_relief (GTK_BUTTON (save), GTK_RELIEF_NONE);
		g_signal_connect (save, "clicked", G_CALLBACK (paste_save_cb), NULL);
		gtk_box_pack_start (GTK_BOX (row), save, FALSE, FALSE, 0);
	}

	/* --- App lock --- */
	section (vbox, _("App lock"));
	{
		GtkWidget *lk = gtk_button_new_with_label (_("Lock now"));
		gtk_button_set_relief (GTK_BUTTON (lk), GTK_RELIEF_NONE);
		g_signal_connect (lk, "clicked", G_CALLBACK (lock_now_cb), NULL);
		gtk_box_pack_start (GTK_BOX (vbox), lk, FALSE, FALSE, 0);
	}

	/* --- Backup & Restore --- */
	section (vbox, _("Backup & Restore"));
	row = gtk_hbox_new (FALSE, 6);
	gtk_box_pack_start (GTK_BOX (vbox), row, FALSE, FALSE, 0);
	{
		GtkWidget *ex = gtk_button_new_with_label (_("Export Settings" ELLIPSIS));
		GtkWidget *im = gtk_button_new_with_label (_("Restore Settings" ELLIPSIS));
		gtk_button_set_relief (GTK_BUTTON (ex), GTK_RELIEF_NONE);
		gtk_button_set_relief (GTK_BUTTON (im), GTK_RELIEF_NONE);
		g_signal_connect (ex, "clicked", G_CALLBACK (prefs_export_cb), NULL);
		g_signal_connect (im, "clicked", G_CALLBACK (prefs_import_cb), NULL);
		gtk_box_pack_start (GTK_BOX (row), ex, FALSE, FALSE, 0);
		gtk_box_pack_start (GTK_BOX (row), im, FALSE, FALSE, 0);
	}

	/* --- close --- */
	row = gtk_hbox_new (FALSE, 0);
	gtk_box_pack_start (GTK_BOX (vbox), row, FALSE, FALSE, 8);
	close = gtk_button_new_with_label (_("Close"));
	gtk_button_set_relief (GTK_BUTTON (close), GTK_RELIEF_NONE);
	g_signal_connect_swapped (close, "clicked",
		G_CALLBACK (gtk_widget_destroy), prefs_win);
	gtk_box_pack_end (GTK_BOX (row), close, FALSE, FALSE, 0);

	blackbug_frame_dialog (prefs_win, "Blackbug Settings");
	gtk_widget_show_all (prefs_win);
}
