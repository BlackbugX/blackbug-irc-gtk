/* CloudIRC splash + app-lock screen (Blackbug fork of HexChat).
 *
 * A borderless, centered card shown at launch — the 🐞 logo, the "Blackbug.IRC"
 * wordmark and one random quote (personality is a core feature). It doubles as
 * the APP LOCK, like Blackbug.IRC Neo: a username + password gate that runs
 * BEFORE any chat window is built.
 *
 *   - First run (no credentials on file): a tiny setup wizard — pick a username
 *     and password. Stored only as a salted, stretched SHA-256 hash (file 0600),
 *     never in plaintext.
 *   - Every launch after: "Welcome back, <user>" + password field, plus
 *     Log Out (forget the saved credentials) and Exit.
 *
 * The gate blocks via gtk_dialog_run(), so it fully gates startup; a wrong
 * password re-prompts, Exit / window-close quits the process. */

#include <glib.h>
#include <glib/gstdio.h>
#include <gtk/gtk.h>
#include <stdlib.h>
#include <string.h>

#include "fe-gtk.h"
#include "pixmaps.h"
#include "cloudirc-splash.h"
#include "cloudirc-icons.h"
#include "../common/cfgfiles.h"

/* ---- splash quote pool (ladybug voice; one line each) -------------------- */

static const char *const splash_quotes[] = {
	"Your bouncer kept the seat warm.",
	"The channel is quiet\342\200\246 suspiciously quiet.",
	"We stayed up so you didn't have to.",
	"Your scrollback missed you.",
	"Reconnecting is for other clients.",
	"The ladybug never sleeps.",
	"Small bug, big uptime.",
	"Netsplits come and go. The ladybug stays.",
	"Crawling the network so you can fly.",
	"/away is a state of mind.",
	"Your secrets stay in /query.",
	"No algorithm. Just people and pound signs.",
	"Six spots, zero bugs. Irony intended.",
	"Port 6697: because plaintext is so last century.",
	"Lurk responsibly.",
};

static const char *
random_quote (void)
{
	return splash_quotes[g_random_int_range (0, G_N_ELEMENTS (splash_quotes))];
}

/* ---- credential store ---------------------------------------------------- */

#define LOCK_FILE   "blackbug-lock.conf"
#define LOCK_GROUP  "lock"
#define LOCK_ITERS  120000

static char *g_lock_user = NULL;	/* username of the unlocked session */

static char *
lock_path (void)
{
	return g_build_filename (get_xdir (), LOCK_FILE, NULL);
}

/* SHA-256 ( salt || password ), stretched LOCK_ITERS times, as lowercase hex */
static char *
hash_password (const char *salt_hex, const char *password)
{
	guchar digest[32];
	gsize dlen = sizeof (digest);
	GChecksum *c;
	GString *out;
	int i;

	c = g_checksum_new (G_CHECKSUM_SHA256);
	g_checksum_update (c, (const guchar *) salt_hex, strlen (salt_hex));
	g_checksum_update (c, (const guchar *) password, strlen (password));
	g_checksum_get_digest (c, digest, &dlen);
	g_checksum_free (c);

	for (i = 0; i < LOCK_ITERS; i++)
	{
		dlen = sizeof (digest);
		c = g_checksum_new (G_CHECKSUM_SHA256);
		g_checksum_update (c, digest, sizeof (digest));
		g_checksum_update (c, (const guchar *) salt_hex, strlen (salt_hex));
		g_checksum_get_digest (c, digest, &dlen);
		g_checksum_free (c);
	}

	out = g_string_new (NULL);
	for (i = 0; i < (int) sizeof (digest); i++)
		g_string_append_printf (out, "%02x", digest[i]);
	return g_string_free (out, FALSE);
}

static char *
gen_salt (void)
{
	GString *s = g_string_new (NULL);
	int i;
	for (i = 0; i < 16; i++)
		g_string_append_printf (s, "%02x", g_random_int_range (0, 256));
	return g_string_free (s, FALSE);
}

static gboolean
lock_has_credentials (void)
{
	char *path = lock_path ();
	gboolean ok = g_file_test (path, G_FILE_TEST_EXISTS);
	g_free (path);
	return ok;
}

/* returns newly-allocated username, or NULL */
static char *
lock_saved_user (void)
{
	GKeyFile *kf = g_key_file_new ();
	char *path = lock_path ();
	char *user = NULL;

	if (g_key_file_load_from_file (kf, path, G_KEY_FILE_NONE, NULL))
		user = g_key_file_get_string (kf, LOCK_GROUP, "user", NULL);

	g_free (path);
	g_key_file_free (kf);
	return user;
}

static gboolean
lock_verify (const char *password)
{
	GKeyFile *kf = g_key_file_new ();
	char *path = lock_path ();
	char *salt, *stored, *attempt;
	gboolean ok = FALSE;

	if (g_key_file_load_from_file (kf, path, G_KEY_FILE_NONE, NULL))
	{
		salt = g_key_file_get_string (kf, LOCK_GROUP, "salt", NULL);
		stored = g_key_file_get_string (kf, LOCK_GROUP, "hash", NULL);
		if (salt && stored)
		{
			attempt = hash_password (salt, password);
			ok = (strcmp (attempt, stored) == 0);
			g_free (attempt);
		}
		g_free (salt);
		g_free (stored);
	}

	g_free (path);
	g_key_file_free (kf);
	return ok;
}

static void
lock_save (const char *user, const char *password)
{
	GKeyFile *kf = g_key_file_new ();
	char *path = lock_path ();
	char *salt = gen_salt ();
	char *hash = hash_password (salt, password);
	char *data;
	gsize len;

	g_key_file_set_string (kf, LOCK_GROUP, "user", user);
	g_key_file_set_string (kf, LOCK_GROUP, "salt", salt);
	g_key_file_set_string (kf, LOCK_GROUP, "hash", hash);

	data = g_key_file_to_data (kf, &len, NULL);
	if (data && g_file_set_contents (path, data, len, NULL))
		g_chmod (path, 0600);	/* owner-only — it holds a password hash */

	g_free (data);
	g_free (hash);
	g_free (salt);
	g_free (path);
	g_key_file_free (kf);
}

static void
lock_forget (void)
{
	char *path = lock_path ();
	g_unlink (path);
	g_free (path);
}

const char *
cloudirc_lock_username (void)
{
	return g_lock_user ? g_lock_user : "";
}

/* ---- the splash / lock card --------------------------------------------- */

enum { RESP_GO = 1, RESP_LOGOUT = 2, RESP_EXIT = 3 };

#define CARD_RADIUS 18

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

/* paint a deep-indigo→black gradient with a soft blue glow, clipped to a
 * rounded rectangle so the card has soft corners (no sharp window edges) */
static gboolean
card_expose (GtkWidget *w, GdkEventExpose *e, gpointer d)
{
	cairo_t *cr = gdk_cairo_create (w->window);
	int W = w->allocation.width;
	int H = w->allocation.height;
	cairo_pattern_t *g;

	rounded_rect (cr, 0.5, 0.5, W - 1, H - 1, CARD_RADIUS);
	cairo_clip_preserve (cr);

	g = cairo_pattern_create_linear (0, 0, 0, H);
	cairo_pattern_add_color_stop_rgb (g, 0.0, 0.102, 0.075, 0.180);	/* indigo */
	cairo_pattern_add_color_stop_rgb (g, 1.0, 0.055, 0.060, 0.082);	/* near-black */
	cairo_set_source (cr, g);
	cairo_fill_preserve (cr);
	cairo_pattern_destroy (g);

	g = cairo_pattern_create_radial (W * 0.5, H * 0.22, 0,
									  W * 0.5, H * 0.22, W * 0.6);
	cairo_pattern_add_color_stop_rgba (g, 0.0, 0.49, 0.83, 0.99, 0.13);	/* glow */
	cairo_pattern_add_color_stop_rgba (g, 1.0, 0.0, 0.0, 0.0, 0.0);
	cairo_set_source (cr, g);
	cairo_fill_preserve (cr);
	cairo_pattern_destroy (g);

	/* hairline border for a crisp, clean edge */
	cairo_set_line_width (cr, 1.0);
	cairo_set_source_rgba (cr, 1, 1, 1, 0.08);
	cairo_stroke (cr);

	cairo_destroy (cr);
	return FALSE;	/* let the child widgets draw on top */
}

/* clip the undecorated window to a rounded-rect shape (soft corners) */
static void
card_shape (GtkWidget *win, GtkAllocation *a, gpointer d)
{
	GdkBitmap *mask;
	cairo_t *cr;

	if (!win->window || a->width < 2 || a->height < 2)
		return;

	mask = (GdkBitmap *) gdk_pixmap_new (NULL, a->width, a->height, 1);
	cr = gdk_cairo_create (mask);

	cairo_set_operator (cr, CAIRO_OPERATOR_CLEAR);	/* all-off */
	cairo_paint (cr);
	cairo_set_operator (cr, CAIRO_OPERATOR_SOURCE);
	cairo_set_source_rgb (cr, 1, 1, 1);				/* on = visible */
	rounded_rect (cr, 0, 0, a->width, a->height, CARD_RADIUS);
	cairo_fill (cr);
	cairo_destroy (cr);

	gtk_widget_shape_combine_mask (win, mask, 0, 0);
	g_object_unref (mask);
}

static GtkWidget *
make_label (const char *markup)
{
	GtkWidget *l = gtk_label_new (NULL);
	gtk_label_set_markup (GTK_LABEL (l), markup);
	gtk_label_set_justify (GTK_LABEL (l), GTK_JUSTIFY_CENTER);
	return l;
}

static void
style_entry (GtkWidget *e)
{
	GdkColor base, text;
	gdk_color_parse ("#20232d", &base);
	gdk_color_parse ("#eaecf2", &text);
	gtk_widget_modify_base (e, GTK_STATE_NORMAL, &base);
	gtk_widget_modify_text (e, GTK_STATE_NORMAL, &text);
	gtk_entry_set_alignment (GTK_ENTRY (e), 0.5);
}

static void
style_primary (GtkWidget *b)
{
	GdkColor bg, prelight;
	gdk_color_parse ("#3f6fd1", &bg);		/* accent */
	gdk_color_parse ("#4f80e6", &prelight);
	gtk_widget_modify_bg (b, GTK_STATE_NORMAL, &bg);
	gtk_widget_modify_bg (b, GTK_STATE_PRELIGHT, &prelight);
}

static void resp_go      (GtkWidget *w, gpointer d) { gtk_dialog_response (GTK_DIALOG (d), RESP_GO); }
static void resp_logout  (GtkWidget *w, gpointer d) { gtk_dialog_response (GTK_DIALOG (d), RESP_LOGOUT); }
static void resp_exit_cb (GtkWidget *w, gpointer d) { gtk_dialog_response (GTK_DIALOG (d), RESP_EXIT); }

static void
set_error (GtkWidget *err, const char *msg)
{
	char *m = g_markup_printf_escaped (
		"<span foreground='#e9897f' size='small'>%s</span>", msg);
	gtk_label_set_markup (GTK_LABEL (err), m);
	g_free (m);
}

/* Blocking app-lock gate. On success sets g_lock_user and returns; on Exit or
 * window-close it quits the whole process. */
void
cloudirc_lock_gate (void)
{
	GtkWidget *dlg, *card, *box, *img, *title, *wm, *quote, *err;
	GtkWidget *user_e = NULL, *pass_e, *pass2_e = NULL;
	GtkWidget *btnbox, *go_btn, *logout_btn = NULL, *exit_btn;
	gboolean setup;
	char *saved_user;
	char *markup;

restart:
	setup = !lock_has_credentials ();
	saved_user = setup ? NULL : lock_saved_user ();

	dlg = gtk_dialog_new ();
	gtk_window_set_decorated (GTK_WINDOW (dlg), FALSE);
	gtk_window_set_position (GTK_WINDOW (dlg), GTK_WIN_POS_CENTER_ALWAYS);
	gtk_window_set_resizable (GTK_WINDOW (dlg), FALSE);
	gtk_window_set_keep_above (GTK_WINDOW (dlg), TRUE);
	gtk_widget_set_size_request (dlg, 340, -1);
	if (pix_hexchat)
		gtk_window_set_icon (GTK_WINDOW (dlg), pix_hexchat);
	/* soft rounded corners instead of a sharp window rectangle */
	g_signal_connect (dlg, "size-allocate", G_CALLBACK (card_shape), NULL);

	/* the gradient card fills the whole content area */
	card = gtk_event_box_new ();
	gtk_widget_set_app_paintable (card, TRUE);
	g_signal_connect (card, "expose-event", G_CALLBACK (card_expose), NULL);
	gtk_box_pack_start (GTK_BOX (GTK_DIALOG (dlg)->vbox), card, TRUE, TRUE, 0);

	box = gtk_vbox_new (FALSE, 10);
	gtk_container_set_border_width (GTK_CONTAINER (box), 26);
	gtk_container_add (GTK_CONTAINER (card), box);

	/* logo */
	{
		GdkPixbuf *logo = ladybug_icon (72);
		img = gtk_image_new_from_pixbuf (logo);
		if (logo)
			g_object_unref (logo);
		gtk_box_pack_start (GTK_BOX (box), img, FALSE, FALSE, 2);
	}

	title = make_label (
		"<span foreground='#eef0f6' size='xx-large' weight='bold'>Blackbug.IRC</span>");
	gtk_box_pack_start (GTK_BOX (box), title, FALSE, FALSE, 0);

	wm = make_label (
		"<span foreground='#8b93a7' size='small'>"
		"\320\262\342\204\223\316\261\302\242\320\272\320\262\317\205g.org \360\237\220\236</span>");
	gtk_box_pack_start (GTK_BOX (box), wm, FALSE, FALSE, 0);

	markup = g_markup_printf_escaped (
		"<span foreground='#7f8698' style='italic' size='small'>%s</span>",
		random_quote ());
	quote = make_label (markup);
	g_free (markup);
	gtk_box_pack_start (GTK_BOX (box), quote, FALSE, FALSE, 4);

	/* welcome / subtitle */
	if (setup)
	{
		GtkWidget *sub = make_label (
			"<span foreground='#c7ccd8' size='medium'>Create your profile to lock the app</span>");
		gtk_box_pack_start (GTK_BOX (box), sub, FALSE, FALSE, 2);
	}
	else
	{
		GtkWidget *sub;
		markup = g_markup_printf_escaped (
			"<span foreground='#c7ccd8' size='medium'>Welcome back, "
			"<b>%s</b></span>", saved_user ? saved_user : "friend");
		sub = make_label (markup);
		g_free (markup);
		gtk_box_pack_start (GTK_BOX (box), sub, FALSE, FALSE, 2);
	}

	/* fields */
	if (setup)
	{
		user_e = gtk_entry_new ();
		style_entry (user_e);
		gtk_entry_set_text (GTK_ENTRY (user_e), g_get_user_name ());
		gtk_box_pack_start (GTK_BOX (box), user_e, FALSE, FALSE, 0);
	}

	pass_e = gtk_entry_new ();
	style_entry (pass_e);
	gtk_entry_set_visibility (GTK_ENTRY (pass_e), FALSE);
	g_signal_connect (pass_e, "activate", G_CALLBACK (resp_go), dlg);
	gtk_box_pack_start (GTK_BOX (box), pass_e, FALSE, FALSE, 0);

	if (setup)
	{
		pass2_e = gtk_entry_new ();
		style_entry (pass2_e);
		gtk_entry_set_visibility (GTK_ENTRY (pass2_e), FALSE);
		g_signal_connect (pass2_e, "activate", G_CALLBACK (resp_go), dlg);
		gtk_box_pack_start (GTK_BOX (box), pass2_e, FALSE, FALSE, 0);
	}

	/* error line (blank until needed) */
	err = make_label ("<span foreground='#e9897f' size='small'> </span>");
	gtk_box_pack_start (GTK_BOX (box), err, FALSE, FALSE, 0);

	/* buttons */
	btnbox = gtk_hbox_new (TRUE, 8);
	gtk_box_pack_start (GTK_BOX (box), btnbox, FALSE, FALSE, 6);

	go_btn = gtk_button_new_with_label (setup ? "Create & Enter" : "Unlock");
	style_primary (go_btn);
	g_signal_connect (go_btn, "clicked", G_CALLBACK (resp_go), dlg);
	gtk_box_pack_start (GTK_BOX (btnbox), go_btn, TRUE, TRUE, 0);

	if (!setup)
	{
		logout_btn = gtk_button_new_with_label ("Log Out");
		g_signal_connect (logout_btn, "clicked", G_CALLBACK (resp_logout), dlg);
		gtk_box_pack_start (GTK_BOX (btnbox), logout_btn, TRUE, TRUE, 0);
	}

	exit_btn = gtk_button_new_with_label ("Exit");
	g_signal_connect (exit_btn, "clicked", G_CALLBACK (resp_exit_cb), dlg);
	gtk_box_pack_start (GTK_BOX (btnbox), exit_btn, TRUE, TRUE, 0);

	gtk_widget_show_all (dlg);
	gtk_widget_hide (GTK_DIALOG (dlg)->action_area);	/* unused stock area */
	gtk_widget_grab_focus (pass_e);

	for (;;)
	{
		int r = gtk_dialog_run (GTK_DIALOG (dlg));

		if (r == RESP_EXIT || r == GTK_RESPONSE_DELETE_EVENT || r == GTK_RESPONSE_NONE)
		{
			gtk_widget_destroy (dlg);
			exit (0);
		}

		if (!setup && r == RESP_LOGOUT)
		{
			lock_forget ();
			g_free (saved_user);
			gtk_widget_destroy (dlg);
			goto restart;	/* no credentials now → setup wizard */
		}

		if (r != RESP_GO)
			continue;

		if (setup)
		{
			const char *u = gtk_entry_get_text (GTK_ENTRY (user_e));
			const char *p = gtk_entry_get_text (GTK_ENTRY (pass_e));
			const char *p2 = gtk_entry_get_text (GTK_ENTRY (pass2_e));

			if (!u || !*u)
			{
				set_error (err, "Choose a username.");
				continue;
			}
			if (!p || strlen (p) < 4)
			{
				set_error (err, "Password must be at least 4 characters.");
				continue;
			}
			if (strcmp (p, p2) != 0)
			{
				set_error (err, "Passwords don't match.");
				gtk_entry_set_text (GTK_ENTRY (pass2_e), "");
				continue;
			}
			lock_save (u, p);
			g_free (g_lock_user);
			g_lock_user = g_strdup (u);
			break;
		}
		else
		{
			const char *p = gtk_entry_get_text (GTK_ENTRY (pass_e));
			if (lock_verify (p))
			{
				g_free (g_lock_user);
				g_lock_user = g_strdup (saved_user ? saved_user : "");
				break;
			}
			set_error (err, "Wrong password. Try again.");
			gtk_entry_set_text (GTK_ENTRY (pass_e), "");
			gtk_widget_grab_focus (pass_e);
			continue;
		}
	}

	g_free (saved_user);
	gtk_widget_destroy (dlg);

	/* let the destroy actually paint away before the main window builds */
	while (gtk_events_pending ())
		gtk_main_iteration ();
}

/* ---- the gated loading splash (Neo flow: loading steps -> all green -> boom) */

#define SPLASH_STEPS 4

typedef struct
{
	GtkWidget *check[SPLASH_STEPS];	/* the ○/✔ mark for each step */
	GtkWidget *spin;				/* overall activity spinner */
	GtkWidget *ready;				/* final "Ready" line */
	int cosmetic;					/* next cosmetic step to tick */
	gboolean finishing;
} SplashState;

/* The live startup splash, so a server-connected event can fade it early. */
static GtkWidget *g_live_splash = NULL;

static const char *const splash_step_label[SPLASH_STEPS] = {
	"Unlocking your vault",
	"Loading preferences & themes",
	"Warming up the nicklist",
	"Connecting to IRC",
};

static void
splash_set_check (GtkWidget *l, gboolean done)
{
	gtk_label_set_markup (GTK_LABEL (l), done
		? "<span foreground='#86efac' weight='bold'>\342\234\224</span>"	/* green ✔ */
		: "<span foreground='#4a5061'>\342\227\213</span>");				/* dim ○ */
}

static gboolean
splash_destroy_cb (gpointer win)
{
	if (GTK_IS_WIDGET (win))
		gtk_widget_destroy (GTK_WIDGET (win));
	return G_SOURCE_REMOVE;
}

static void
splash_forget_cb (gpointer data, GObject *gone)
{
	(void) data;
	if ((GObject *) g_live_splash == gone)
		g_live_splash = NULL;
}

/* tick the cosmetic steps green, one every ~450ms (the "ok… ok… ok…" beat) */
static gboolean
splash_cosmetic_tick (gpointer win)
{
	SplashState *st;

	if (!GTK_IS_WIDGET (win))
		return G_SOURCE_REMOVE;
	st = g_object_get_data (G_OBJECT (win), "splash-state");
	if (!st || st->cosmetic >= SPLASH_STEPS - 1)	/* leave the connect step */
		return G_SOURCE_REMOVE;

	splash_set_check (st->check[st->cosmetic], TRUE);
	st->cosmetic++;
	return G_SOURCE_CONTINUE;
}

/* Called when a server registers: tick every step green, flip to "Ready",
 * then fade — so when the splash clears the main window is live ("boom"). */
void
cloudirc_splash_dismiss (void)
{
	SplashState *st;
	int i;

	if (!g_live_splash)
		return;
	st = g_object_get_data (G_OBJECT (g_live_splash), "splash-state");
	if (!st || st->finishing)
		return;
	st->finishing = TRUE;

	for (i = 0; i < SPLASH_STEPS; i++)
		splash_set_check (st->check[i], TRUE);	/* all green */
	if (st->spin)
		gtk_spinner_stop (GTK_SPINNER (st->spin));
	if (st->ready)
	{
		gtk_label_set_markup (GTK_LABEL (st->ready),
			"<span foreground='#86efac' weight='bold'>\342\234\224 Ready</span>");
		gtk_widget_show (st->ready);
	}

	/* linger a beat on the all-green state, then reveal the main window */
	g_timeout_add_full (G_PRIORITY_DEFAULT, 750, splash_destroy_cb,
						g_object_ref (g_live_splash), g_object_unref);
}

/* safety timer: force the all-green finish + reveal even if no connect lands */
static gboolean
splash_safety_cb (gpointer win)
{
	if (GTK_IS_WIDGET (win) && (GtkWidget *) win == g_live_splash)
		cloudirc_splash_dismiss ();
	return G_SOURCE_REMOVE;
}

/* full-bleed dark gradient for the whole-screen splash */
static gboolean
splash_bg_expose (GtkWidget *w, GdkEventExpose *e, gpointer d)
{
	cairo_t *cr = gdk_cairo_create (w->window);
	int W = w->allocation.width, H = w->allocation.height;
	cairo_pattern_t *g;

	g = cairo_pattern_create_linear (0, 0, 0, H);
	cairo_pattern_add_color_stop_rgb (g, 0.0, 0.085, 0.065, 0.150);
	cairo_pattern_add_color_stop_rgb (g, 1.0, 0.043, 0.047, 0.066);
	cairo_set_source (cr, g);
	cairo_paint (cr);
	cairo_pattern_destroy (g);

	g = cairo_pattern_create_radial (W * 0.5, H * 0.40, 0,
									 W * 0.5, H * 0.40, H * 0.6);
	cairo_pattern_add_color_stop_rgba (g, 0.0, 0.49, 0.83, 0.99, 0.10);
	cairo_pattern_add_color_stop_rgba (g, 1.0, 0, 0, 0, 0);
	cairo_set_source (cr, g);
	cairo_paint (cr);
	cairo_pattern_destroy (g);

	cairo_destroy (cr);
	return FALSE;
}

void
cloudirc_splash_show (void)
{
	GtkWidget *win, *bg, *outer, *box, *img, *title, *wm, *quote, *steps;
	SplashState *st;
	GdkPixbuf *logo;
	char *markup;
	int i;

	st = g_new0 (SplashState, 1);

	/* full-screen so it genuinely covers the main window until we're ready */
	win = gtk_window_new (GTK_WINDOW_POPUP);
	gtk_window_set_position (GTK_WINDOW (win), GTK_WIN_POS_CENTER_ALWAYS);
	gtk_window_set_decorated (GTK_WINDOW (win), FALSE);
	gtk_window_set_type_hint (GTK_WINDOW (win), GDK_WINDOW_TYPE_HINT_SPLASHSCREEN);
	gtk_window_set_keep_above (GTK_WINDOW (win), TRUE);
	gtk_window_fullscreen (GTK_WINDOW (win));
	gtk_widget_set_size_request (win, gdk_screen_width (), gdk_screen_height ());
	if (pix_hexchat)
		gtk_window_set_icon (GTK_WINDOW (win), pix_hexchat);

	bg = gtk_event_box_new ();
	gtk_widget_set_app_paintable (bg, TRUE);
	g_signal_connect (bg, "expose-event", G_CALLBACK (splash_bg_expose), NULL);
	gtk_container_add (GTK_CONTAINER (win), bg);

	/* centre the content card */
	outer = gtk_alignment_new (0.5, 0.5, 0, 0);
	gtk_container_add (GTK_CONTAINER (bg), outer);

	box = gtk_vbox_new (FALSE, 8);
	gtk_container_set_border_width (GTK_CONTAINER (box), 24);
	gtk_container_add (GTK_CONTAINER (outer), box);

	logo = ladybug_icon (96);
	img = gtk_image_new_from_pixbuf (logo);
	if (logo)
		g_object_unref (logo);
	gtk_box_pack_start (GTK_BOX (box), img, FALSE, FALSE, 2);

	title = make_label (
		"<span foreground='#eef0f6' size='xx-large' weight='bold'>Blackbug.IRC</span>");
	gtk_box_pack_start (GTK_BOX (box), title, FALSE, FALSE, 0);

	wm = make_label (
		"<span foreground='#8b93a7' size='small'>"
		"\320\262\342\204\223\316\261\302\242\320\272\320\262\317\205g.org \360\237\220\236</span>");
	gtk_box_pack_start (GTK_BOX (box), wm, FALSE, FALSE, 0);

	markup = g_markup_printf_escaped (
		"<span foreground='#7f8698' style='italic' size='small'>%s</span>", random_quote ());
	quote = make_label (markup);
	g_free (markup);
	gtk_box_pack_start (GTK_BOX (box), quote, FALSE, FALSE, 6);

	/* the loading steps — each ticks green ("ok… ok… ok…" then all green) */
	steps = gtk_vbox_new (FALSE, 4);
	gtk_box_pack_start (GTK_BOX (box), steps, FALSE, FALSE, 4);
	for (i = 0; i < SPLASH_STEPS; i++)
	{
		GtkWidget *row = gtk_hbox_new (FALSE, 8);
		GtkWidget *chk = gtk_label_new (NULL);
		GtkWidget *lbl;

		splash_set_check (chk, FALSE);
		gtk_widget_set_size_request (chk, 16, -1);
		st->check[i] = chk;

		markup = g_markup_printf_escaped (
			"<span foreground='#aab0c0' size='small'>%s</span>", splash_step_label[i]);
		lbl = gtk_label_new (NULL);
		gtk_label_set_markup (GTK_LABEL (lbl), markup);
		g_free (markup);
		gtk_misc_set_alignment (GTK_MISC (lbl), 0.0, 0.5);

		gtk_box_pack_start (GTK_BOX (row), chk, FALSE, FALSE, 0);
		gtk_box_pack_start (GTK_BOX (row), lbl, FALSE, FALSE, 0);
		gtk_box_pack_start (GTK_BOX (steps), row, FALSE, FALSE, 0);
	}

	/* overall spinner + final Ready line */
	{
		GtkWidget *frow = gtk_hbox_new (FALSE, 8);
		GtkWidget *align = gtk_alignment_new (0.5, 0.5, 0, 0);
		st->spin = gtk_spinner_new ();
		gtk_widget_set_size_request (st->spin, 14, 14);
		gtk_spinner_start (GTK_SPINNER (st->spin));
		gtk_box_pack_start (GTK_BOX (frow), st->spin, FALSE, FALSE, 0);
		st->ready = make_label (
			"<span foreground='#86efac' weight='bold'>\342\234\224 Ready</span>");
		gtk_box_pack_start (GTK_BOX (frow), st->ready, FALSE, FALSE, 0);
		gtk_container_add (GTK_CONTAINER (align), frow);
		gtk_box_pack_start (GTK_BOX (box), align, FALSE, FALSE, 6);
	}

	g_live_splash = win;
	g_object_set_data_full (G_OBJECT (win), "splash-state", st, g_free);
	g_object_weak_ref (G_OBJECT (win), splash_forget_cb, NULL);

	gtk_widget_show_all (win);
	gtk_widget_hide (st->ready);	/* shown only when all green */

	/* cosmetic "ok… ok… ok…" ticks; the final step waits for the real connect */
	g_timeout_add_full (G_PRIORITY_DEFAULT, 450, splash_cosmetic_tick,
						g_object_ref (win), g_object_unref);

	/* safety: if no server registers, go all-green and reveal anyway */
	g_timeout_add_full (G_PRIORITY_DEFAULT, 9000, splash_safety_cb,
						g_object_ref (win), g_object_unref);
}
