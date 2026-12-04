/* CloudIRC / Blackbug.IRC — minimalist line icons (fork of HexChat). */

#include <stdint.h>

#include <cairo.h>
#include <gtk/gtk.h>

#include "pixmaps.h"
#include "cloudirc-icons.h"

#define ICON_PX 16

/* convert a cairo ARGB32 (premultiplied, native-endian) surface to a GdkPixbuf
 * (straight RGBA) — GTK2 has no gdk_pixbuf_get_from_surface */
static GdkPixbuf *
surface_to_pixbuf (cairo_surface_t *s)
{
	int w, h, stride, x, y;
	unsigned char *data;
	GdkPixbuf *pb;
	int pstride;
	unsigned char *pix;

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
			if (a > 0 && a < 255)	/* un-premultiply */
			{
				r = r * 255 / a;
				g = g * 255 / a;
				b = b * 255 / a;
			}
			dst[0] = r; dst[1] = g; dst[2] = b; dst[3] = a;
		}
	}
	return pb;
}

typedef void (*DrawFn) (cairo_t *cr, double s);

static GdkPixbuf *
line_icon (double r, double g, double b, DrawFn draw)
{
	cairo_surface_t *s = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, ICON_PX, ICON_PX);
	cairo_t *cr = cairo_create (s);
	GdkPixbuf *pb;

	cairo_set_line_width (cr, 1.7);
	cairo_set_line_cap (cr, CAIRO_LINE_CAP_ROUND);
	cairo_set_line_join (cr, CAIRO_LINE_JOIN_ROUND);
	cairo_set_source_rgb (cr, r, g, b);
	draw (cr, (double) ICON_PX);
	cairo_destroy (cr);

	pb = surface_to_pixbuf (s);
	cairo_surface_destroy (s);
	return pb;
}

/* a filled dot for userlist status (conventional mode colours, soft + modern) */
static GdkPixbuf *
dot_icon (double r, double g, double b)
{
	cairo_surface_t *s = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, ICON_PX, ICON_PX);
	cairo_t *cr = cairo_create (s);
	GdkPixbuf *pb;
	double c = ICON_PX / 2.0;

	cairo_arc (cr, c, c, ICON_PX * 0.30, 0, 2 * G_PI);
	cairo_set_source_rgb (cr, r, g, b);
	cairo_fill_preserve (cr);
	/* subtle darker rim for definition */
	cairo_set_source_rgba (cr, 0, 0, 0, 0.18);
	cairo_set_line_width (cr, 1.0);
	cairo_stroke (cr);
	cairo_destroy (cr);

	pb = surface_to_pixbuf (s);
	cairo_surface_destroy (s);
	return pb;
}

/* ---- draw callbacks (coords normalised by s = icon size) ---- */

static void
draw_hash (cairo_t *cr, double s)	/* channel: # */
{
	cairo_move_to (cr, 0.40 * s, 0.18 * s); cairo_line_to (cr, 0.32 * s, 0.82 * s);
	cairo_move_to (cr, 0.66 * s, 0.18 * s); cairo_line_to (cr, 0.58 * s, 0.82 * s);
	cairo_move_to (cr, 0.20 * s, 0.38 * s); cairo_line_to (cr, 0.80 * s, 0.38 * s);
	cairo_move_to (cr, 0.18 * s, 0.62 * s); cairo_line_to (cr, 0.78 * s, 0.62 * s);
	cairo_stroke (cr);
}

static void
draw_globe (cairo_t *cr, double s)	/* server: globe */
{
	double c = s / 2.0, r = s * 0.33;
	cairo_arc (cr, c, c, r, 0, 2 * G_PI);
	cairo_stroke (cr);
	/* equator */
	cairo_move_to (cr, c - r, c); cairo_line_to (cr, c + r, c);
	cairo_stroke (cr);
	/* meridian (vertical ellipse) */
	cairo_save (cr);
	cairo_translate (cr, c, c);
	cairo_scale (cr, 0.5, 1.0);
	cairo_arc (cr, 0, 0, r, 0, 2 * G_PI);
	cairo_restore (cr);
	cairo_stroke (cr);
}

static void
draw_bubble (cairo_t *cr, double s)	/* dialog: speech bubble */
{
	double x = 0.18 * s, y = 0.20 * s, w = 0.64 * s, h = 0.42 * s, r = 0.12 * s;
	cairo_new_sub_path (cr);
	cairo_arc (cr, x + w - r, y + r,     r, -G_PI / 2, 0);
	cairo_arc (cr, x + w - r, y + h - r, r, 0, G_PI / 2);
	cairo_arc (cr, x + r,     y + h - r, r, G_PI / 2, G_PI);
	cairo_arc (cr, x + r,     y + r,     r, G_PI, 3 * G_PI / 2);
	cairo_close_path (cr);
	/* tail */
	cairo_move_to (cr, 0.34 * s, y + h);
	cairo_line_to (cr, 0.30 * s, 0.80 * s);
	cairo_line_to (cr, 0.50 * s, y + h);
	cairo_stroke (cr);
}

static void
draw_list (cairo_t *cr, double s)	/* util/notices: bullet list */
{
	int i;
	for (i = 0; i < 3; i++)
	{
		double y = (0.28 + i * 0.22) * s;
		cairo_arc (cr, 0.26 * s, y, 0.045 * s, 0, 2 * G_PI);
		cairo_fill (cr);
		cairo_move_to (cr, 0.40 * s, y);
		cairo_line_to (cr, 0.80 * s, y);
		cairo_stroke (cr);
	}
}

/* The 🐞 brand mark, drawn at `px` — used for every app logo (splash, About,
 * tray, window icon). Brand red, per the Blackbug identity (logo stays red). */
static GdkPixbuf *
ladybug_icon (int px)
{
	cairo_surface_t *s = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, px, px);
	cairo_t *cr = cairo_create (s);
	double S = px;
	GdkPixbuf *pb;
	int i;
	/* black spots on the wings (x, y, r) — symmetric */
	static const double spots[4][3] = {
		{0.34, 0.54, 0.055}, {0.66, 0.54, 0.055},
		{0.37, 0.74, 0.048}, {0.63, 0.74, 0.048},
	};

	/* body (red dome) */
	cairo_save (cr);
	cairo_translate (cr, 0.5 * S, 0.58 * S);
	cairo_scale (cr, 0.34 * S, 0.33 * S);
	cairo_arc (cr, 0, 0, 1.0, 0, 2 * G_PI);
	cairo_restore (cr);
	cairo_set_source_rgb (cr, 0.85, 0.16, 0.16);
	cairo_fill (cr);

	/* wing-split line */
	cairo_set_source_rgb (cr, 0.09, 0.09, 0.11);
	cairo_set_line_width (cr, 0.035 * S);
	cairo_set_line_cap (cr, CAIRO_LINE_CAP_ROUND);
	cairo_move_to (cr, 0.5 * S, 0.34 * S);
	cairo_line_to (cr, 0.5 * S, 0.88 * S);
	cairo_stroke (cr);

	/* spots */
	cairo_set_source_rgb (cr, 0.09, 0.09, 0.11);
	for (i = 0; i < 4; i++)
	{
		cairo_arc (cr, spots[i][0] * S, spots[i][1] * S, spots[i][2] * S, 0, 2 * G_PI);
		cairo_fill (cr);
	}

	/* antennae */
	cairo_set_line_width (cr, 0.03 * S);
	cairo_move_to (cr, 0.43 * S, 0.19 * S); cairo_line_to (cr, 0.37 * S, 0.08 * S);
	cairo_move_to (cr, 0.57 * S, 0.19 * S); cairo_line_to (cr, 0.63 * S, 0.08 * S);
	cairo_stroke (cr);
	cairo_arc (cr, 0.37 * S, 0.08 * S, 0.03 * S, 0, 2 * G_PI); cairo_fill (cr);
	cairo_arc (cr, 0.63 * S, 0.08 * S, 0.03 * S, 0, 2 * G_PI); cairo_fill (cr);

	/* head */
	cairo_arc (cr, 0.5 * S, 0.30 * S, 0.155 * S, 0, 2 * G_PI);
	cairo_set_source_rgb (cr, 0.11, 0.11, 0.13);
	cairo_fill (cr);

	/* eyes */
	cairo_set_source_rgb (cr, 0.96, 0.96, 0.97);
	cairo_arc (cr, 0.44 * S, 0.29 * S, 0.028 * S, 0, 2 * G_PI); cairo_fill (cr);
	cairo_arc (cr, 0.56 * S, 0.29 * S, 0.028 * S, 0, 2 * G_PI); cairo_fill (cr);

	cairo_destroy (cr);
	pb = surface_to_pixbuf (s);
	cairo_surface_destroy (s);
	return pb;
}

/* a small muted "×" for per-row close buttons on the channel tree */
GdkPixbuf *
cloudirc_close_icon (int px)
{
	cairo_surface_t *s = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, px, px);
	cairo_t *cr = cairo_create (s);
	double lo = px * 0.30, hi = px * 0.70;
	GdkPixbuf *pb;

	cairo_set_line_width (cr, px * 0.13);
	cairo_set_line_cap (cr, CAIRO_LINE_CAP_ROUND);
	cairo_set_source_rgba (cr, 0.80, 0.52, 0.56, 0.95);	/* soft red-grey, clearly a close */
	cairo_move_to (cr, lo, lo); cairo_line_to (cr, hi, hi);
	cairo_move_to (cr, hi, lo); cairo_line_to (cr, lo, hi);
	cairo_stroke (cr);
	cairo_destroy (cr);

	pb = surface_to_pixbuf (s);
	cairo_surface_destroy (s);
	return pb;
}

/* per-channel activity glyph:
 *   level 1 = soft-blue "heartbeat" bars (new text)
 *   level 2 = a bold red dot (YOUR NICK was mentioned) — deliberately a
 *             different shape so a mention is unmistakable at a glance */
GdkPixbuf *
cloudirc_pulse_icon (int px, int level)
{
	cairo_surface_t *s = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, px, px);
	cairo_t *cr = cairo_create (s);
	GdkPixbuf *pb;
	double c = px / 2.0;
	static const double h[3] = { 0.34, 0.62, 0.46 };	/* bar heights */
	int i;

	if (level >= 2)
	{
		/* mention: a filled red dot with a soft halo */
		cairo_arc (cr, c, c, px * 0.42, 0, 2 * G_PI);
		cairo_set_source_rgba (cr, 0.95, 0.26, 0.33, 0.22);
		cairo_fill (cr);
		cairo_arc (cr, c, c, px * 0.26, 0, 2 * G_PI);
		cairo_set_source_rgb (cr, 0.95, 0.20, 0.28);
		cairo_fill (cr);
	}
	else
	{
		double r = 0.5, g = 0.55, b = 0.62;	/* idle grey */
		if (level == 1) { r = 0.49; g = 0.83; b = 0.99; }	/* activity: blue */
		cairo_set_source_rgb (cr, r, g, b);
		cairo_set_line_width (cr, px * 0.12);
		cairo_set_line_cap (cr, CAIRO_LINE_CAP_ROUND);
		for (i = 0; i < 3; i++)
		{
			double x = (0.28 + i * 0.22) * px;
			double bh = h[i] * px;
			cairo_move_to (cr, x, (px + bh) / 2.0);
			cairo_line_to (cr, x, (px - bh) / 2.0);
			cairo_stroke (cr);
		}
	}
	cairo_destroy (cr);

	pb = surface_to_pixbuf (s);
	cairo_surface_destroy (s);
	return pb;
}

/* ---- menubar line icons ---- */

GdkPixbuf *
cloudirc_ui_icon (const char *key, int px)
{
	cairo_surface_t *s = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, px, px);
	cairo_t *cr = cairo_create (s);
	double S = px, c = px / 2.0;
	GdkPixbuf *pb;

	cairo_set_line_width (cr, S * 0.085);
	cairo_set_line_cap (cr, CAIRO_LINE_CAP_ROUND);
	cairo_set_line_join (cr, CAIRO_LINE_JOIN_ROUND);
	cairo_set_source_rgb (cr, 0.49, 0.83, 0.99);	/* soft blue accent */

	if (!strcmp (key, "view"))			/* eye */
	{
		cairo_save (cr);
		cairo_translate (cr, c, c);
		cairo_scale (cr, 1.0, 0.6);
		cairo_arc (cr, 0, 0, S * 0.34, 0, 2 * G_PI);
		cairo_restore (cr);
		cairo_stroke (cr);
		cairo_arc (cr, c, c, S * 0.1, 0, 2 * G_PI);
		cairo_fill (cr);
	}
	else if (!strcmp (key, "server"))	/* globe */
	{
		draw_globe (cr, S);
	}
	else if (!strcmp (key, "user"))		/* head + shoulders */
	{
		cairo_arc (cr, c, S * 0.34, S * 0.15, 0, 2 * G_PI);
		cairo_stroke (cr);
		cairo_arc (cr, c, S * 0.95, S * 0.30, G_PI, 2 * G_PI);
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "settings"))	/* gear: ring + radial teeth */
	{
		static const double dir[8][2] = {
			{ 1, 0 }, { 0.7071, 0.7071 }, { 0, 1 }, { -0.7071, 0.7071 },
			{ -1, 0 }, { -0.7071, -0.7071 }, { 0, -1 }, { 0.7071, -0.7071 }
		};
		int i;
		cairo_arc (cr, c, c, S * 0.17, 0, 2 * G_PI);
		cairo_stroke (cr);
		for (i = 0; i < 8; i++)
		{
			cairo_move_to (cr, c + dir[i][0] * S * 0.24, c + dir[i][1] * S * 0.24);
			cairo_line_to (cr, c + dir[i][0] * S * 0.40, c + dir[i][1] * S * 0.40);
		}
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "window"))	/* framed window with title bar */
	{
		double x = 0.18 * S, y = 0.22 * S, w = 0.64 * S, h = 0.56 * S, r = 0.08 * S;
		cairo_new_sub_path (cr);
		cairo_arc (cr, x + w - r, y + r,     r, -G_PI / 2, 0);
		cairo_arc (cr, x + w - r, y + h - r, r, 0, G_PI / 2);
		cairo_arc (cr, x + r,     y + h - r, r, G_PI / 2, G_PI);
		cairo_arc (cr, x + r,     y + r,     r, G_PI, 3 * G_PI / 2);
		cairo_close_path (cr);
		cairo_stroke (cr);
		cairo_move_to (cr, x, y + 0.18 * S);
		cairo_line_to (cr, x + w, y + 0.18 * S);
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "themes"))	/* paint droplet */
	{
		cairo_move_to (cr, c, 0.16 * S);
		cairo_curve_to (cr, 0.80 * S, 0.52 * S, 0.74 * S, 0.84 * S, c, 0.84 * S);
		cairo_curve_to (cr, 0.26 * S, 0.84 * S, 0.20 * S, 0.52 * S, c, 0.16 * S);
		cairo_close_path (cr);
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "help") || !strcmp (key, "about"))	/* circle + ? */
	{
		cairo_text_extents_t ext;
		const char *g = !strcmp (key, "about") ? "i" : "?";
		cairo_arc (cr, c, c, S * 0.36, 0, 2 * G_PI);
		cairo_stroke (cr);
		cairo_select_font_face (cr, "Sans", CAIRO_FONT_SLANT_NORMAL,
								CAIRO_FONT_WEIGHT_BOLD);
		cairo_set_font_size (cr, S * 0.52);
		cairo_text_extents (cr, g, &ext);
		cairo_move_to (cr, c - (ext.width / 2 + ext.x_bearing),
						   c - (ext.height / 2 + ext.y_bearing));
		cairo_show_text (cr, g);
	}
	else if (!strcmp (key, "close"))	/* x */
	{
		cairo_move_to (cr, 0.32 * S, 0.32 * S); cairo_line_to (cr, 0.68 * S, 0.68 * S);
		cairo_move_to (cr, 0.68 * S, 0.32 * S); cairo_line_to (cr, 0.32 * S, 0.68 * S);
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "quit"))		/* power symbol */
	{
		cairo_arc (cr, c, c + 0.04 * S, S * 0.30, -1.15 * G_PI, 0.15 * G_PI);
		cairo_stroke (cr);
		cairo_move_to (cr, c, 0.16 * S); cairo_line_to (cr, c, 0.48 * S);
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "connect") || !strcmp (key, "join"))	/* arrow into bar */
	{
		cairo_move_to (cr, 0.20 * S, c); cairo_line_to (cr, 0.60 * S, c);
		cairo_move_to (cr, 0.44 * S, 0.34 * S); cairo_line_to (cr, 0.60 * S, c);
		cairo_line_to (cr, 0.44 * S, 0.66 * S);
		cairo_move_to (cr, 0.74 * S, 0.22 * S); cairo_line_to (cr, 0.74 * S, 0.78 * S);
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "disconnect"))	/* arrow out of bar */
	{
		cairo_move_to (cr, 0.66 * S, c); cairo_line_to (cr, 0.26 * S, c);
		cairo_move_to (cr, 0.42 * S, 0.34 * S); cairo_line_to (cr, 0.26 * S, c);
		cairo_line_to (cr, 0.42 * S, 0.66 * S);
		cairo_move_to (cr, 0.74 * S, 0.22 * S); cairo_line_to (cr, 0.74 * S, 0.78 * S);
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "list"))		/* bulleted list */
	{
		int i;
		for (i = 0; i < 3; i++)
		{
			double yy = (0.28 + i * 0.22) * S;
			cairo_arc (cr, 0.26 * S, yy, 0.05 * S, 0, 2 * G_PI);
			cairo_fill (cr);
			cairo_move_to (cr, 0.40 * S, yy); cairo_line_to (cr, 0.80 * S, yy);
			cairo_stroke (cr);
		}
	}
	else if (!strcmp (key, "search"))	/* magnifier */
	{
		cairo_arc (cr, 0.44 * S, 0.44 * S, S * 0.22, 0, 2 * G_PI);
		cairo_stroke (cr);
		cairo_move_to (cr, 0.60 * S, 0.60 * S); cairo_line_to (cr, 0.80 * S, 0.80 * S);
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "doc") || !strcmp (key, "log"))	/* document */
	{
		int i;
		cairo_rectangle (cr, 0.28 * S, 0.18 * S, 0.44 * S, 0.64 * S);
		cairo_stroke (cr);
		for (i = 0; i < 3; i++)
		{
			double yy = (0.34 + i * 0.16) * S;
			cairo_move_to (cr, 0.36 * S, yy); cairo_line_to (cr, 0.64 * S, yy);
		}
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "copy"))		/* two overlapping rects */
	{
		cairo_rectangle (cr, 0.22 * S, 0.22 * S, 0.40 * S, 0.40 * S);
		cairo_stroke (cr);
		cairo_rectangle (cr, 0.40 * S, 0.40 * S, 0.40 * S, 0.40 * S);
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "clear"))	/* eraser */
	{
		cairo_save (cr);
		cairo_translate (cr, c, c);
		cairo_rotate (cr, -0.6);
		cairo_rectangle (cr, -0.28 * S, -0.16 * S, 0.56 * S, 0.32 * S);
		cairo_restore (cr);
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "save"))		/* floppy disk */
	{
		cairo_rectangle (cr, 0.22 * S, 0.22 * S, 0.56 * S, 0.56 * S);
		cairo_stroke (cr);
		cairo_rectangle (cr, 0.36 * S, 0.22 * S, 0.28 * S, 0.18 * S);
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "marker"))	/* flag */
	{
		cairo_move_to (cr, 0.30 * S, 0.18 * S); cairo_line_to (cr, 0.30 * S, 0.82 * S);
		cairo_stroke (cr);
		cairo_move_to (cr, 0.30 * S, 0.20 * S);
		cairo_line_to (cr, 0.72 * S, 0.30 * S);
		cairo_line_to (cr, 0.30 * S, 0.44 * S);
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "friends"))	/* two heads */
	{
		cairo_arc (cr, 0.38 * S, 0.40 * S, 0.12 * S, 0, 2 * G_PI); cairo_stroke (cr);
		cairo_arc (cr, 0.64 * S, 0.44 * S, 0.10 * S, 0, 2 * G_PI); cairo_stroke (cr);
		cairo_arc (cr, 0.38 * S, 0.86 * S, 0.22 * S, G_PI, 2 * G_PI); cairo_stroke (cr);
	}
	else if (!strcmp (key, "ignore"))	/* no-entry */
	{
		cairo_arc (cr, c, c, S * 0.32, 0, 2 * G_PI);
		cairo_stroke (cr);
		cairo_move_to (cr, 0.28 * S, 0.28 * S); cairo_line_to (cr, 0.72 * S, 0.72 * S);
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "transfer"))	/* up/down arrows */
	{
		cairo_move_to (cr, 0.36 * S, 0.80 * S); cairo_line_to (cr, 0.36 * S, 0.24 * S);
		cairo_move_to (cr, 0.26 * S, 0.38 * S); cairo_line_to (cr, 0.36 * S, 0.24 * S);
		cairo_line_to (cr, 0.46 * S, 0.38 * S);
		cairo_move_to (cr, 0.64 * S, 0.20 * S); cairo_line_to (cr, 0.64 * S, 0.76 * S);
		cairo_move_to (cr, 0.54 * S, 0.62 * S); cairo_line_to (cr, 0.64 * S, 0.76 * S);
		cairo_line_to (cr, 0.74 * S, 0.62 * S);
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "chart"))	/* grid */
	{
		cairo_rectangle (cr, 0.22 * S, 0.22 * S, 0.56 * S, 0.56 * S);
		cairo_move_to (cr, c, 0.22 * S); cairo_line_to (cr, c, 0.78 * S);
		cairo_move_to (cr, 0.22 * S, c); cairo_line_to (cr, 0.78 * S, c);
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "keyboard"))	/* key row */
	{
		int i;
		cairo_rectangle (cr, 0.18 * S, 0.32 * S, 0.64 * S, 0.36 * S);
		cairo_stroke (cr);
		for (i = 0; i < 3; i++)
		{
			cairo_arc (cr, (0.30 + i * 0.20) * S, 0.44 * S, 0.02 * S, 0, 2 * G_PI);
			cairo_fill (cr);
		}
		cairo_move_to (cr, 0.30 * S, 0.58 * S); cairo_line_to (cr, 0.70 * S, 0.58 * S);
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "plugin"))	/* puzzle-ish block */
	{
		cairo_rectangle (cr, 0.24 * S, 0.30 * S, 0.52 * S, 0.46 * S);
		cairo_stroke (cr);
		cairo_arc (cr, c, 0.30 * S, 0.09 * S, G_PI, 2 * G_PI);
		cairo_stroke (cr);
	}
	else if (!strcmp (key, "link"))		/* two links */
	{
		cairo_arc (cr, 0.40 * S, c, 0.16 * S, 0, 2 * G_PI); cairo_stroke (cr);
		cairo_arc (cr, 0.62 * S, c, 0.16 * S, 0, 2 * G_PI); cairo_stroke (cr);
	}
	else if (!strcmp (key, "bubble"))	/* speech bubble */
	{
		draw_bubble (cr, S);
	}
	else if (!strcmp (key, "dot"))		/* generic bullet */
	{
		cairo_arc (cr, c, c, S * 0.13, 0, 2 * G_PI);
		cairo_fill (cr);
	}
	else
	{
		cairo_destroy (cr);
		cairo_surface_destroy (s);
		return NULL;
	}

	cairo_destroy (cr);
	pb = surface_to_pixbuf (s);
	cairo_surface_destroy (s);
	return pb;
}

static void
replace (GdkPixbuf **slot, GdkPixbuf *new_pix)
{
	if (!new_pix)
		return;
	if (*slot)
		g_object_unref (*slot);
	*slot = new_pix;
}

void
cloudirc_icons_apply (void)
{
	/* Neo's line-icon accent (soft blue) for structural icons */
	const double a_r = 0.49, a_g = 0.83, a_b = 0.99;	/* #7dd3fc */

	replace (&pix_tree_channel, line_icon (a_r, a_g, a_b, draw_hash));
	replace (&pix_tree_server,  line_icon (a_r, a_g, a_b, draw_globe));
	replace (&pix_tree_dialog,  line_icon (a_r, a_g, a_b, draw_bubble));
	replace (&pix_tree_util,    line_icon (a_r, a_g, a_b, draw_list));

	/* userlist status — conventional IRC mode colours, soft + modern */
	replace (&pix_ulist_voice,   dot_icon (0.13, 0.77, 0.37));	/* green  */
	replace (&pix_ulist_halfop,  dot_icon (0.23, 0.51, 0.96));	/* blue   */
	replace (&pix_ulist_op,      dot_icon (0.90, 0.28, 0.18));	/* red    */
	replace (&pix_ulist_owner,   dot_icon (0.66, 0.33, 0.97));	/* purple */
	replace (&pix_ulist_founder, dot_icon (0.08, 0.72, 0.65));	/* teal   */
	replace (&pix_ulist_netop,   dot_icon (0.96, 0.25, 0.37));	/* pink   */

	/* 🐞 brand mark replaces the HexChat logo everywhere it's used: the splash,
	 * About, window icon and the tray. */
	replace (&pix_hexchat,        ladybug_icon (128));
	replace (&pix_tray_normal,    ladybug_icon (22));
	replace (&pix_tray_message,   ladybug_icon (22));
	replace (&pix_tray_highlight, ladybug_icon (22));
	replace (&pix_tray_fileoffer, ladybug_icon (22));
	/* network-list menu icon -> a line "globe" instead of HexChat's book */
	replace (&pix_book,           line_icon (0.49, 0.83, 0.99, draw_globe));
}
