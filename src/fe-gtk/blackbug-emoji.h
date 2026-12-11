/* Blackbug.IRC — display-side emoticon → emoji (see blackbug-emoji.c) */
#ifndef BLACKBUG_EMOJI_H
#define BLACKBUG_EMOJI_H

/* Returns a newly g_malloc'd emojified copy of text, or NULL if nothing
 * changed (caller then uses the original). Free the result with g_free. */
char *blackbug_emojify (const char *text);

#endif
