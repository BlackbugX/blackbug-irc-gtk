/* CloudIRC splash screen (Blackbug fork of HexChat).
 * A frameless window shown at startup: logo + a random quote, auto-dismissed. */

#ifndef CLOUDIRC_SPLASH_H
#define CLOUDIRC_SPLASH_H

/* Show the splash. Safe to call once from fe_init(); it schedules its own
 * destruction, so the caller never has to track or free it. */
void cloudirc_splash_show (void);

#endif
