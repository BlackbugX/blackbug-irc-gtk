/* Blackbug.IRC — auto-away with personality. See blackbug-autoaway.c */
#ifndef BLACKBUG_AUTOAWAY_H
#define BLACKBUG_AUTOAWAY_H

int  blackbug_autoaway_check (void *unused);	/* timer callback (~30s) */
void blackbug_autoaway_activity (void);			/* call on user input */

#endif
