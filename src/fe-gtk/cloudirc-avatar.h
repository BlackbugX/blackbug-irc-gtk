/* CloudIRC / Blackbug.IRC — IRCCloud avatar pipeline (fork of HexChat).
 *
 * IRCCloud users have an ident like "uid12345" or "sid12345"; their avatar is
 * at https://www.irccloud.com/avatar-redirect/<uid>. We fetch it asynchronously
 * (via curl, off the UI thread), cache it on disk + in memory as a GdkPixbuf,
 * and hand it to the userlist / WHOIS card. No avatar for non-IRCCloud idents. */

#ifndef CLOUDIRC_AVATAR_H
#define CLOUDIRC_AVATAR_H

#include <gtk/gtk.h>

/* If `ident` is an IRCCloud ident ("uid123"/"sid123", optional leading ~),
 * return the numeric id as a newly-allocated string (free with g_free), else
 * NULL. */
char *cloudirc_irccloud_uid (const char *ident);

/* Called when an avatar finishes loading. `pix` is owned by the cache — ref it
 * if you keep it past the callback. */
typedef void (*CloudircAvatarCb) (const char *uid, GdkPixbuf *pix, gpointer user);

/* Get the avatar pixbuf for `uid`. Returns a cached pixbuf immediately (owned
 * by the cache), or NULL and schedules a fetch; when the fetch completes `cb`
 * is invoked once with the pixbuf (or NULL on failure). `cb` may be NULL. */
GdkPixbuf *cloudirc_avatar_get (const char *uid, CloudircAvatarCb cb, gpointer user);

/* Scale `src` to size x size and mask it to a circle (1px anti-aliased edge).
 * Returns a new RGBA pixbuf (free with g_object_unref), or NULL. */
GdkPixbuf *cloudirc_avatar_circular (GdkPixbuf *src, int size);

#endif
