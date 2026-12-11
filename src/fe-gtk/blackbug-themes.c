/* CloudIRC colour themes (Blackbug fork of HexChat).
 *
 * Five coordinated schemes mirroring Blackbug.IRC Neo. We theme the window
 * CHROME colours (palette slots 32..41: text fg/bg, marker line, highlight,
 * new-data, new-msg, away, mark fg/bg, spell) and leave the 0..31 mIRC message
 * colours alone, so coloured text from other users stays readable while the app
 * takes on each theme's mood. Applying a theme pushes it to every open window
 * live and remembers the choice for next launch. */

#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#include <glib.h>
#include <gtk/gtk.h>

#include "fe-gtk.h"
#include "palette.h"
#include "setup.h"
#include "../common/cfgfiles.h"
#include "blackbug-themes.h"

/* 8-bit channel -> GdkColor's 16-bit (0xRR -> 0xRRRR) */
#define C8(x) ((guint16) (((x) << 8) | (x)))

typedef struct
{
	const char *name;
	/* each colour is 0xRRGGBB */
	guint32 bg, fg, marker, newdata, hilight, newmsg, away, mark_fg, mark_bg, spell;
} CloudIRCTheme;

/* Values track Neo's named palettes — all dark, each with its own vivid accent
 * (sky, frost, lime, orange, magenta, teal, mono). */
static const CloudIRCTheme themes[BLACKBUG_THEME_COUNT] = {
	/* name        bg        fg        marker    newdata   hilight   newmsg    away      mark_fg   mark_bg   spell    */
	{ "Midnight", 0x14161c, 0xd7dae3, 0x7dd3fc, 0x8b93a7, 0x7dd3fc, 0x9ad8ff, 0x6b7280, 0x14161c, 0x7dd3fc, 0xff6b6b },
	{ "Nord",     0x2e3440, 0xd8dee9, 0x88c0d0, 0x7b88a1, 0x88c0d0, 0xa3d4e0, 0x6b7891, 0x2e3440, 0x88c0d0, 0xbf616a },
	{ "Forest",   0x12201a, 0xd7e4dc, 0x86efac, 0x7f9d8c, 0x86efac, 0xa6f5c4, 0x6b8578, 0x12201a, 0x86efac, 0xff7a7a },
	/* colourful dark schemes (Sunset / Vapor / Ocean) — vivid accent on a dark bg */
	{ "Sunset",   0x1a1014, 0xf5e3d8, 0xfb923c, 0xb08e7e, 0xfb923c, 0xffb366, 0x8a6f62, 0x1a1014, 0xfb923c, 0xff6b6b },
	{ "Vapor",    0x140f1e, 0xf0e6fb, 0xe879f9, 0x9c86b8, 0xe879f9, 0xf0a6ff, 0x6f6192, 0x140f1e, 0xe879f9, 0xfb7185 },
	{ "Ocean",    0x0b1618, 0xd9f2ef, 0x2dd4bf, 0x7e9d99, 0x2dd4bf, 0x5fe6d3, 0x5a7a76, 0x0b1618, 0x2dd4bf, 0xff7a7a },
	/* pure monochrome — black background, white text, grey accents */
	{ "Black & White", 0x0a0a0a, 0xf2f2f2, 0xffffff, 0x9a9a9a, 0xffffff, 0xcfcfcf, 0x6f6f6f, 0x0a0a0a, 0xe6e6e6, 0xbbbbbb },
};

static void
set_col (int idx, guint32 rgb)
{
	colors[idx].red   = C8 ((rgb >> 16) & 0xff);
	colors[idx].green = C8 ((rgb >> 8) & 0xff);
	colors[idx].blue  = C8 (rgb & 0xff);
}

/* the saved theme index, or 0 (Midnight) if none chosen */
static int
blackbug_theme_saved_idx (void)
{
	int fh = hexchat_open_file ("blackbug-theme.conf", O_RDONLY, 0, 0);
	char buf[16];
	int n, idx;

	if (fh == -1)
		return 0;
	n = read (fh, buf, sizeof (buf) - 1);
	close (fh);
	if (n <= 0)
		return 0;
	buf[n] = 0;
	idx = atoi (buf);
	if (idx < 0 || idx >= BLACKBUG_THEME_COUNT)
		return 0;
	return idx;
}

void
blackbug_theme_current (unsigned int *bg, unsigned int *fg,
						unsigned int *accent, unsigned int *dim)
{
	const CloudIRCTheme *t = &themes[blackbug_theme_saved_idx ()];
	if (bg)     *bg = t->bg;
	if (fg)     *fg = t->fg;
	if (accent) *accent = t->hilight;
	if (dim)    *dim = t->newdata;
}

const char *
blackbug_theme_name (int idx)
{
	if (idx < 0 || idx >= BLACKBUG_THEME_COUNT)
		return NULL;
	return themes[idx].name;
}

static void
save_choice (int idx)
{
	int fh = hexchat_open_file ("blackbug-theme.conf",
							   O_TRUNC | O_WRONLY | O_CREAT, 0600, XOF_DOMODE);
	if (fh != -1)
	{
		char buf[16];
		int n = g_snprintf (buf, sizeof (buf), "%d\n", idx);
		if (write (fh, buf, n) < 0)
			; /* best-effort persistence; a failed write just means no memory of it */
		close (fh);
	}
}

void
blackbug_theme_apply (int idx)
{
	const CloudIRCTheme *t;

	if (idx < 0 || idx >= BLACKBUG_THEME_COUNT)
		return;
	t = &themes[idx];

	set_col (COL_BG,       t->bg);
	set_col (COL_FG,       t->fg);
	set_col (COL_MARKER,   t->marker);
	set_col (COL_NEW_DATA, t->newdata);
	set_col (COL_HILIGHT,  t->hilight);
	set_col (COL_NEW_MSG,  t->newmsg);
	set_col (COL_AWAY,     t->away);
	set_col (COL_MARK_FG,  t->mark_fg);
	set_col (COL_MARK_BG,  t->mark_bg);
	set_col (COL_SPELL,    t->spell);

	blackbug_apply_colors ();
	save_choice (idx);
}

void
blackbug_theme_load_saved (void)
{
	int fh = hexchat_open_file ("blackbug-theme.conf", O_RDONLY, 0, 0);
	char buf[16];
	int n, idx;

	if (fh == -1)
		return; /* never chosen a theme — keep the user's own colours */

	n = read (fh, buf, sizeof (buf) - 1);
	close (fh);
	if (n <= 0)
		return;
	buf[n] = 0;
	idx = atoi (buf);
	if (idx >= 0 && idx < BLACKBUG_THEME_COUNT)
	{
		/* only load into colors[]; the live push happens once windows exist */
		const CloudIRCTheme *t = &themes[idx];
		set_col (COL_BG, t->bg);       set_col (COL_FG, t->fg);
		set_col (COL_MARKER, t->marker); set_col (COL_NEW_DATA, t->newdata);
		set_col (COL_HILIGHT, t->hilight); set_col (COL_NEW_MSG, t->newmsg);
		set_col (COL_AWAY, t->away);   set_col (COL_MARK_FG, t->mark_fg);
		set_col (COL_MARK_BG, t->mark_bg); set_col (COL_SPELL, t->spell);
	}
}
