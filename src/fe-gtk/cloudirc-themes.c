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
#include "cloudirc-themes.h"

/* 8-bit channel -> GdkColor's 16-bit (0xRR -> 0xRRRR) */
#define C8(x) ((guint16) (((x) << 8) | (x)))

typedef struct
{
	const char *name;
	/* each colour is 0xRRGGBB */
	guint32 bg, fg, marker, newdata, hilight, newmsg, away, mark_fg, mark_bg, spell;
} CloudIRCTheme;

/* Values track Neo's named palettes; dark themes use its light-blue/green
 * accents, the light themes its lilac/sakura accents. */
static const CloudIRCTheme themes[CLOUDIRC_THEME_COUNT] = {
	/* name        bg        fg        marker    newdata   hilight   newmsg    away      mark_fg   mark_bg   spell    */
	{ "Midnight", 0x14161c, 0xd7dae3, 0x7dd3fc, 0x8b93a7, 0x7dd3fc, 0x9ad8ff, 0x6b7280, 0x14161c, 0x7dd3fc, 0xff6b6b },
	{ "Nord",     0x2e3440, 0xd8dee9, 0x88c0d0, 0x7b88a1, 0x88c0d0, 0xa3d4e0, 0x6b7891, 0x2e3440, 0x88c0d0, 0xbf616a },
	{ "Forest",   0x12201a, 0xd7e4dc, 0x86efac, 0x7f9d8c, 0x86efac, 0xa6f5c4, 0x6b8578, 0x12201a, 0x86efac, 0xff7a7a },
	/* softer, dimmer pastels (the near-white bg was too bright) */
	{ "Lilac",    0xdcd3ec, 0x322c46, 0x7c4fe0, 0x6f6588, 0x6d2fd6, 0x7c4fe0, 0x8a7fa6, 0x322c46, 0xcab8e8, 0xc42d61 },
	{ "Sakura",   0xf0d8e0, 0x422832, 0xd64e80, 0x8f727c, 0xc82a5e, 0xd64e80, 0xab8d96, 0x422832, 0xeeb6cc, 0xbf2552 },
};

static void
set_col (int idx, guint32 rgb)
{
	colors[idx].red   = C8 ((rgb >> 16) & 0xff);
	colors[idx].green = C8 ((rgb >> 8) & 0xff);
	colors[idx].blue  = C8 (rgb & 0xff);
}

const char *
cloudirc_theme_name (int idx)
{
	if (idx < 0 || idx >= CLOUDIRC_THEME_COUNT)
		return NULL;
	return themes[idx].name;
}

static void
save_choice (int idx)
{
	int fh = hexchat_open_file ("cloudirc-theme.conf",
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
cloudirc_theme_apply (int idx)
{
	const CloudIRCTheme *t;

	if (idx < 0 || idx >= CLOUDIRC_THEME_COUNT)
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

	cloudirc_apply_colors ();
	save_choice (idx);
}

void
cloudirc_theme_load_saved (void)
{
	int fh = hexchat_open_file ("cloudirc-theme.conf", O_RDONLY, 0, 0);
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
	if (idx >= 0 && idx < CLOUDIRC_THEME_COUNT)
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
