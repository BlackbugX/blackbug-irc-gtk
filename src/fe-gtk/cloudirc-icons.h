/* CloudIRC / Blackbug.IRC — minimalist line icons (fork of HexChat).
 *
 * Replaces HexChat's raster tree/userlist icons with clean cairo-drawn line
 * icons (Streamline-ish: rounded 2px strokes), in the spirit of Blackbug.IRC
 * Neo's themeable icon set. Called at the end of pixmaps_init(). */

#ifndef CLOUDIRC_ICONS_H
#define CLOUDIRC_ICONS_H

/* Override the tree + userlist-status pixbuf globals with line icons. */
void cloudirc_icons_apply (void);

/* A small muted "×" close glyph at `px` pixels (caller owns the ref). */
GdkPixbuf *cloudirc_close_icon (int px);

/* A small activity "heartbeat" sparkline glyph (3 bars) at `px`, tinted
 * `level` 0=idle(grey) 1=activity(blue) 2=mention(red). Caller owns the ref. */
GdkPixbuf *cloudirc_pulse_icon (int px, int level);

/* A menubar line icon for `key` (one of: view, server, user, settings,
 * window, themes, help), at `px` pixels. NULL for an unknown key. Caller
 * owns the ref. */
GdkPixbuf *cloudirc_ui_icon (const char *key, int px);

/* The 🐞 brand mark drawn at `px` pixels (brand red). Caller owns the ref. */
GdkPixbuf *ladybug_icon (int px);

#endif
