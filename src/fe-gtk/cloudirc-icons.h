/* CloudIRC / Blackbug.IRC — minimalist line icons (fork of HexChat).
 *
 * Replaces HexChat's raster tree/userlist icons with clean cairo-drawn line
 * icons (Streamline-ish: rounded 2px strokes), in the spirit of Blackbug.IRC
 * Neo's themeable icon set. Called at the end of pixmaps_init(). */

#ifndef CLOUDIRC_ICONS_H
#define CLOUDIRC_ICONS_H

/* Override the tree + userlist-status pixbuf globals with line icons. */
void cloudirc_icons_apply (void);

#endif
