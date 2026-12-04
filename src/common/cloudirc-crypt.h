/* CloudIRC at-rest encryption for chat history (Blackbug fork of HexChat).
 *
 * Transparent AES-256-GCM for scrollback text. The key is derived from the
 * CLOUDIRC_LOG_KEY environment variable (set it in the bot/user environment,
 * never stored on disk by us). With no key set, encryption is OFF and history
 * is written/read as plaintext exactly like upstream — fully backward
 * compatible, and old plaintext lines still load after a key is added. */

#ifndef CLOUDIRC_CRYPT_H
#define CLOUDIRC_CRYPT_H

#include <glib.h>

/* TRUE once CLOUDIRC_LOG_KEY is set and a key could be derived. */
gboolean cloudirc_crypt_enabled (void);

/* Encrypt `plain` -> newly-allocated "@E@<base64>" token (free with g_free).
 * Returns NULL when encryption is disabled or on error (caller writes plain). */
char *cloudirc_encrypt (const char *plain);

/* If `token` is one of our "@E@..." tokens, decrypt to a newly-allocated
 * string (free with g_free). Returns NULL for a non-token or on failure, so
 * the caller can fall back to treating the input as plaintext. */
char *cloudirc_decrypt (const char *token);

#endif
