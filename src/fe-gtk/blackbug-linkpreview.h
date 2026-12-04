/* CloudIRC / Blackbug.IRC — link preview cards (fork of HexChat).
 *
 * Fetches a URL's Open Graph / <title> metadata asynchronously (via curl, off
 * the UI thread) and shows a compact, dismissible preview card — the link
 * preview from Blackbug.IRC Neo, brought to the desktop client. User-initiated
 * (URL right-click -> Preview link) so we never leak presence to a link host
 * without an explicit action. */

#ifndef BLACKBUG_LINKPREVIEW_H
#define BLACKBUG_LINKPREVIEW_H

/* Fetch + show a preview card for `url` (http/https only). Replaces any card
 * already on screen. Safe to call repeatedly. */
void blackbug_linkpreview_show (const char *url);

#endif
