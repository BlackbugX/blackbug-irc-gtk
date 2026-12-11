/* Blackbug.IRC — IRCv3 typing indicators. See blackbug-typing.c */
#ifndef BLACKBUG_TYPING_H
#define BLACKBUG_TYPING_H

void blackbug_typing_local (session *sess);		/* call as the user types */
void blackbug_typing_refresh (session *sess);	/* repaint on tab switch */
void blackbug_typing_forget (session *sess);		/* session closed */

#endif
