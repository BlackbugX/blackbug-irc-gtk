/* CloudIRC splash screen (Blackbug fork of HexChat).
 * A frameless window shown at startup: logo + a random quote, auto-dismissed. */

#ifndef CLOUDIRC_SPLASH_H
#define CLOUDIRC_SPLASH_H

/* Show the splash. Safe to call once from fe_init(); it schedules its own
 * destruction, so the caller never has to track or free it. */
void cloudirc_splash_show (void);

/* App-lock gate (Neo-style): blocks until the user sets up / enters their
 * username+password. Must be called once, early, before the main window is
 * built. Exits the process on Exit / window-close. */
void cloudirc_lock_gate (void);

/* The username of the unlocked session ("" until the gate has run). */
const char *cloudirc_lock_username (void);

/* Mark a real startup milestone step green (0..N-1). */
void cloudirc_splash_step (int step);

/* Fade the startup splash early (a server finished connecting). */
void cloudirc_splash_dismiss (void);

#endif
