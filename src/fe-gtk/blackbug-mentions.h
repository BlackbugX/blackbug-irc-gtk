/* Blackbug.IRC — mentions feed ("notification bell"). */

#ifndef BLACKBUG_MENTIONS_H
#define BLACKBUG_MENTIONS_H

/* open (or raise) the 🔔 Mentions window */
void blackbug_mentions_show (void);

/* register a menu-bar 🔔 item so its label can show an unread count */
void blackbug_mentions_register_bell (GtkWidget *item);

#endif
