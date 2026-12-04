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
}
