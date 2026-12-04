/* CloudIRC colour themes (Blackbug fork of HexChat).
 * Five coordinated schemes mirroring Blackbug.IRC Neo: Midnight, Nord, Forest,
 * Lilac, Sakura. Each sets the window chrome colours (text fg/bg, marker,
 * highlight, new-data, away) and is applied live to every open window. */

#ifndef CLOUDIRC_THEMES_H
#define CLOUDIRC_THEMES_H

#define CLOUDIRC_THEME_COUNT 5

/* the display name of theme `idx` (0..CLOUDIRC_THEME_COUNT-1), or NULL */
const char *cloudirc_theme_name (int idx);

/* write theme `idx` into colors[], push it to every window, and persist it */
void cloudirc_theme_apply (int idx);

/* apply the saved theme at startup (no-op if none chosen yet) */
void cloudirc_theme_load_saved (void);

/* the active theme's key colours as 0xRRGGBB (for the lock/splash cards to
 * follow the theme). Defaults to Midnight when no theme has been chosen. Any
 * out pointer may be NULL. */
void cloudirc_theme_current (unsigned int *bg, unsigned int *fg,
							 unsigned int *accent, unsigned int *dim);

#endif
