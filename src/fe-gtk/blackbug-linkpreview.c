/* CloudIRC / Blackbug.IRC — link preview cards (fork of HexChat). */

#include <string.h>
#include <stdlib.h>
#include <unistd.h>

#include <glib.h>
#include <glib/gstdio.h>
#include <gtk/gtk.h>
#include <gdk/gdkkeysyms.h>

#include "../common/hexchat.h"
#include "../common/hexchatc.h"	/* current_sess */
#include "../common/fe.h"
#include "../common/text.h"	/* PrintTextf — in-channel preview lines */
#include "fe-gtk.h"
#include "maingui.h"
#include "blackbug-linkpreview.h"
#include "blackbug-icons.h"

/* only one card at a time; a generation counter lets a late fetch for an old
 * url discard itself if the card has since been replaced/closed */
static GtkWidget *lp_card = NULL;
static guint lp_gen = 0;

typedef struct
{
	guint gen;
	char *url;
	char *html_path;	/* fetched page */
	char *img_path;		/* fetched og:image (2nd stage) */
	GtkWidget *img_slot;	/* where the thumbnail lands */
	gboolean big;		/* Blackbug: direct image link -> show a large preview */
} LpCtx;

static void
lp_ctx_free (LpCtx *c)
{
	if (!c)
		return;
	if (c->html_path) { g_unlink (c->html_path); g_free (c->html_path); }
	if (c->img_path)  { g_unlink (c->img_path);  g_free (c->img_path);  }
	g_free (c->url);
	g_free (c);
}

/* minimal HTML entity decode, in place */
static void
lp_unescape (char *s)
{
	char *o = s;
	while (*s)
	{
		if (*s == '&')
		{
			if (!g_ascii_strncasecmp (s, "&amp;", 5))  { *o++ = '&'; s += 5; continue; }
			if (!g_ascii_strncasecmp (s, "&quot;", 6)) { *o++ = '"'; s += 6; continue; }
			if (!g_ascii_strncasecmp (s, "&#39;", 5))  { *o++ = '\''; s += 5; continue; }
			if (!g_ascii_strncasecmp (s, "&apos;", 6)) { *o++ = '\''; s += 6; continue; }
			if (!g_ascii_strncasecmp (s, "&lt;", 4))   { *o++ = '<'; s += 4; continue; }
			if (!g_ascii_strncasecmp (s, "&gt;", 4))   { *o++ = '>'; s += 4; continue; }
		}
		*o++ = *s++;
	}
	*o = 0;
}

/* pull the content of <meta property="og:X" content="..."> (either attr order) */
static char *
lp_meta (const char *html, const char *prop)
{
	const char *p = html;
	int plen = strlen (prop);

	while ((p = strstr (p, "<meta")) != NULL)
	{
		const char *tag_end = strchr (p, '>');
		const char *q;
		if (!tag_end)
			break;
		/* does this tag name our property? (property= or name=) */
		q = g_strstr_len (p, tag_end - p, prop);
		if (q && (q[-1] == '"' || q[-1] == '\'') && q[plen] == q[-1])
		{
			const char *c = g_strstr_len (p, tag_end - p, "content=");
			if (c)
			{
				char quote;
				const char *v;
				c += 8;
				quote = *c;
				if (quote == '"' || quote == '\'')
				{
					v = c + 1;
					c = strchr (v, quote);
					if (c && c > v)
					{
						char *out = g_strndup (v, c - v);
						lp_unescape (out);
						return out;
					}
				}
			}
		}
		p = tag_end + 1;
	}
	return NULL;
}

static char *
lp_title (const char *html)
{
	const char *a = strstr (html, "<title");
	const char *b;
	if (a)
	{
		a = strchr (a, '>');
		if (a)
		{
			a++;
			b = strstr (a, "</title>");
			if (b && b > a)
			{
				char *out = g_strndup (a, b - a);
				g_strstrip (out);
				lp_unescape (out);
				return out;
			}
		}
	}
	return NULL;
}

static void
lp_card_dismiss (GtkWidget *w, gpointer d)
{
	lp_gen++;	/* invalidate any in-flight fetch */
	if (lp_card)
	{
		gtk_widget_destroy (lp_card);
		lp_card = NULL;
	}
}

static gboolean
lp_card_click (GtkWidget *w, GdkEventButton *ev, gpointer url)
{
	if (ev->button == 1)
		fe_open_url ((const char *) url);
	return FALSE;
}

/* Esc dismisses the card */
static gboolean
lp_card_key (GtkWidget *w, GdkEventKey *ev, gpointer d)
{
	if (ev->keyval == GDK_KEY_Escape)
	{
		lp_card_dismiss (NULL, NULL);
		return TRUE;
	}
	return FALSE;
}

/* 2nd stage: the og:image download finished */
static void
lp_img_done (GPid pid, gint status, gpointer data)
{
	LpCtx *c = data;

	g_spawn_close_pid (pid);
	if (c->gen == lp_gen && lp_card && c->img_path && c->img_slot)
	{
		int sz = c->big ? 280 : 96;	/* direct images get a big inline-style preview */
		GdkPixbuf *pix = gdk_pixbuf_new_from_file_at_scale (c->img_path, sz, sz, TRUE, NULL);
		if (pix)
		{
			gtk_image_set_from_pixbuf (GTK_IMAGE (c->img_slot), pix);
			g_object_unref (pix);
			gtk_widget_show (c->img_slot);
		}
	}
	lp_ctx_free (c);
}

static void
lp_fetch_image (LpCtx *c, const char *img_url)
{
	char *argv[12];
	int fd, i = 0;
	GPid pid;
	GError *err = NULL;

	fd = g_file_open_tmp ("blackbug-lp-img-XXXXXX", &c->img_path, NULL);
	if (fd < 0)
		return;
	close (fd);

	argv[i++] = "curl";
	argv[i++] = "-sL";
	argv[i++] = "--max-time"; argv[i++] = "8";
	argv[i++] = "--max-filesize"; argv[i++] = "3000000";
	argv[i++] = "-A"; argv[i++] = "Mozilla/5.0 Blackbug.IRC";
	argv[i++] = "-o"; argv[i++] = c->img_path;
	argv[i++] = (char *) img_url;
	argv[i] = NULL;

	if (!g_spawn_async (NULL, argv, NULL,
						G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD,
						NULL, NULL, &pid, &err))
	{
		if (err) g_error_free (err);
		return;
	}
	/* note: the (char*)img_url must outlive the fetch; caller passes an owned
	 * copy stored nowhere else, so free happens via a copy below */
	g_child_watch_add (pid, lp_img_done, c);
}

/* build the card. loading=TRUE shows an immediate "fetching…" placeholder
 * (title/desc/site are ignored then). */
static void
lp_build_card (LpCtx *c, char *title, char *desc, char *site, gboolean loading)
{
	GtkWidget *frame, *hbox, *vbox, *lbl, *xbtn, *xb_hbox;
	GdkPixbuf *xpix;
	char *markup;

	if (lp_card)
	{
		gtk_widget_destroy (lp_card);
		lp_card = NULL;
	}

	lp_card = gtk_window_new (GTK_WINDOW_TOPLEVEL);
	gtk_window_set_decorated (GTK_WINDOW (lp_card), FALSE);
	gtk_window_set_type_hint (GTK_WINDOW (lp_card), GDK_WINDOW_TYPE_HINT_UTILITY);
	gtk_window_set_resizable (GTK_WINDOW (lp_card), FALSE);
	gtk_window_set_title (GTK_WINDOW (lp_card), "Link preview");
	/* Blackbug: never steal focus or a taskbar slot — auto-previews must not
	 * interrupt what you're doing (this is why the card can pop automatically). */
	gtk_window_set_accept_focus (GTK_WINDOW (lp_card), FALSE);
	gtk_window_set_focus_on_map (GTK_WINDOW (lp_card), FALSE);
	gtk_window_set_skip_taskbar_hint (GTK_WINDOW (lp_card), TRUE);
	gtk_window_set_skip_pager_hint (GTK_WINDOW (lp_card), TRUE);
	if (parent_window)
		gtk_window_set_transient_for (GTK_WINDOW (lp_card), GTK_WINDOW (parent_window));
	gtk_window_set_position (GTK_WINDOW (lp_card), GTK_WIN_POS_NONE);
	gtk_container_set_border_width (GTK_CONTAINER (lp_card), 1);
	/* Esc closes */
	g_signal_connect (G_OBJECT (lp_card), "key-press-event",
							G_CALLBACK (lp_card_key), NULL);

	/* the whole card is clickable -> open the link */
	frame = gtk_event_box_new ();
	gtk_container_add (GTK_CONTAINER (lp_card), frame);
	g_signal_connect (G_OBJECT (frame), "button-press-event",
							G_CALLBACK (lp_card_click), c->url);

	hbox = gtk_hbox_new (FALSE, 8);
	gtk_container_set_border_width (GTK_CONTAINER (hbox), 8);
	gtk_container_add (GTK_CONTAINER (frame), hbox);

	/* thumbnail slot (filled when og:image lands) */
	c->img_slot = gtk_image_new ();
	gtk_box_pack_start (GTK_BOX (hbox), c->img_slot, FALSE, FALSE, 0);

	vbox = gtk_vbox_new (FALSE, 2);
	gtk_box_pack_start (GTK_BOX (hbox), vbox, TRUE, TRUE, 0);

	/* title (bold) */
	lbl = gtk_label_new (NULL);
	markup = g_markup_printf_escaped (
		"<span size='large' weight='bold'>%s</span>",
		loading ? _("Link preview") : (title && title[0] ? title : c->url));
	gtk_label_set_markup (GTK_LABEL (lbl), markup);
	g_free (markup);
	gtk_misc_set_alignment (GTK_MISC (lbl), 0.0, 0.0);
	gtk_label_set_line_wrap (GTK_LABEL (lbl), TRUE);
	gtk_label_set_max_width_chars (GTK_LABEL (lbl), 46);
	gtk_box_pack_start (GTK_BOX (vbox), lbl, FALSE, FALSE, 0);

	if (loading || (desc && desc[0]))
	{
		GtkWidget *d = gtk_label_new (NULL);
		char *m = g_markup_printf_escaped ("<span size='small'%s>%s</span>",
			loading ? " foreground='#8b93a7'" : "",
			loading ? _("Fetching preview…") : desc);
		gtk_label_set_markup (GTK_LABEL (d), m);
		g_free (m);
		gtk_misc_set_alignment (GTK_MISC (d), 0.0, 0.0);
		gtk_label_set_line_wrap (GTK_LABEL (d), TRUE);
		gtk_label_set_max_width_chars (GTK_LABEL (d), 50);
		gtk_box_pack_start (GTK_BOX (vbox), d, FALSE, FALSE, 0);
	}

	{
		GtkWidget *u = gtk_label_new (NULL);
		char *full = g_markup_printf_escaped (
			"<span size='small' foreground='#8b93a7'>%s%s</span>",
			(!loading && site && site[0]) ? site : "",
			(!loading && site && site[0]) ? "  ·  " : "");
		char *withurl = g_markup_printf_escaped (
			"<span size='small' foreground='#8b93a7'>%s</span>", c->url);
		gtk_label_set_markup (GTK_LABEL (u), withurl);
		g_free (full); g_free (withurl);
		gtk_misc_set_alignment (GTK_MISC (u), 0.0, 0.0);
		gtk_label_set_ellipsize (GTK_LABEL (u), PANGO_ELLIPSIZE_END);
		gtk_label_set_max_width_chars (GTK_LABEL (u), 50);
		gtk_box_pack_start (GTK_BOX (vbox), u, FALSE, FALSE, 0);
	}

	/* close "x" top-right — a line icon, matching the rest of the UI */
	xb_hbox = gtk_vbox_new (FALSE, 0);
	xbtn = gtk_button_new ();
	gtk_button_set_relief (GTK_BUTTON (xbtn), GTK_RELIEF_NONE);
	gtk_widget_set_tooltip_text (xbtn, _("Dismiss (Esc)"));
	xpix = blackbug_close_icon (14);
	if (xpix)
	{
		GtkWidget *xi = gtk_image_new_from_pixbuf (xpix);
		g_object_unref (xpix);
		gtk_container_add (GTK_CONTAINER (xbtn), xi);
	}
	g_signal_connect (G_OBJECT (xbtn), "clicked",
							G_CALLBACK (lp_card_dismiss), NULL);
	gtk_box_pack_start (GTK_BOX (xb_hbox), xbtn, FALSE, FALSE, 0);
	gtk_box_pack_start (GTK_BOX (hbox), xb_hbox, FALSE, FALSE, 0);

	gtk_widget_show_all (lp_card);
	gtk_widget_hide (c->img_slot);	/* until an image arrives */

	/* dock bottom-right of the main window, so it never lands over the chat
	 * you're reading and never in screen centre */
	if (parent_window)
	{
		gint px = 0, py = 0, pw = 0, ph = 0, cw = 0, ch = 0;
		gtk_window_get_position (GTK_WINDOW (parent_window), &px, &py);
		gtk_window_get_size (GTK_WINDOW (parent_window), &pw, &ph);
		gtk_window_get_size (GTK_WINDOW (lp_card), &cw, &ch);
		gtk_window_move (GTK_WINDOW (lp_card),
						 px + pw - cw - 20, py + ph - ch - 20);
	}
}

/* 1st stage: the page download finished */
static void
lp_html_done (GPid pid, gint status, gpointer data)
{
	LpCtx *c = data;
	char *html = NULL;
	gsize len = 0;
	char *title = NULL, *desc = NULL, *site = NULL, *img = NULL;

	g_spawn_close_pid (pid);

	if (c->gen != lp_gen)	/* a newer request (or a dismiss) superseded us */
	{
		lp_ctx_free (c);
		return;
	}

	if (c->html_path &&
		 g_file_get_contents (c->html_path, &html, &len, NULL) && html)
	{
		/* cap parsing to the head-ish region */
		if (len > 200000)
			html[200000] = 0;
		title = lp_meta (html, "og:title");
		if (!title)
			title = lp_title (html);
		desc = lp_meta (html, "og:description");
		site = lp_meta (html, "og:site_name");
		img  = lp_meta (html, "og:image");
	}

	/* Blackbug: show the preview as a line INSIDE the channel — no floating card
	 * to cover the view or get stuck, and the title/info is right there to read. */
	{
		session *sess = current_sess;
		if (sess)
		{
			char *p = strstr (c->url, "://");
			char *host = p ? p + 3 : c->url;
			char *slash = strchr (host, '/');
			char *dom = slash ? g_strndup (host, (gsize) (slash - host)) : g_strdup (host);

			if (title && title[0] && desc && desc[0])
			{
				char d[140];
				g_strlcpy (d, desc, sizeof d);
				PrintTextf (sess, "\0038\342\206\227 link\017 \0039%s\017  \0038%s\017  \0037%s\017",
							title, dom, d);
			}
			else if (title && title[0])
				PrintTextf (sess, "\0038\342\206\227 link\017 \0039%s\017  \0038%s\017", title, dom);
			else
				PrintTextf (sess, "\0038\342\206\227 link\017 \0032%s\017  \0038%s\017", c->url, dom);
			g_free (dom);
		}
	}

	g_free (title);
	g_free (desc);
	g_free (site);
	g_free (img);
	g_free (html);
	lp_ctx_free (c);
}

void
blackbug_linkpreview_show (const char *url)
{
	LpCtx *c;
	char *argv[14];
	int fd, i = 0;
	GPid pid;
	GError *err = NULL;

	if (!url || (strncmp (url, "http://", 7) && strncmp (url, "https://", 8)))
		return;

	lp_gen++;	/* a new request invalidates older in-flight fetches */

	c = g_new0 (LpCtx, 1);
	c->gen = lp_gen;
	c->url = g_strdup (url);

	/* Blackbug: a DIRECT image link — skip HTML parsing, just thumbnail it */
	{
		const char *q = strpbrk (url, "?#");
		gsize len = q ? (gsize) (q - url) : strlen (url);
		static const char *const ext[] = {
			".png", ".jpg", ".jpeg", ".gif", ".webp", ".bmp", ".svg", NULL };
		int k;
		for (k = 0; ext[k]; k++)
		{
			gsize el = strlen (ext[k]);
			if (len >= el && !g_ascii_strncasecmp (url + len - el, ext[k], el))
			{
				const char *base = strrchr (url, '/');
				const char *start = base ? base + 1 : url;
				gsize tlen = (q && q > start) ? (gsize) (q - start) : strlen (start);
				char *title = g_strndup (start, tlen);
				if (current_sess)
				{
					char *pp = strstr (url, "://");
					char *host = pp ? pp + 3 : (char *) url;
					char *sl = strchr (host, '/');
					char *dom = sl ? g_strndup (host, (gsize) (sl - host)) : g_strdup (host);
					PrintTextf (current_sess,
						"\0038\342\206\227 image\017 \0039%s\017  \0038%s\017",
						title[0] ? title : "image", dom);
					g_free (dom);
				}
				g_free (title);
				lp_ctx_free (c);
				return;
			}
		}
	}

	fd = g_file_open_tmp ("blackbug-lp-XXXXXX.html", &c->html_path, NULL);
	if (fd < 0)
	{
		lp_ctx_free (c);
		return;
	}
	close (fd);

	/* no shell: argv array, generic UA, strict limits — never leaks identity */
	argv[i++] = "curl";
	argv[i++] = "-sL";
	argv[i++] = "--max-time"; argv[i++] = "10";
	argv[i++] = "--max-filesize"; argv[i++] = "2000000";
	argv[i++] = "-A"; argv[i++] = "Mozilla/5.0 Blackbug.IRC";
	argv[i++] = "-o"; argv[i++] = c->html_path;
	argv[i++] = c->url;
	argv[i] = NULL;

	if (!g_spawn_async (NULL, argv, NULL,
						G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD,
						NULL, NULL, &pid, &err))
	{
		if (err) g_error_free (err);
		lp_ctx_free (c);
		return;
	}

	/* no placeholder card — the preview prints inline when the fetch lands */
	g_child_watch_add (pid, lp_html_done, c);
}

/* Blackbug: automatic preview entry point. Dedups the same URL so a reprinted
 * line (or the same link mentioned twice) doesn't re-fetch. Called from the
 * live message path; the card itself never steals focus. */
void
blackbug_linkpreview_auto (const char *url)
{
	static char *last = NULL;

	if (!url || !url[0])
		return;
	if (last && !strcmp (last, url))
		return;
	g_free (last);
	last = g_strdup (url);
	blackbug_linkpreview_show (url);
}
