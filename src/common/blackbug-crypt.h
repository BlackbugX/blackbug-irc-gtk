/* CloudIRC at-rest encryption for chat history (Blackbug fork of HexChat).
 *
 * Transparent AES-256-GCM for scrollback text. The key is derived from the
 * BLACKBUG_LOG_KEY environment variable (set it in the bot/user environment,
 * never stored on disk by us). With no key set, encryption is OFF and history
 * is written/read as plaintext exactly like upstream — fully backward
 * compatible, and old plaintext lines still load after a key is added. */

#ifndef BLACKBUG_CRYPT_H
#define BLACKBUG_CRYPT_H

#include <glib.h>

/* TRUE once BLACKBUG_LOG_KEY is set and a key could be derived. */
gboolean blackbug_crypt_enabled (void);

/* Encrypt `plain` -> newly-allocated "@E@<base64>" token (free with g_free).
 * Returns NULL when encryption is disabled or on error (caller writes plain). */
char *blackbug_encrypt (const char *plain);

/* If `token` is one of our "@E@..." tokens, decrypt to a newly-allocated
 * string (free with g_free). Returns NULL for a non-token or on failure, so
 * the caller can fall back to treating the input as plaintext. */
char *blackbug_decrypt (const char *token);

#endif
