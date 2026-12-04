/* CloudIRC / Blackbug.IRC — IRCCloud avatar pipeline (fork of HexChat). */

#include <math.h>
#include <string.h>
#include <stdint.h>

#include <glib.h>
#include <glib/gstdio.h>
#include <gtk/gtk.h>
#include <cairo.h>

#include "../common/hexchat.h"
#include "../common/cfgfiles.h"	/* get_xdir() */
#include "cloudirc-avatar.h"

/* uid -> GdkPixbuf (owned here) */
static GHashTable *avatar_cache;
/* uid -> GList* of pending Waiter (fetch in flight, callbacks to fire) */
static GHashTable *avatar_pending;

typedef struct
{
	CloudircAvatarCb cb;
	gpointer user;
} Waiter;

typedef struct
{
	char *uid;
	char *tmp_path;		/* download target (.part) */
	char *final_path;	/* cache file */
} FetchCtx;

static void
ensure_tables (void)
{
	if (!avatar_cache)
		avatar_cache = g_hash_table_new_full (g_str_hash, g_str_equal,
											  g_free, g_object_unref);
	if (!avatar_pending)
		avatar_pending = g_hash_table_new_full (g_str_hash, g_str_equal,
											   g_free, NULL);
}

/* casefolded nick -> uid (last seen); both owned */
static GHashTable *nick_uids;

void
cloudirc_avatar_note_nick (const char *nick, const char *uid)
{
	char *key;

	if (!nick || !nick[0] || !uid || !uid[0])
		return;
	if (!nick_uids)
		nick_uids = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, g_free);
	key = g_ascii_strdown (nick, -1);
	g_hash_table_replace (nick_uids, key, g_strdup (uid));
}

char *
cloudirc_avatar_nick_uid (const char *nick)
{
	char *key, *uid = NULL;
	const char *v;

	if (!nick || !nick[0] || !nick_uids)
		return NULL;
	key = g_ascii_strdown (nick, -1);
	v = g_hash_table_lookup (nick_uids, key);
	if (v)
		uid = g_strdup (v);
	g_free (key);
	return uid;
}

/* nick+size -> generated letter-avatar pixbuf (owned here) */
static GHashTable *letter_cache;

/* ARGB32 cairo surface -> straight-alpha RGBA GdkPixbuf (GTK2 has no helper) */
static GdkPixbuf *
surface_to_pixbuf (cairo_surface_t *s)
{
	int w, h, stride, x, y, pstride;
	unsigned char *data, *pix;
	GdkPixbuf *pb;

	cairo_surface_flush (s);
	w = cairo_image_surface_get_width (s);
	h = cairo_image_surface_get_height (s);
	stride = cairo_image_surface_get_stride (s);
	data = cairo_image_surface_get_data (s);

	pb = gdk_pixbuf_new (GDK_COLORSPACE_RGB, TRUE, 8, w, h);
	pstride = gdk_pixbuf_get_rowstride (pb);
	pix = gdk_pixbuf_get_pixels (pb);

	for (y = 0; y < h; y++)
	{
		uint32_t *src = (uint32_t *) (data + y * stride);
		unsigned char *dst = pix + y * pstride;
		for (x = 0; x < w; x++, dst += 4)
		{
			uint32_t p = src[x];
			unsigned a = (p >> 24) & 0xff;
			unsigned r = (p >> 16) & 0xff;
			unsigned g = (p >> 8) & 0xff;
			unsigned b = p & 0xff;
			if (a > 0 && a < 255)
			{
				r = r * 255 / a; g = g * 255 / a; b = b * 255 / a;
			}
			dst[0] = r; dst[1] = g; dst[2] = b; dst[3] = a;
		}
	}
	return pb;
}

/* HSL -> RGB (h in [0,1), s,l in [0,1]) */
static void
hsl_rgb (double h, double s, double l, double *r, double *g, double *b)
{
	double q = l < 0.5 ? l * (1 + s) : l + s - l * s;
	double p = 2 * l - q;
	double t[3], *o[3];
	int i;

	t[0] = h + 1.0 / 3; t[1] = h; t[2] = h - 1.0 / 3;
	o[0] = r; o[1] = g; o[2] = b;
	for (i = 0; i < 3; i++)
	{
		double c = t[i];
		if (c < 0) c += 1; if (c > 1) c -= 1;
		if (c < 1.0 / 6)      *o[i] = p + (q - p) * 6 * c;
		else if (c < 1.0 / 2) *o[i] = q;
		else if (c < 2.0 / 3) *o[i] = p + (q - p) * (2.0 / 3 - c) * 6;
		else                  *o[i] = p;
	}
}

GdkPixbuf *
cloudirc_letter_avatar (const char *nick, int size)
{
	char *key;
	GdkPixbuf *cached, *pb;
	cairo_surface_t *s;
	cairo_t *cr;
	guint hash = 5381;
	const char *n;
	double hue, r, g, b, cx;
	gunichar uc;
	char letter[8];
	int ll;
	cairo_text_extents_t ext;

	if (!nick || !nick[0])
		return NULL;

	if (!letter_cache)
		letter_cache = g_hash_table_new_full (g_str_hash, g_str_equal,
											  g_free, g_object_unref);
	key = g_strdup_printf ("%d:%s", size, nick);
	cached = g_hash_table_lookup (letter_cache, key);
	if (cached)
	{
		g_free (key);
		return g_object_ref (cached);
	}

	/* djb2 hash -> hue */
	for (n = nick; *n; n++)
		hash = ((hash << 5) + hash) + (guchar) *n;
	hue = (hash % 360) / 360.0;
	hsl_rgb (hue, 0.55, 0.52, &r, &g, &b);

	/* first UTF-8 character, uppercased */
	uc = g_utf8_get_char (nick);
	uc = g_unichar_toupper (uc);
	ll = g_unichar_to_utf8 (uc, letter);
	letter[ll] = 0;

	s = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, size, size);
	cr = cairo_create (s);
	cx = size / 2.0;

	/* coloured disc */
	cairo_arc (cr, cx, cx, cx - 0.5, 0, 2 * G_PI);
	cairo_set_source_rgb (cr, r, g, b);
	cairo_fill (cr);

	/* initial, white */
	cairo_select_font_face (cr, "Sans", CAIRO_FONT_SLANT_NORMAL,
							CAIRO_FONT_WEIGHT_BOLD);
	cairo_set_font_size (cr, size * 0.56);
	cairo_set_source_rgb (cr, 1, 1, 1);
	cairo_text_extents (cr, letter, &ext);
	cairo_move_to (cr, cx - (ext.width / 2 + ext.x_bearing),
					   cx - (ext.height / 2 + ext.y_bearing));
	cairo_show_text (cr, letter);
	cairo_destroy (cr);

	pb = surface_to_pixbuf (s);
	cairo_surface_destroy (s);

	g_hash_table_insert (letter_cache, key, g_object_ref (pb));
	return pb;
}

GdkPixbuf *
cloudirc_avatar_for_nick (const char *nick, int size)
{
	char *uid = cloudirc_avatar_nick_uid (nick);
	GdkPixbuf *full;

	if (uid)
	{
		ensure_tables ();
		full = g_hash_table_lookup (avatar_cache, uid);	/* cached photo? */
		g_free (uid);
		if (full)
			return cloudirc_avatar_circular (full, size);
	}
	/* no IRCCloud photo: fall back to a generated letter avatar (like Neo) */
	return cloudirc_letter_avatar (nick, size);
}

GdkPixbuf *
cloudirc_avatar_circular (GdkPixbuf *src, int size)
{
	GdkPixbuf *scaled, *out;
	int w, h, rowstride, nch, x, y;
	guchar *base;
	double cx, cy, r;

	if (!src || size < 2)
		return NULL;

	scaled = gdk_pixbuf_scale_simple (src, size, size, GDK_INTERP_BILINEAR);
	if (!scaled)
		return NULL;
	/* guarantee an alpha channel to mask into */
	out = gdk_pixbuf_add_alpha (scaled, FALSE, 0, 0, 0);
	g_object_unref (scaled);
	if (!out)
		return NULL;

	w = gdk_pixbuf_get_width (out);
	h = gdk_pixbuf_get_height (out);
	rowstride = gdk_pixbuf_get_rowstride (out);
	nch = gdk_pixbuf_get_n_channels (out);	/* 4 after add_alpha */
	base = gdk_pixbuf_get_pixels (out);
	cx = (w - 1) / 2.0;
	cy = (h - 1) / 2.0;
	r = ((w < h ? w : h) / 2.0) - 0.5;

	for (y = 0; y < h; y++)
	{
		guchar *p = base + y * rowstride;
		for (x = 0; x < w; x++, p += nch)
		{
			double dx = x - cx, dy = y - cy;
			double edge = r - sqrt (dx * dx + dy * dy);	/* >0 inside */
			if (edge <= -1.0)
				p[3] = 0;				/* fully outside */
			else if (edge < 1.0)		/* 1px anti-aliased rim */
				p[3] = (guchar) (p[3] * ((edge + 1.0) / 2.0));
			/* else fully inside: keep alpha */
		}
	}
	return out;
}

char *
cloudirc_irccloud_uid (const char *ident)
{
	const char *p;
	const char *d;

	if (!ident)
		return NULL;
	while (*ident == ' ' || *ident == '~')	/* trim leading spaces / ~ */
		ident++;

	/* case-insensitive "uid" or "sid" prefix */
	if (g_ascii_strncasecmp (ident, "uid", 3) == 0
		|| g_ascii_strncasecmp (ident, "sid", 3) == 0)
		p = ident + 3;
	else
		return NULL;

	if (!*p)
		return NULL;
	for (d = p; *d; d++)
		if (*d < '0' || *d > '9')
			return NULL;	/* must be all digits after the prefix */
	if ((d - p) > 20)
		return NULL;

	return g_strdup (p);
}

static char *
avatar_cache_path (const char *uid)
{
	char *dir = g_build_filename (get_xdir (), "avatars", NULL);
	char *path;

	g_mkdir_with_parents (dir, 0700);
	path = g_build_filename (dir, uid, NULL);
	g_free (dir);
	return path;
}

/* load a file into a pixbuf, store it in the cache, fire + free the waiters */
static void
finish_fetch (const char *uid, const char *path)
{
	GdkPixbuf *pix = NULL;
	GList *waiters, *l;

	if (path)
		pix = gdk_pixbuf_new_from_file (path, NULL);	/* NULL on bad/again */

	if (pix)
		g_hash_table_insert (avatar_cache, g_strdup (uid), pix);	/* owns pix */

	waiters = g_hash_table_lookup (avatar_pending, uid);
	for (l = waiters; l; l = l->next)
	{
		Waiter *w = l->data;
		if (w->cb)
			w->cb (uid, pix, w->user);
		g_free (w);
	}
	g_list_free (waiters);
	g_hash_table_remove (avatar_pending, uid);	/* key freed by table */
}

static void
fetch_ctx_free (FetchCtx *fc)
{
	g_free (fc->uid);
	g_free (fc->tmp_path);
	g_free (fc->final_path);
	g_free (fc);
}

static void
on_curl_exit (GPid pid, gint status, gpointer data)
{
	FetchCtx *fc = data;
	gboolean ok;

	g_spawn_close_pid (pid);

	ok = g_spawn_check_exit_status (status, NULL)
		&& g_file_test (fc->tmp_path, G_FILE_TEST_EXISTS);

	if (ok)
	{
		/* atomically move the completed download into place */
		if (g_rename (fc->tmp_path, fc->final_path) != 0)
			ok = FALSE;
	}
	if (!ok)
		g_unlink (fc->tmp_path);

	finish_fetch (fc->uid, ok ? fc->final_path : NULL);
	fetch_ctx_free (fc);
}

/* kick off an async curl download of the avatar to the cache dir */
static gboolean
start_fetch (const char *uid)
{
	FetchCtx *fc;
	char *url, *final_path, *tmp_path;
	char *argv[8];
	GPid pid;
	GError *err = NULL;

	final_path = avatar_cache_path (uid);
	tmp_path = g_strconcat (final_path, ".part", NULL);
	url = g_strconcat ("https://www.irccloud.com/avatar-redirect/", uid, NULL);

	argv[0] = "curl";
	argv[1] = "-sfL";		/* silent, fail on http error, follow redirects */
	argv[2] = "--max-time";
	argv[3] = "20";
	argv[4] = "-o";
	argv[5] = tmp_path;
	argv[6] = url;
	argv[7] = NULL;

	if (!g_spawn_async (NULL, argv, NULL,
						G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD,
						NULL, NULL, &pid, &err))
	{
		g_clear_error (&err);
		g_free (final_path);
		g_free (tmp_path);
		g_free (url);
		return FALSE;
	}

	fc = g_new0 (FetchCtx, 1);
	fc->uid = g_strdup (uid);
	fc->tmp_path = tmp_path;
	fc->final_path = final_path;
	g_free (url);

	g_child_watch_add (pid, on_curl_exit, fc);
	return TRUE;
}

GdkPixbuf *
cloudirc_avatar_get (const char *uid, CloudircAvatarCb cb, gpointer user)
{
	GdkPixbuf *pix;
	char *path;
	Waiter *w;
	GList *waiters;

	if (!uid || !*uid)
		return NULL;
	ensure_tables ();

	/* 1) in-memory */
	pix = g_hash_table_lookup (avatar_cache, uid);
	if (pix)
		return pix;

	/* 2) on disk (from a previous run) — load synchronously, it's local + small */
	path = avatar_cache_path (uid);
	if (g_file_test (path, G_FILE_TEST_EXISTS))
	{
		pix = gdk_pixbuf_new_from_file (path, NULL);
		if (pix)
		{
			g_hash_table_insert (avatar_cache, g_strdup (uid), pix);
			g_free (path);
			return pix;
		}
		g_unlink (path);	/* corrupt — refetch */
	}
	g_free (path);

	/* 3) register the caller, then fetch if not already in flight */
	w = g_new0 (Waiter, 1);
	w->cb = cb;
	w->user = user;
	waiters = g_hash_table_lookup (avatar_pending, uid);
	if (waiters == NULL)
	{
		/* first requester for this uid: insert list, then start the download */
		g_hash_table_insert (avatar_pending, g_strdup (uid),
							 g_list_append (NULL, w));
		if (!start_fetch (uid))
			finish_fetch (uid, NULL);	/* curl missing: fail the waiters now */
	}
	else
	{
		/* a fetch is already running; appending to the non-empty list keeps the
		 * same head pointer, so the table value stays valid (head unchanged) */
		waiters = g_list_append (waiters, w);
		(void) waiters;
	}
	return NULL;
}
