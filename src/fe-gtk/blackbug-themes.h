/* CloudIRC colour themes (Blackbug fork of HexChat).
 * Coordinated dark schemes mirroring Blackbug.IRC Neo: Midnight, Nord, Forest,
 * Sunset, Vapor, Ocean, Black & White. Each sets the window chrome colours
 * (text fg/bg, marker, highlight, new-data, away) and is applied live to every
 * open window. */

#ifndef BLACKBUG_THEMES_H
#define BLACKBUG_THEMES_H

#define BLACKBUG_THEME_COUNT 7

/* the display name of theme `idx` (0..BLACKBUG_THEME_COUNT-1), or NULL */
const char *blackbug_theme_name (int idx);

/* write theme `idx` into colors[], push it to every window, and persist it */
void blackbug_theme_apply (int idx);

/* apply the saved theme at startup (no-op if none chosen yet) */
void blackbug_theme_load_saved (void);

/* the active theme's key colours as 0xRRGGBB (for the lock/splash cards to
 * follow the theme). Defaults to Midnight when no theme has been chosen. Any
 * out pointer may be NULL. */
void blackbug_theme_current (unsigned int *bg, unsigned int *fg,
							 unsigned int *accent, unsigned int *dim);

#endif
